"""Weather file for the boat device: layout, hour placement, missing values, warning level."""

from __future__ import annotations

import struct
import zlib
from datetime import datetime, timedelta, timezone

from fastapi.testclient import TestClient

from backend.app.api.v1 import marine
from backend.app.main import app
from backend.app.services import marine_weather_pack as mwp

NOW = 1_795_000_000
T0 = NOW // 3600 * 3600 - 24 * 3600
POINTS = [{"district": d, "latitude": 19.0 - i * 0.5, "longitude": 72.6} for i, d in enumerate(mwp.DISTRICTS)]
NAMES = [v for _, v, _ in mwp.VARS]


def series(provider, hours=72, start=T0, **override):
    time = [start + h * 3600 for h in range(hours)]
    out = []
    for _ in POINTS:
        hourly = {v: [float(h % 7) for h in range(hours)] for s, v, _ in mwp.VARS if s == provider}
        hourly.update(override, time=time)
        out.append({"hourly": hourly})
    return out


def value(pack, district, name, hour):
    at = mwp.HEADER_SIZE + 2 * ((district * len(NAMES) + NAMES.index(name)) * mwp.HOURS + hour)
    return struct.unpack_from("<h", pack, at)[0]


def test_layout_and_checksum():
    pack = mwp.build_pack(POINTS, series("air"), series("marine"), {}, NOW)
    assert len(pack) == mwp.PACK_SIZE == 15340
    head = mwp.HEADER.unpack_from(pack)
    assert head[:8] == (b"MWX4", 1, 216, T0, NOW, 72, 21, 5)
    assert head[8] == mwp.WARN_UNKNOWN and head[9] == 3
    assert struct.unpack("<I", pack[-4:])[0] == zlib.crc32(pack[:-4])
    assert value(pack, 4, "wave_height", 30) == 200  # 30 % 7 = 2 m
    assert value(pack, 0, "ocean_current_velocity", 3) == round(3 / 1.852 * 100)  # km/h to knots


def test_values_are_placed_by_time_and_gaps_stay_missing():
    # a provider that starts six hours late and stops early
    pack = mwp.build_pack(POINTS, series("air", hours=20, start=T0 + 6 * 3600), None, {}, NOW)
    assert value(pack, 1, "wind_speed_10m", 5) == mwp.MISSING
    assert value(pack, 1, "wind_speed_10m", 6) == 0
    assert value(pack, 1, "wind_speed_10m", 8) == 20
    assert value(pack, 1, "wind_speed_10m", 26) == mwp.MISSING
    assert all(value(pack, d, "wave_height", h) == mwp.MISSING for d in range(5) for h in range(72))
    bad = [None, float("nan"), float("inf"), "x", 9e9] + [1.0] * 67
    pack = mwp.build_pack(POINTS, series("air", wind_speed_10m=bad), None, {}, NOW)
    assert [value(pack, 0, "wind_speed_10m", h) for h in range(6)] == [mwp.MISSING] * 5 + [10]


def test_warning_level():
    def level(*sev, **kw):
        return mwp.warning_level({"status": "LIVE", "items": [{"severity": s, **kw} for s in sev]})[0]
    assert mwp.warning_level({"status": "NO_ACTIVE_BULLETIN", "items": []})[0] == mwp.WARN_UNKNOWN
    assert mwp.warning_level({"status": "UNAVAILABLE"})[0] == mwp.WARN_UNKNOWN
    assert level("NORMAL") == mwp.WARN_NONE
    assert level("NORMAL", "VERY_SEVERE", "CAUTION") == mwp.WARN_SEVERE
    assert level("something new") == mwp.WARN_CAUTION
    got = mwp.warning_level({"items": [{"severity": "SEVERE", "warning_type": "HIGH_WAVE", "valid_until": "2026-12-20T00:00:00Z", "source_name": "IMD"}]})
    assert got == (mwp.WARN_SEVERE, 1797724800, "High wave", "IMD")


def test_bundle_uses_severity_not_feed_status():
    live = {"status": "LIVE", "items": [{"severity": "SEVERE"}]}
    assert marine.bundle_safety_status(live) == "SEVERE"
    assert marine.bundle_safety_status({"status": "LIVE", "items": [{"severity": "NORMAL"}]}) == "NORMAL"
    assert marine.bundle_safety_status({"status": "NO_ACTIVE_BULLETIN", "items": []}) == "NO_WARN_DATA"


def test_current_hour_is_not_midnight():
    day = datetime(2026, 12, 19, tzinfo=timezone.utc)
    times = [(day + timedelta(hours=h)).strftime("%Y-%m-%dT%H:%MZ") for h in range(72)]
    assert marine.current_hour_index(times, day + timedelta(hours=9, minutes=59)) == 9
    assert marine.current_hour_index(times, day) == 0
    assert marine.current_hour_index(times, day + timedelta(hours=72)) is None
    assert marine.current_hour_index([], day) is None


def test_bundle_reports_the_current_hour(monkeypatch):
    now = datetime.now(timezone.utc).replace(minute=0, second=0, microsecond=0)
    times = [(now + timedelta(hours=h)).strftime("%Y-%m-%dT%H:%MZ") for h in range(-5, 5)]

    async def fake(refresh=False):
        return {"status": "LIVE", "retrieved_at": "x", "valid_until": "y", "districts": [
            {"district": "Mumbai", "hourly": {"time": times, "wave_height_m": [9.0] * 5 + [1.2] + [9.0] * 4, "wind_speed_kmh": [90.0] * 5 + [18.52] + [90.0] * 4}}]}
    monkeypatch.setattr(marine, "marine_forecast", fake)
    with TestClient(app) as client:
        cond = client.get("/api/v1/marine_bundle").json()["conditions"]
    assert cond["wave_height_m"] == 1.2 and cond["wind_knots"] == 10.0


def test_endpoint(monkeypatch):
    async def ok(points, timeout=20.0):
        assert [p["district"] for p in points] == mwp.DISTRICTS
        return series("air"), None

    async def down(points, timeout=20.0):
        return None, None
    monkeypatch.setattr(marine, "_hourly_cache", {"at": 0.0, "points": None, "air": None, "marine": None})
    with TestClient(app) as client:
        monkeypatch.setattr(mwp, "fetch_hourly", down)
        assert client.get("/api/v1/marine_weather.bin").status_code == 503
        monkeypatch.setattr(mwp, "fetch_hourly", ok)
        res = client.get("/api/v1/marine_weather.bin")
    assert res.status_code == 200 and len(res.content) == mwp.PACK_SIZE
    assert res.content[23] == 2  # air only
