"""Comparison of seven algorithms on MatsyaAI's own data.

  python -m ml.comparison.run tune   xgboost lightgbm ...   15 configurations, best one by validation
  python -m ml.comparison.run final  xgboost lightgbm ...   5 seeds of the best one, scored on 2024
  python -m ml.comparison.run timing xgboost lightgbm ...   training time, answer time, size (run nothing else meanwhile)
  python -m ml.comparison.report                            tables, charts and the study document

tune and final can run for different algorithms at the same time. Finished configurations are kept.
"""
from __future__ import annotations

import json
import sys
import time
import zlib

import numpy as np

from .common import NAMES, RESULTS, SEEDS, TRIALS, WORK, Data, average_precision, score
from .models import default, fit, sample


def load(path, empty):
    return json.loads(path.read_text()) if path.exists() else empty


def tune(name):
    data, path = Data(), RESULTS / f"tune_{name}.json"
    done = load(path, [])
    rng = np.random.default_rng(zlib.crc32(name.encode()))
    configs = [default(name)] + [sample(name, rng) for _ in range(TRIALS - 1)]
    yv = data.flat("val")[1]
    for i, cfg in enumerate(configs[len(done):], len(done)):
        t = time.time()
        m = fit(name, data, cfg, 0)
        done.append({"config": cfg, "val_pr_auc": average_precision(yv, m.predict("val")), "rounds": int(m.rounds)})
        path.write_text(json.dumps(done, indent=1))
        print(f"{name} {i + 1}/{TRIALS} val PR-AUC {done[-1]['val_pr_auc']:.4f} rounds {m.rounds} {time.time() - t:.0f}s {cfg}", flush=True)


def best(name):
    return max(load(RESULTS / f"tune_{name}.json", []), key=lambda r: r["val_pr_auc"])["config"]


def final(name):
    cfg, out = best(name), {"config": best(name)}
    for track in ("all", "ocean"):
        data, runs, dark, pv, pt = Data(track), [], [], [], []
        yt = data.flat("test")[1]
        for seed in SEEDS if track == "all" else SEEDS[:3]:
            m = fit(name, data, cfg, seed)
            pv.append(m.predict("val")); pt.append(m.predict("test"))
            runs.append({"seed": seed, "rounds": int(m.rounds), **score(data, pv[-1], pt[-1])})
            if track == "all":
                dark.append(average_precision(yt, m.predict("test", dark=True)))
            print(f"{name} {track} seed {seed} test PR-AUC {runs[-1]['pr_auc']:.4f} (val {runs[-1]['val_pr_auc']:.4f})", flush=True)
        out[track] = runs
        if track == "all":
            out["no_satellite_pr_auc"] = dark
        np.savez_compressed(WORK / f"pred_{name}_{track}.npz", val=np.array(pv), test=np.array(pt))
    (RESULTS / f"final_{name}.json").write_text(json.dumps(out, indent=1))


def timing(name):
    data = Data()
    t = time.perf_counter()
    m = fit(name, data, best(name), 0)
    train = time.perf_counter() - t
    size, run = m.size_mb(), m.one_day()
    for _ in range(20):
        run()
    ms = []
    for _ in range(200):
        t = time.perf_counter(); run(); ms.append((time.perf_counter() - t) * 1e3)
    r = {"train_s": train, "device": getattr(m, "dev", "cpu"), "one_day_ms": float(np.median(ms)), "size_mb": size, "rounds": int(m.rounds)}
    (RESULTS / f"timing_{name}.json").write_text(json.dumps(r, indent=1))
    print(name, r, flush=True)


if __name__ == "__main__":
    RESULTS.mkdir(exist_ok=True); WORK.mkdir(exist_ok=True)
    step = {"tune": tune, "final": final, "timing": timing}[sys.argv[1]]
    for n in sys.argv[2:] or NAMES:
        step(n)
