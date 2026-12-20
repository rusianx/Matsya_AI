"""Puts the finished runs together: results/summary.json, results/tables.md and the charts."""
from __future__ import annotations

import json

import numpy as np

from .common import NAMES, RESULTS, WORK, Data, average_precision, score, weekly_bootstrap

BLUE, GREY, INK, MUTE = "#257de0", "#9a9a9a", "#191919", "#666666"


def reference_rows(data):
    """What the algorithms have to beat, and the settings the project uses today."""
    from ml.models.phase4_pipeline import build_stage2_estimator
    f = lambda c, part: np.log1p(data.df[c].values.reshape(len(data.dates), -1)[data.days[part]].ravel())
    rows = {}
    for label, col in (("Same as today", "fishing_hours_recent"), ("7-day average", "fishing_hours_7d_mean")):
        top = f(col, "val").max() * 1.5
        rows[label] = (f(col, "val") / top, np.clip(f(col, "test") / top, 0, 1))
    x, y = data.flat("train")
    m = build_stage2_estimator(scale_pos_weight=float((y == 0).sum() / y.sum())).fit(x, y)
    rows["XGBoost, project settings"] = tuple(m.predict_proba(data.flat(p)[0])[:, 1].astype(float) for p in ("val", "test"))
    return rows


def main():
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    names = [n for n in NAMES if (RESULTS / f"final_{n}.json").exists()]
    fin = {n: json.loads((RESULTS / f"final_{n}.json").read_text()) for n in names}
    tim = {n: json.loads(p.read_text()) for n in names if (p := RESULTS / f"timing_{n}.json").exists()}
    data, out = Data(), {"models": {}, "reference": {}, "ocean_reference": {}}
    boots = {}
    for track in ("all", "ocean"):
        d = data if track == "all" else Data("ocean")
        preds = {n: list(np.load(WORK / f"pred_{n}_{track}.npz")["test"]) for n in names}
        if track == "all":
            refs = reference_rows(data)
            preds.update({k: [v[1]] for k, v in refs.items()})
            out["reference"] = {k: score(data, *v) for k, v in refs.items()}
        boots[track] = weekly_bootstrap(d, preds)
    keys = ("pr_auc", "roc_auc", "f1", "precision", "recall", "brier", "ece", "p_at_10", "val_pr_auc")
    q = lambda a: [float(v) for v in np.percentile(a, [2.5, 97.5])]
    for n in names:
        r = {"config": fin[n]["config"], "timing": tim.get(n)}
        for track in ("all", "ocean"):
            runs, b = fin[n][track], boots[track]
            r[track] = {k: [float(np.mean([x[k] for x in runs])), float(np.std([x[k] for x in runs], ddof=1))] for k in keys}
            r[track]["pr_auc_95"] = q(b[n])
            r[track]["minus_xgboost"] = [float(np.mean([x["pr_auc"] for x in runs]) - np.mean([x["pr_auc"] for x in fin["xgboost"][track]])), *q(b[n] - b["xgboost"])]
        r["no_satellite_pr_auc"] = float(np.mean(fin[n]["no_satellite_pr_auc"]))
        out["models"][n] = r
    for k in out["reference"]:
        out["reference"][k]["pr_auc_95"] = q(boots["all"][k])
        out["reference"][k]["minus_xgboost"] = [out["reference"][k]["pr_auc"] - out["models"]["xgboost"]["all"]["pr_auc"][0], *q(boots["all"][k] - boots["all"]["xgboost"])]
    (RESULTS / "summary.json").write_text(json.dumps(out, indent=1))

    M, order = out["models"], sorted(names, key=lambda n: -out["models"][n]["all"]["pr_auc"][0])
    t = ["| Algorithm | PR-AUC (2024) | 95 % range | Difference from XGBoost (95 % range) | ROC-AUC | F1 | Precision | Recall | Brier | ECE | Right in the top 10 |", "|---|---|---|---|---|---|---|---|---|---|---|"]
    for n in order:
        a = M[n]["all"]; dx = a["minus_xgboost"]
        diff = "-" if n == "xgboost" else f"{dx[0]:+.4f} ({dx[1]:+.4f} to {dx[2]:+.4f})"
        t.append(f"| {NAMES[n]} | {a['pr_auc'][0]:.4f} ± {a['pr_auc'][1]:.4f} | {a['pr_auc_95'][0]:.3f} - {a['pr_auc_95'][1]:.3f} | {diff} | " + " | ".join(f"{a[k][0]:.4f}" for k in ("roc_auc", "f1", "precision", "recall", "brier", "ece", "p_at_10")) + " |")
    for k, a in out["reference"].items():
        dx = a["minus_xgboost"]
        t.append(f"| *{k}* | {a['pr_auc']:.4f} | {a['pr_auc_95'][0]:.3f} - {a['pr_auc_95'][1]:.3f} | {dx[0]:+.4f} ({dx[1]:+.4f} to {dx[2]:+.4f}) | " + " | ".join(f"{a[j]:.4f}" for j in ("roc_auc", "f1", "precision", "recall", "brier", "ece", "p_at_10")) + " |")
    t += ["", "| Algorithm | Training | On | Answer for one day, 97 areas | Size | PR-AUC without satellite data |", "|---|---|---|---|---|---|"]
    for n in order:
        x = M[n]["timing"]
        if x:
            t.append(f"| {NAMES[n]} | {x['train_s']:.1f} s | {'graphics card' if x['device'] == 'cuda' else 'processor'} | {x['one_day_ms']:.2f} ms | {x['size_mb']:.2f} MB | {M[n]['no_satellite_pr_auc']:.4f} |")
    t += ["", "| Algorithm, ocean inputs only | PR-AUC (2024) | Difference from XGBoost (95 % range) |", "|---|---|---|"]
    for n in sorted(names, key=lambda n: -M[n]["ocean"]["pr_auc"][0]):
        a = M[n]["ocean"]; dx = a["minus_xgboost"]
        t.append(f"| {NAMES[n]} | {a['pr_auc'][0]:.4f} ± {a['pr_auc'][1]:.4f} | " + ("- |" if n == "xgboost" else f"{dx[0]:+.4f} ({dx[1]:+.4f} to {dx[2]:+.4f}) |"))
    (RESULTS / "tables.md").write_text("\n".join(t) + "\n", encoding="utf-8")

    plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10, "axes.edgecolor": "#d0d0d0", "text.color": INK, "xtick.color": MUTE, "ytick.color": INK})

    def dots(file, title, sub, rows, xlabel, zero=None, fmt="{:.3f}"):
        fig, ax = plt.subplots(figsize=(8, 0.46 * len(rows) + 1.75), dpi=160)
        for i, (label, v, lo, hi, main) in enumerate(reversed(rows)):
            c = BLUE if main else GREY
            ax.plot([lo, hi], [i, i], color=c, lw=2, solid_capstyle="round")
            ax.plot(v, i, "o", color=c, ms=9, mec="white", mew=1.5)
            ax.text(1.01, i, fmt.format(v), transform=ax.get_yaxis_transform(), va="center", color=INK)
        ax.set_yticks(range(len(rows)), [r[0] for r in reversed(rows)])
        ax.set_ylim(-0.6, len(rows) - 0.4)
        if zero is not None:
            ax.axvline(zero, color=MUTE, lw=1)
        ax.grid(axis="x", color="#ececec"); ax.set_axisbelow(True); ax.tick_params(length=0)
        for s in ("top", "right", "left"):
            ax.spines[s].set_visible(False)
        ax.set_xlabel(xlabel, color=MUTE)
        fig.suptitle(title, x=0.01, ha="left", fontsize=12.5, fontweight="bold", y=0.985)
        fig.text(0.01, 1 - 0.50 / fig.get_figheight(), sub, color=MUTE, fontsize=9, va="center")
        fig.tight_layout(rect=(0, 0, 1, 1 - 0.55 / fig.get_figheight()))
        fig.savefig(RESULTS / file, facecolor="white"); plt.close(fig)

    rows = [(NAMES[n], M[n]["all"]["pr_auc"][0], *M[n]["all"]["pr_auc_95"], n == "xgboost") for n in order]
    rows += [(k + " (no learning)", v["pr_auc"], *v["pr_auc_95"], False) for k, v in out["reference"].items() if "XGB" not in k]
    dots("accuracy.png", "How well each algorithm finds tomorrow's fishing areas (2024)", "PR-AUC, higher is better. Dot: average of 5 runs. Line: 95 % range from resampling weeks.", rows, "PR-AUC on the unseen year 2024")
    rows = [(NAMES[n], *M[n]["all"]["minus_xgboost"], False) for n in order if n != "xgboost"]
    dots("difference.png", "Difference from XGBoost on the same weeks (2024)", "Right of zero: better than XGBoost. A line that crosses zero means no proven difference.", rows, "PR-AUC minus XGBoost's", 0, "{:+.4f}")
    print((RESULTS / "tables.md").read_text(encoding="utf-8"))


if __name__ == "__main__":
    main()
