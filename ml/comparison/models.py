"""The seven algorithms behind one interface: fit(data, config, seed) -> model with predict(part)."""
from __future__ import annotations

import os
import pickle
import tempfile

import numpy as np

from .common import average_precision

JOBS = int(os.environ.get("CMP_JOBS", "0")) or max(1, (os.cpu_count() or 4) - 2)


def sample(name: str, rng: np.random.Generator) -> dict:
    """One random configuration. The first configuration of each algorithm is default()."""
    c = lambda *v: v[rng.integers(len(v))]
    lu = lambda a, b: float(np.exp(rng.uniform(np.log(a), np.log(b))))
    w = c(0.0, 0.5, 1.0)  # how far the rare class is weighted up: not, square root, fully
    if name == "random_forest":
        return dict(depth=c(10, 14, 18, None), leaf=c(1, 3, 5, 10, 20), feats=c("sqrt", 0.2, 0.35, 0.5), weight=w)
    if name == "xgboost":
        return dict(depth=c(3, 4, 5, 6, 8), lr=lu(0.02, 0.15), child=c(1, 5, 20, 50), sub=c(0.6, 0.8, 1.0), cols=c(0.4, 0.6, 0.8, 1.0), l2=lu(0.5, 20), weight=w)
    if name == "lightgbm":
        return dict(leaves=c(7, 15, 31, 63, 127), lr=lu(0.02, 0.15), child=c(10, 30, 100, 300), sub=c(0.6, 0.8, 1.0), cols=c(0.4, 0.6, 0.8, 1.0), l2=lu(0.5, 20), weight=w)
    if name == "catboost":
        return dict(depth=c(4, 5, 6, 7, 8), lr=lu(0.03, 0.2), l2=lu(1, 20), rand=c(0.5, 1.0, 3.0), weight=w)
    net = dict(lr=lu(3e-4, 5e-3), drop=c(0.0, 0.1, 0.2, 0.4), decay=c(1e-5, 1e-3, 1e-2), weight=w)
    if name == "cnn":
        return dict(width=c(32, 64, 96), layers=c(2, 3, 4), **net)
    if name == "lstm":
        return dict(width=c(32, 64, 128), layers=c(1, 2), steps=c(7, 14), **net)
    return dict(width=c(16, 32, 48), layers=c(1, 2), steps=c(7, 14), **net)


def default(name: str) -> dict:
    net = dict(lr=1e-3, drop=0.1, decay=1e-3, weight=0.5)
    return {"random_forest": dict(depth=None, leaf=5, feats="sqrt", weight=0.5),
            "xgboost": dict(depth=4, lr=0.05, child=1, sub=0.8, cols=0.8, l2=2.0, weight=1.0),  # as in the project
            "lightgbm": dict(leaves=15, lr=0.05, child=30, sub=0.8, cols=0.8, l2=2.0, weight=1.0),
            "catboost": dict(depth=6, lr=0.08, l2=3.0, rand=1.0, weight=1.0),
            "cnn": dict(width=64, layers=3, **net), "lstm": dict(width=64, layers=1, steps=14, **net),
            "convlstm": dict(width=32, layers=1, steps=14, **net)}[name]


def fit(name, data, cfg, seed=0):
    return (Net if name in ("cnn", "lstm", "convlstm") else Tree)(name, data, cfg, seed)


class Tree:
    def __init__(self, name, data, cfg, seed):
        self.name, self.data = name, data
        x, y = data.flat("train")
        xv, yv = data.flat("val")
        spw = float(((y == 0).sum() / y.sum()) ** cfg["weight"])
        if name == "random_forest":
            from sklearn.ensemble import RandomForestClassifier
            self.m = RandomForestClassifier(400, max_depth=cfg["depth"], min_samples_leaf=cfg["leaf"], max_features=cfg["feats"],
                                            class_weight={0: 1.0, 1: spw}, n_jobs=JOBS, random_state=seed).fit(x, y)
            self.rounds = 400
        elif name == "xgboost":
            from xgboost import XGBClassifier
            self.m = XGBClassifier(n_estimators=2000, max_depth=cfg["depth"], learning_rate=cfg["lr"], min_child_weight=cfg["child"], subsample=cfg["sub"],
                                   colsample_bytree=cfg["cols"], reg_lambda=cfg["l2"], scale_pos_weight=spw, eval_metric="aucpr", early_stopping_rounds=60,
                                   tree_method="hist", n_jobs=JOBS, random_state=seed).fit(x, y, eval_set=[(xv, yv)], verbose=False)
            self.rounds = self.m.best_iteration + 1
        elif name == "lightgbm":
            import lightgbm as lgb
            self.m = lgb.LGBMClassifier(n_estimators=2000, num_leaves=cfg["leaves"], learning_rate=cfg["lr"], min_child_samples=cfg["child"], subsample=cfg["sub"],
                                        subsample_freq=1, colsample_bytree=cfg["cols"], reg_lambda=cfg["l2"], scale_pos_weight=spw, metric="average_precision",
                                        n_jobs=JOBS, random_state=seed, verbose=-1)
            self.m.fit(x, y, eval_set=[(xv, yv)], callbacks=[lgb.early_stopping(60, verbose=False)])
            self.rounds = self.m.best_iteration_
        else:
            from catboost import CatBoostClassifier
            self.m = CatBoostClassifier(iterations=2000, depth=cfg["depth"], learning_rate=cfg["lr"], l2_leaf_reg=cfg["l2"], random_strength=cfg["rand"],
                                        scale_pos_weight=spw, eval_metric="PRAUC:type=Classic", od_type="Iter", od_wait=60, thread_count=JOBS, random_seed=seed,
                                        allow_writing_files=False, verbose=False).fit(x, y, eval_set=(xv, yv), use_best_model=True)
            self.rounds = self.m.tree_count_

    def predict(self, part, dark=False):
        return self.m.predict_proba(self.data.flat(part, dark)[0])[:, 1].astype(np.float64)

    def one_day(self):  # what the server does: 97 areas, one day
        x = self.data.x[self.data.days["test"][0]]
        return lambda: self.m.predict_proba(x)[:, 1]

    def size_mb(self):
        if self.name == "random_forest":
            return len(pickle.dumps(self.m)) / 1e6
        with tempfile.TemporaryDirectory() as d:
            f = os.path.join(d, {"xgboost": "m.ubj", "lightgbm": "m.txt", "catboost": "m.cbm"}[self.name])
            if self.name == "lightgbm":
                self.m.booster_.save_model(f)  # up to the best round
            elif self.name == "xgboost":
                self.m.get_booster()[: self.rounds].save_model(f)
            else:
                self.m.save_model(f)
            return os.path.getsize(f) / 1e6


# ---------------------------------------------------------------- networks
def build(name, n_in, cfg):
    import torch
    from torch import nn

    w, drop = cfg["width"], cfg["drop"]

    class CNN(nn.Module):
        """Today's map, one layer per input, to a map of chances."""
        def __init__(self):
            super().__init__()
            layers = []
            for i in range(cfg["layers"]):
                layers += [nn.Conv2d(n_in if i == 0 else w, w, 3, padding=1), nn.BatchNorm2d(w), nn.ReLU(), nn.Dropout2d(drop)]
            self.body, self.head = nn.Sequential(*layers), nn.Conv2d(w + n_in, 1, 1)

        def forward(self, x):  # (day, 1, feature, row, col)
            x = x[:, -1]
            return self.head(torch.cat([self.body(x), x], 1))[:, 0]

    class LSTM(nn.Module):
        """Each area's own history; areas do not see each other."""
        def __init__(self):
            super().__init__()
            self.rnn = nn.LSTM(n_in, w, cfg["layers"], batch_first=True, dropout=drop if cfg["layers"] > 1 else 0.0)
            self.head = nn.Sequential(nn.Dropout(drop), nn.Linear(w + n_in, 1))

        def forward(self, x):  # (n, step, feature)
            return self.head(torch.cat([self.rnn(x)[0][:, -1], x[:, -1]], 1))[:, 0]

    class ConvLSTM(nn.Module):
        """A sequence of maps: an LSTM whose gates are convolutions (Shi et al., 2015)."""
        def __init__(self):
            super().__init__()
            self.gates = nn.ModuleList(nn.Conv2d((n_in if i == 0 else w) + w, 4 * w, 3, padding=1) for i in range(cfg["layers"]))
            self.drop, self.head = nn.Dropout2d(drop), nn.Conv2d(w + n_in, 1, 1)

        def forward(self, x):  # (day, step, feature, row, col)
            b, steps, _, r, c = x.shape
            h = [x.new_zeros(b, w, r, c) for _ in self.gates]
            s = [x.new_zeros(b, w, r, c) for _ in self.gates]
            for t in range(steps):
                z = x[:, t]
                for i, g in enumerate(self.gates):
                    a, f, o, n = g(torch.cat([z, h[i]], 1)).chunk(4, 1)
                    s[i] = torch.sigmoid(f + 1) * s[i] + torch.sigmoid(a) * torch.tanh(n)
                    h[i] = torch.sigmoid(o) * torch.tanh(s[i])
                    z = h[i]
            return self.head(torch.cat([self.drop(h[-1]), x[:, -1]], 1))[:, 0]

    return {"cnn": CNN, "lstm": LSTM, "convlstm": ConvLSTM}[name]()


class Net:
    EPOCHS, PATIENCE = 40, 6

    def __init__(self, name, data, cfg, seed):
        import torch
        self.t, self.name, self.data, self.steps = torch, name, data, cfg.get("steps", 1)
        self.dev = "cuda" if torch.cuda.is_available() else "cpu"
        torch.manual_seed(seed)
        rng = np.random.default_rng(seed)
        self.grid = name != "lstm"
        self.cellpos = torch.as_tensor(data.row * data.shape[1] + data.col, device=self.dev)
        self.inputs = {False: self._tensor(data.x)}
        y = torch.as_tensor(data.y, device=self.dev)
        tr = data.days["train"]
        ytr = data.y[tr]
        loss = torch.nn.BCEWithLogitsLoss(pos_weight=torch.tensor(float(((ytr == 0).sum() / ytr.sum()) ** cfg["weight"]), device=self.dev))
        self.net = build(name, self.inputs[False].shape[1] if self.grid else data.x.shape[2], cfg).to(self.dev)
        opt = torch.optim.AdamW(self.net.parameters(), lr=cfg["lr"], weight_decay=cfg["decay"])
        yv, best, left, self.rounds = data.flat("val")[1], -1.0, self.PATIENCE, 0
        for epoch in range(self.EPOCHS):
            self.net.train()
            order = torch.as_tensor(rng.permutation(tr), device=self.dev)
            for days in order.split(16):  # 16 days, 1552 areas a step for all three networks
                opt.zero_grad(set_to_none=True)
                loss(self._forward(self.inputs[False], days), y[days]).backward()
                torch.nn.utils.clip_grad_norm_(self.net.parameters(), 1.0)
                opt.step()
            ap = average_precision(yv, self.predict("val"))
            if ap > best:
                best, left, self.rounds = ap, self.PATIENCE, epoch + 1
                keep = {k: v.detach().clone() for k, v in self.net.state_dict().items()}
            else:
                left -= 1
                if left == 0:
                    break
        self.net.load_state_dict(keep)

    def _tensor(self, x):
        t = self.t.as_tensor(x, device=self.dev)
        if not self.grid:
            return t
        nd, nc, nf = x.shape
        r, c = self.data.shape
        g = self.t.zeros(nd, nf + 1, r * c, device=self.dev)
        g[:, :nf, self.cellpos] = t.permute(0, 2, 1)
        g[:, nf, self.cellpos] = 1.0  # where there is sea data at all
        return g.reshape(nd, nf + 1, r, c)

    def _forward(self, src, days):  # -> (day, cell); only that day and earlier ones are read
        back = self.t.arange(self.steps - 1, -1, -1, device=days.device)
        x = src[(days[:, None] - back[None]).clamp(min=0)]
        if self.grid:
            return self.net(x).flatten(1)[:, self.cellpos]
        d, s, n, f = x.shape
        return self.net(x.permute(0, 2, 1, 3).reshape(d * n, s, f)).reshape(d, n)

    def predict(self, part, dark=False):
        if dark not in self.inputs:
            self.inputs[dark] = self._tensor(self.data.x_dark)
        self.net.eval()
        with self.t.no_grad():
            days = self.t.as_tensor(self.data.days[part], device=self.dev)
            return self.t.cat([self.t.sigmoid(self._forward(self.inputs[dark], d)) for d in days.split(64)]).flatten().double().cpu().numpy()

    def one_day(self):  # on the processor: the server has no graphics card
        self.net.cpu().eval()
        self.cellpos = self.cellpos.cpu()
        d = int(self.data.days["test"][0])
        src, day = self.inputs[False][d - self.steps + 1 : d + 1].cpu(), self.t.tensor([self.steps - 1])

        def run():
            with self.t.no_grad():
                return self.t.sigmoid(self._forward(src, day)).numpy()
        return run

    def size_mb(self):
        return sum(v.numel() * v.element_size() for v in self.net.state_dict().values()) / 1e6
