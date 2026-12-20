"""Data, split, preprocessing and scoring shared by all seven algorithms.

Rules fixed before any result was seen:
  * Question: will an area (0.25 degree cell) have more than 1 hour of apparent fishing tomorrow?
  * Split (the project's own): train Jan 2020 - Mar 2023, validation Mar - Dec 2023, test all of 2024.
  * Every algorithm gets the same 49 inputs, 15 configurations, and 5 random seeds for the best one.
  * Configurations, early stopping, calibration and the alarm threshold use validation only.
    The test year is scored after everything is fixed.
  * Main measure: PR-AUC, because only about 6 % of cell-days are active.
  * Two algorithms count as different only if the 95 % interval of their difference excludes zero.
"""
from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

import numpy as np
import pandas as pd
from sklearn.impute import SimpleImputer
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler

HERE = Path(__file__).resolve().parent
WORK = HERE / "work"          # predictions and the feature table: can be rebuilt, not in git
RESULTS = HERE / "results"
TREES = ("random_forest", "xgboost", "lightgbm", "catboost")
NETS = ("cnn", "lstm", "convlstm")
NAMES = {"random_forest": "Random Forest", "xgboost": "XGBoost", "lightgbm": "LightGBM", "catboost": "CatBoost",
         "cnn": "CNN", "lstm": "LSTM", "convlstm": "ConvLSTM"}
TRIALS, SEEDS, TARGET_HOURS = 15, (0, 1, 2, 3, 4), 1.0
SATELLITE = ("sst", "sst_spatial_gradient", "chl_a", "chl_a_lag3_mean", "chl_a_lag7_mean", "chl_a_lag14_mean", "chl_a_anomaly")


class Data:
    """The project's causal feature table as a (day, cell, feature) block, scaled on train only."""

    def __init__(self, track: str = "all"):
        from ml.features.features_spatial_ocean import (STAGE1_HABITAT_FEATURES, STAGE2_OPERATIONAL_FEATURES,
                                                        build_phase4_causal_dataset)
        from ml.models.phase4_pipeline import split_chronological_dataset

        path = WORK / "features.parquet"
        if path.exists():
            df = pd.read_parquet(path)
        else:
            from backend.app.ml.config import MULTIYEAR_HISTORICAL_CACHE_PATH
            df = build_phase4_causal_dataset(source_parquet_paths=MULTIYEAR_HISTORICAL_CACHE_PATH, lookback_days=14,
                                             gfw_lag_days=0, allow_ocean_fetch=False)
            WORK.mkdir(exist_ok=True)
            df.to_parquet(path)
        df = df.sort_values(["prediction_date_T", "grid_cell_id"]).reset_index(drop=True)
        want = STAGE2_OPERATIONAL_FEATURES if track == "all" else STAGE1_HABITAT_FEATURES  # "ocean": no fishing history
        self.features = [c for c in want if c != "habitat_suitability_score"]
        self.dates = pd.DatetimeIndex(sorted(df["prediction_date_T"].unique()))
        self.cells = df["grid_cell_id"].iloc[: df["grid_cell_id"].nunique()].tolist()
        nd, nc = len(self.dates), len(self.cells)
        assert len(df) == nd * nc and (np.diff(self.dates.values) == np.timedelta64(1, "D")).all(), "days or cells missing"
        assert (df["grid_cell_id"].values.reshape(nd, nc) == np.array(self.cells)).all()
        self.df = df
        self.y = (df["target_fishing_hours"].values > TARGET_HOURS).astype(np.float32).reshape(nd, nc)

        s = split_chronological_dataset(df[["prediction_date_T", "target_fishing_hours"]], multi_year_test_days=365)
        self.days = {k: np.flatnonzero(self.dates.normalize().isin(pd.to_datetime(s[f"{k}_dates"]))) for k in ("train", "val", "test")}

        self.imputer, self.scaler = SimpleImputer(strategy="median", keep_empty_features=True), StandardScaler()
        self.hours = [c for c in self.features if "fishing" in c and not c.endswith(("freq", "count"))]
        raw = self._table(df)
        tr = np.repeat(np.isin(np.arange(nd), self.days["train"]), nc)
        self.scaler.fit(self.imputer.fit_transform(raw[tr]))
        self.x = self._scale(raw)
        # the same table when the satellites saw nothing (cloud, outage)
        dark = df.copy()
        for c in SATELLITE:
            dark[c] = np.nan
        for c in ("sst_isna", "sst_spatial_gradient_isna", "chl_a_isna", "chl_a_lag14_isna"):
            dark[c] = 1.0
        self.x_dark = self._scale(self._table(dark))

        lat, lon = (df[c].values[:nc] for c in ("latitude", "longitude"))
        self.row = np.rint((lat - lat.min()) / 0.25).astype(int)
        self.col = np.rint((lon - lon.min()) / 0.25).astype(int)
        self.shape = (self.row.max() + 1, self.col.max() + 1)

    def _table(self, df):
        x = df[self.features].astype(np.float64).copy()
        x[self.hours] = np.log1p(x[self.hours])  # hours are very skewed; trees do not care, the networks do
        return x.values

    def _scale(self, raw):
        return self.scaler.transform(self.imputer.transform(raw)).astype(np.float32).reshape(len(self.dates), len(self.cells), -1)

    def flat(self, part, dark=False):
        x = (self.x_dark if dark else self.x)[self.days[part]]
        return x.reshape(-1, x.shape[-1]), self.y[self.days[part]].reshape(-1)

    def frame(self, part):
        return pd.DataFrame({"prediction_date_T": np.repeat(self.dates[self.days[part]], len(self.cells))})


# ---------------------------------------------------------------- scoring
def average_precision(y, p, w=None):
    """Weighted average precision with ties handled, equal to scikit-learn's."""
    o = np.argsort(-p, kind="stable")
    return _ap_sorted(y[o], np.r_[np.flatnonzero(np.diff(p[o])), len(p) - 1], np.ones(len(p)) if w is None else w[o])


def _ap_sorted(y, ends, w):
    tp, n = np.cumsum(w * y)[ends], np.cumsum(w)[ends]
    if tp[-1] == 0:
        return np.nan
    return float(np.sum(np.diff(np.r_[0.0, tp]) * tp / np.maximum(n, 1e-12)) / tp[-1])


def logit(p):
    p = np.clip(np.asarray(p, dtype=float), 1e-6, 1 - 1e-6)
    return np.log(p / (1 - p))[:, None]


def score(data: Data, p_val, p_test):
    """Platt calibration and threshold from validation, then the project's own metrics on test."""
    from ml.models.phase4_pipeline import compute_phase4_metrics, tune_f1_threshold
    yv, yt = data.flat("val")[1].astype(int), data.flat("test")[1].astype(int)
    cal = LogisticRegression(C=1e6).fit(logit(p_val), yv)
    cv, ct = cal.predict_proba(logit(p_val))[:, 1], cal.predict_proba(logit(p_test))[:, 1]
    thr, _ = tune_f1_threshold(yv, cv)
    m = compute_phase4_metrics(data.frame("test"), yt, ct, (ct >= thr).astype(int))
    return {"pr_auc": average_precision(yt, np.asarray(p_test, float)), "roc_auc": m["roc_auc"], "f1": m["f1"], "precision": m["precision"],
            "recall": m["recall"], "brier": m["brier_score"], "ece": m["reliability"]["ece"], "p_at_10": m["precision_at_k"]["p@10"],
            "threshold": thr, "val_pr_auc": average_precision(yv, np.asarray(p_val, float))}


def weekly_bootstrap(data: Data, preds: dict, rounds=2000, seed=0):
    """PR-AUC of every model on the same resampled weeks: {name: array(rounds)}, averaged over its seeds."""
    y = data.flat("test")[1].astype(float)
    nc = len(data.cells)
    week = np.repeat(np.arange(len(data.days["test"])) // 7, nc)
    rng = np.random.default_rng(seed)
    counts = np.stack([np.bincount(rng.integers(0, week[-1] + 1, week[-1] + 1), minlength=week[-1] + 1) for _ in range(rounds)]).astype(float)
    out = {}
    for name, runs in preds.items():
        tot = np.zeros(rounds)
        for p in runs:
            o = np.argsort(-p, kind="stable")
            ends, ys, ws = np.r_[np.flatnonzero(np.diff(p[o])), len(p) - 1], y[o], week[o]
            tot += [_ap_sorted(ys, ends, c[ws]) for c in counts]
        out[name] = tot / len(runs)
    return out
