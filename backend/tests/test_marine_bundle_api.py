"""Tests for the ESP32-oriented GET /api/v1/marine_bundle endpoint."""

from __future__ import annotations

import zlib

from fastapi.testclient import TestClient

from backend.app.api.v1.marine import _load_phase4_bundle_cells, newest_prediction_batch
from backend.app.main import app


def test_marine_bundle_schema_bounds_and_honesty():
    with TestClient(app) as client:
        resp = client.get("/api/v1/marine_bundle")
        assert resp.status_code == 200
        body = resp.json()

        assert body["schema_version"] == "2.0"
        assert body["region"] == "Maharashtra Coast"
        assert isinstance(body["cells"], list)
        assert len(body["cells"]) == 97
        assert resp.headers["X-Content-CRC32"] == f"{zlib.crc32(resp.content):08x}"

        for c in body["cells"]:
            assert 14.5 <= c["lat"] <= 21.5
            assert 70.0 <= c["lon"] <= 75.5
            assert 0 <= c["prob_tenths"] <= 1000
            assert c["hab_pct"] is None or 0 <= c["hab_pct"] <= 100
            assert c["tier"] in (0, 1, 2, 3)
            assert c["chl_x100"] is None or 0 < c["chl_x100"] <= 1000
        assert sum(c["chl_x100"] is not None for c in body["cells"]) > 50
        assert body["provenance"]["chlorophyll_observed_at"]

        cond = body["conditions"]
        assert "has_live_wave" in cond
        assert "has_live_wind" in cond
        assert "has_live_sst" in cond
        assert "has_live_current" in cond
        assert len(cond["districts"]) == 5
        # Unavailable feeds must report False/UNAVAILABLE rather than fabricated numbers
        assert cond["has_live_sst"] is False
        assert cond["has_live_current"] is False
        assert cond["tide_state"] == "UNAVAILABLE"
        # The device needs the age of the predictions to mark old ones
        prov = body["provenance"]
        assert prov["prediction_timestamp"] and prov["prediction_freshness"]
        assert "pfz_issued_at" in prov and "pfz_valid_until" in prov


def _row(ts, **extra):
    return {"latitude": 17.375, "longitude": 72.375, "predicted_apparent_fishing_probability": 0.2, "decision_threshold": 0.12,
            "model_version": "m", "prediction_timestamp": ts, "data_freshness_status": "LIVE", **extra}


def test_newest_prediction_batch_wins():
    snap = {"prediction_timestamp": "2026-11-25T21:37:48+00:00", "predictions": []}
    assert newest_prediction_batch(snap, []) is snap
    assert newest_prediction_batch(snap, [_row("2026-11-24T00:00:00+00:00")]) is snap
    cells, meta = _load_phase4_bundle_cells(newest_prediction_batch(snap, [_row("2026-12-19T00:00:00+00:00")]))
    assert meta["prediction_freshness"] == "LIVE" and meta["prediction_timestamp"].startswith("2026-12-19")
    assert cells[0]["tier"] == 3 and cells[0]["prob_tenths"] == 200
    assert cells[0]["hab_pct"] is None  # unknown stays unknown, not 0
