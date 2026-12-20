"""
MatsyaAI Maharashtra — Marine conditions API (read-only).

- GET /marine/warnings   active IMD marine warnings with issue/validity times
- GET /marine/forecast   72 h hourly wave/wind forecast for one offshore point per district
- GET /marine_weather.bin  24 past + 48 forecast hours for the boat device (binary, see marine_weather_pack)

Both reuse the Offline Expedition services; nothing is fabricated — failures are
reported as UNAVAILABLE.
"""

from __future__ import annotations

import json
import logging
import time
import zlib
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

from fastapi import APIRouter, Depends, HTTPException, Response
from fastapi.encoders import jsonable_encoder
from fastapi.responses import JSONResponse
from sqlalchemy.ext.asyncio import AsyncSession

from backend.app.api.v1.predictions import fetch_latest_persisted_predictions
from backend.app.core.database import get_db
from backend.app.core.landing_centres import LANDING_CENTRES
from backend.app.ml.config import SAFETY_WAVE_HEIGHT_THRESHOLD, SAFETY_WIND_SPEED_THRESHOLD
from backend.app.services.expedition.forecast import fetch_route_forecast
from backend.app.services.expedition.package_builder import OFFLINE_ASSETS_DIR, get_active_warnings
from backend.app.services.expedition.routing import is_on_land
from backend.app.services.ingestion.imd_marine_provider import fetch_district_warnings_live
from backend.app.services import marine_weather_pack as weather_pack
from backend.app.services.pfz_query import get_latest_pfz_batch

logger = logging.getLogger(__name__)

router = APIRouter(prefix="/marine", tags=["Marine conditions"])
bundle_router = APIRouter(tags=["Marine Bundle"])
_REPO_ROOT = Path(__file__).resolve().parents[4]
_PHASE4_SNAPSHOT_PATH = _REPO_ROOT / "data" / "snapshots" / "phase4_predictions_latest.json"

DISTRICTS = ["Palghar", "Thane", "Mumbai", "Raigad", "Ratnagiri", "Sindhudurg"]
FORECAST_TTL_SECONDS = 30 * 60
_forecast_cache: Dict[str, Any] = {"at": 0.0, "data": None}
_hourly_cache: Dict[str, Any] = {"at": 0.0, "points": None, "air": None, "marine": None}


def _offshore_point(lat: float, lon: float, extra_deg: float = 0.12) -> Dict[str, float]:
    """Step west from a harbour until open sea, then a little further offshore."""
    step = 0.02
    for _ in range(40):
        if not is_on_land(lat, lon):
            break
        lon -= step
    return {"latitude": round(lat, 4), "longitude": round(lon - extra_deg, 4)}


def district_points() -> List[Dict[str, Any]]:
    pts = []
    for district in DISTRICTS:
        centres = [lc for lc in LANDING_CENTRES if lc.district == district]
        if not centres:
            continue
        lat = sum(c.latitude for c in centres) / len(centres)
        lon = min(c.longitude for c in centres)
        p = _offshore_point(lat, lon)
        pts.append({"district": district, "index": len(pts), **p})
    return pts


@router.get("/warnings")
async def marine_warnings(db: AsyncSession = Depends(get_db)) -> Dict[str, Any]:
    return await get_active_warnings(db)


@router.get("/forecast")
async def marine_forecast(refresh: Optional[bool] = False) -> Dict[str, Any]:
    now = time.time()
    cached = _forecast_cache["data"]
    if cached and not refresh and now - _forecast_cache["at"] < FORECAST_TTL_SECONDS:
        return cached

    points = district_points()
    forecast = await fetch_route_forecast(points)
    districts = []
    for i, p in enumerate(points):
        series = forecast["points"][i] if i < len(forecast.get("points", [])) else None
        districts.append({"district": p["district"], "latitude": p["latitude"], "longitude": p["longitude"],
                          "hourly": series["hourly"] if series else None})
    data = {
        "status": forecast["status"],
        "provider": forecast["provider"],
        "retrieved_at": forecast["retrieved_at"],
        "valid_from": forecast["valid_from"],
        "valid_until": forecast["valid_until"],
        "error": forecast.get("error"),
        "thresholds": {"wave_height_m": SAFETY_WAVE_HEIGHT_THRESHOLD, "wind_speed_kmh": SAFETY_WIND_SPEED_THRESHOLD},
        "districts": districts,
    }
    if forecast["status"] != "UNAVAILABLE":
        _forecast_cache.update(at=now, data=data)
    return data


@router.get("/ocean-layers")
async def marine_ocean_layers() -> Dict[str, Any]:
    """Return metadata and URLs for acquired Maharashtra oceanographic & hazard layers."""
    manifest_path = OFFLINE_ASSETS_DIR / "ocean-layers-manifest.json"
    if not manifest_path.exists():
        return {
            "status": "UNAVAILABLE",
            "generated_at": None,
            "crs": "EPSG:4326",
            "layers": {},
            "note": "Run data_pipeline/oceanography/acquire_maharashtra_ocean_data.mjs to populate oceanographic layers.",
        }
    return json.loads(manifest_path.read_text(encoding="utf-8"))


@router.get("/district-warnings")
async def marine_district_warnings() -> Dict[str, Any]:
    """Return live coastal district warnings from NDMA SACHET CAP and IMD (when configured)."""
    cached_path = OFFLINE_ASSETS_DIR / "imd-district-warnings.json"
    live = await fetch_district_warnings_live(DISTRICTS)
    if live.get("status") == "LIVE":
        return live
    if cached_path.exists():
        return json.loads(cached_path.read_text(encoding="utf-8"))
    return live


def _deg_to_cardinal8(deg: Optional[float]) -> str:
    if deg is None:
        return "--"
    dirs = ("N", "NE", "E", "SE", "S", "SW", "W", "NW")
    idx = int(((float(deg) % 360.0) + 22.5) // 45.0) & 7
    return dirs[idx]


def current_hour_index(times: List[Any], now: Optional[datetime] = None) -> Optional[int]:
    """Position of the hour that contains `now`. None when the series does not cover it."""
    now = now or datetime.now(timezone.utc)
    for i, raw in enumerate(times or []):
        try:
            t = datetime.fromisoformat(str(raw).replace("Z", "+00:00"))
        except ValueError:
            continue
        t = t if t.tzinfo else t.replace(tzinfo=timezone.utc)
        if 0 <= (now - t).total_seconds() < 3600:
            return i
    return None


def bundle_safety_status(warnings: Dict[str, Any]) -> str:
    """Severity of the active bulletin, in the words the device understands."""
    level = weather_pack.warning_level(warnings)[0]
    return {weather_pack.WARN_SEVERE: "SEVERE", weather_pack.WARN_CAUTION: "CAUTION",
            weather_pack.WARN_NONE: "NORMAL"}.get(level, "NO_WARN_DATA")


def _load_phase4_snapshot() -> Dict[str, Any]:
    if not _PHASE4_SNAPSHOT_PATH.exists():
        return {}
    try:
        return json.loads(_PHASE4_SNAPSHOT_PATH.read_text(encoding="utf-8"))
    except Exception as exc:
        logger.warning("Failed to parse phase4 snapshot for marine_bundle: %s", exc)
        return {}


def _utc(value: Any) -> Optional[datetime]:
    try:
        t = datetime.fromisoformat(str(value).replace("Z", "+00:00"))
    except ValueError:
        return None
    return t if t.tzinfo else t.replace(tzinfo=timezone.utc)


def newest_prediction_batch(snapshot: Dict[str, Any], persisted: List[Dict[str, Any]]) -> Dict[str, Any]:
    """The scheduled batch from the database when it is newer than the snapshot file, else the snapshot."""
    if not persisted:
        return snapshot
    first = persisted[0]
    db_time, file_time = _utc(first.get("prediction_timestamp")), _utc(snapshot.get("prediction_timestamp"))
    if db_time is None or (file_time is not None and file_time >= db_time):
        return snapshot
    return {
        "model_version": first.get("model_version"),
        "prediction_timestamp": first.get("prediction_timestamp"),
        "decision_threshold": first.get("decision_threshold"),
        "provenance": {"overall_data_status": first.get("data_freshness_status")},
        "predictions": persisted,
    }


MAX_DEVICE_POINTS = 128  # cells, and INCOIS points, the ESP32 has room for


def _load_phase4_bundle_cells(raw: Optional[Dict[str, Any]] = None) -> tuple[List[Dict[str, Any]], Dict[str, Any]]:
    """Real Phase 4 prediction cells, best first, without fabricating missing fields."""
    if raw is None:
        raw = _load_phase4_snapshot()
    preds = raw.get("predictions") or []
    sorted_preds = sorted(
        preds,
        key=lambda p: float(p.get("predicted_apparent_fishing_probability") or 0.0),
        reverse=True,
    )
    thr = float(raw.get("decision_threshold") or 0.12)
    cells: List[Dict[str, Any]] = []
    for p in sorted_preds:
        lat = p.get("latitude")
        lon = p.get("longitude")
        if lat is None or lon is None:
            continue
        if not (14.5 <= float(lat) <= 21.5 and 70.0 <= float(lon) <= 75.5):
            continue
        prob = max(0.0, min(1.0, float(p.get("predicted_apparent_fishing_probability") or 0.0)))
        hab_raw = p.get("habitat_suitability_score")  # not stored with database batches
        hab_pct = None if hab_raw is None else int(round(max(0.0, min(1.0, float(hab_raw))) * 100))
        dist_km = max(0.0, float(p.get("distance_to_coast_km") or 0.0))
        if prob >= thr:
            tier = 3
        elif prob >= max(0.06, thr * 0.55):
            tier = 2
        elif prob >= 0.03:
            tier = 1
        else:
            tier = 0
        cons_y = int(p.get("historical_active_years") or 0)
        cells.append(
            {
                "lat": round(float(lat), 4),
                "lon": round(float(lon), 4),
                "prob_tenths": int(round(prob * 1000)),
                "hab_pct": hab_pct,
                "tier": tier,
                "dist_km_x10": int(round(dist_km * 10)),
                "consistency_years": max(0, min(5, cons_y)),
            }
        )
        if len(cells) >= MAX_DEVICE_POINTS:
            break
    return cells, {
        "model_version": raw.get("model_version"),
        "prediction_mode": raw.get("prediction_mode"),
        "prediction_timestamp": raw.get("prediction_timestamp"),
        "prediction_freshness": (raw.get("provenance") or {}).get("overall_data_status"),
        "seasonal_anchor_date": raw.get("seasonal_anchor_date"),
    }


def _chlorophyll_points() -> Dict[str, Any]:
    """Satellite chlorophyll per 0.25 degree square, written by data_pipeline/oceanography/chlorophyll_points.mjs."""
    try:
        return json.loads((OFFLINE_ASSETS_DIR / "chlorophyll-points.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {"points": {}}


@bundle_router.get("/marine_bundle")
async def get_marine_bundle(db: AsyncSession = Depends(get_db)) -> Response:
    """
    Compact, hardware-oriented Maharashtra marine bundle for the MatsyaAI ESP32 chartplotter.
    Never fabricates missing sensor/weather/warning feeds: unavailable feeds report false/null/UNAVAILABLE.
    """
    now_iso = datetime.now(timezone.utc).isoformat()
    persisted = await fetch_latest_persisted_predictions(db, False)  # [] when there is no database
    cells, model_meta = _load_phase4_bundle_cells(newest_prediction_batch(_load_phase4_snapshot(), persisted))

    chl = _chlorophyll_points()
    for c in cells:
        value = chl["points"].get(f"{c['lat']:g},{c['lon']:g}")
        c["chl_x100"] = None if value is None else int(round(value * 100))  # mg/m3 x 100

    # Official INCOIS PFZ points from DB when available
    pfz_points: List[Dict[str, Any]] = []
    pfz_status = "UNAVAILABLE"
    pfz_batch: Dict[str, Any] = {}
    try:
        pfz_batch = await get_latest_pfz_batch(db)
        pfz_status = pfz_batch.get("status") or "UNAVAILABLE"
        for loc in (pfz_batch.get("locations") or [])[:MAX_DEVICE_POINTS]:
            lat = loc.get("lat") if loc.get("lat") is not None else loc.get("latitude")
            lon = loc.get("lon") if loc.get("lon") is not None else loc.get("longitude")
            if lat is not None and lon is not None:
                pfz_points.append(
                    {
                        "name": str(loc.get("location_name") or loc.get("name") or loc.get("landing_centre") or "PFZ")[:25],
                        "lat": round(float(lat), 4),
                        "lon": round(float(lon), 4),
                    }
                )
    except Exception as exc:
        logger.warning("marine_bundle PFZ query unavailable: %s", exc)

    # Independent SafetyGate warnings from DB when available
    safety_status = "NO_WARN_DATA"
    advisory_source = "UNAVAILABLE"
    try:
        warn_data = await get_active_warnings(db)
        safety_status = bundle_safety_status(warn_data)
        advisory_source = warn_data.get("source") or "IMD"
    except Exception as exc:
        logger.warning("marine_bundle warnings query unavailable: %s", exc)

    # Open-Meteo marine forecast across the 5 coastal chartplotter districts
    forecast_data: Dict[str, Any] = {"status": "UNAVAILABLE", "districts": []}
    try:
        forecast_data = await marine_forecast(refresh=False)
    except Exception as exc:
        logger.warning("marine_bundle forecast unavailable: %s", exc)

    target_districts = ["Palghar", "Mumbai", "Raigad", "Ratnagiri", "Sindhudurg"]
    fc_by_name = {d.get("district"): d for d in (forecast_data.get("districts") or []) if d.get("district")}
    districts_out: List[Dict[str, Any]] = []
    wave_vals: List[float] = []
    wind_kmh_vals: List[float] = []
    wave_period_vals: List[float] = []
    wind_dir_deg: Optional[float] = None

    for name in target_districts:
        d_entry = fc_by_name.get(name) or {}
        hourly = d_entry.get("hourly") or {}
        hour = current_hour_index(hourly.get("time") or [])  # the first entry is midnight UTC, not now
        w_ht = None
        w_per = None
        wnd_kmh = None
        wnd_dir = None
        for key_list, target in (
            (("wave_height", "wave_height_m"), "w_ht"),
            (("wave_period", "wave_period_s"), "w_per"),
            (("wind_speed_10m", "wind_speed_kmh"), "wnd_kmh"),
            (("wind_direction_10m", "wind_direction_deg"), "wnd_dir"),
        ):
            for k in key_list:
                seq = hourly.get(k)
                if hour is not None and isinstance(seq, list) and hour < len(seq) and seq[hour] is not None:
                    val = float(seq[hour])
                    if target == "w_ht":
                        w_ht = val
                    elif target == "w_per":
                        w_per = val
                    elif target == "wnd_kmh":
                        wnd_kmh = val
                    else:
                        wnd_dir = val
                    break

        if w_ht is not None:
            wave_vals.append(w_ht)
        if w_per is not None:
            wave_period_vals.append(w_per)
        if wnd_kmh is not None:
            wind_kmh_vals.append(wnd_kmh)
        if wnd_dir is not None and wind_dir_deg is None:
            wind_dir_deg = wnd_dir

        districts_out.append(
            {
                "name": name,
                "wave_m": round(w_ht, 2) if w_ht is not None else None,
                "wind_kmh": round(wnd_kmh, 1) if wnd_kmh is not None else None,
                "valid": (w_ht is not None or wnd_kmh is not None),
            }
        )

    has_live_wave = len(wave_vals) > 0 and forecast_data.get("status") != "UNAVAILABLE"
    has_live_wind = len(wind_kmh_vals) > 0 and forecast_data.get("status") != "UNAVAILABLE"

    # Backward-compatible top-6 spots derived strictly from real Phase 4 cells
    spots = [
        {
            "id": f"C{idx + 1:02d}",
            "name": f"Cell #{idx + 1}",
            "species": "ACTIVITY",
            "lat": c["lat"],
            "lon": c["lon"],
            "confidence_pct": min(100, int(round(c["prob_tenths"] / 10.0))),
            "depth_m": 0.0,
        }
        for idx, c in enumerate(cells[:6])
    ]

    resp = JSONResponse(jsonable_encoder({
        "schema_version": "2.0",
        "generated_at": now_iso,
        "valid_until": forecast_data.get("valid_until") or "UNAVAILABLE",
        "region": "Maharashtra Coast",
        "source": "MatsyaAI Backend (Phase4 + INCOIS + OpenMeteo)",
        "provenance": {
            "model_version": model_meta.get("model_version"),
            "prediction_mode": model_meta.get("prediction_mode"),
            "prediction_timestamp": model_meta.get("prediction_timestamp"),
            "prediction_freshness": model_meta.get("prediction_freshness"),
            "pfz_status": pfz_status,
            "pfz_issued_at": pfz_batch.get("advisory_date"),
            "pfz_valid_until": pfz_batch.get("validity_date"),
            "chlorophyll_observed_at": chl.get("observation_timestamp"),
            "forecast_status": forecast_data.get("status") or "UNAVAILABLE",
        },
        "conditions": {
            "has_live_wave": has_live_wave,
            "has_live_wind": has_live_wind,
            "has_live_sst": False,
            "has_live_current": False,
            "is_stale": not (has_live_wave or has_live_wind),
            "wave_height_m": round(max(wave_vals), 2) if has_live_wave else 0.0,
            "wave_period_s": round(sum(wave_period_vals) / len(wave_period_vals), 1) if wave_period_vals else 0.0,
            "wind_knots": round((max(wind_kmh_vals) / 1.852), 1) if has_live_wind else 0.0,
            "wind_dir_cardinal": _deg_to_cardinal8(wind_dir_deg),
            "sst_c": 0.0,
            "thermal_front": False,
            "current_knots": 0.0,
            "current_dir_deg": 0.0,
            "current_dir_cardinal": "--",
            "tide_state": "UNAVAILABLE",
            "optimal_window": "UNAVAILABLE",
            "forecast_time": (forecast_data.get("retrieved_at") or "UNAVAILABLE")[:19],
            "valid_until": (forecast_data.get("valid_until") or "UNAVAILABLE")[:19],
            "sunrise_ist": "UNAVAILABLE",
            "sunset_ist": "UNAVAILABLE",
            "safety_status": safety_status,
            "advisory_source": advisory_source,
            "districts": districts_out,
        },
        "cells": cells,
        "pfz": pfz_points,
        "spots": spots,
    }))
    resp.headers["X-Content-CRC32"] = f"{zlib.crc32(resp.body):08x}"  # the device compares it with what reached its flash
    return resp


@bundle_router.get("/marine_weather.bin")
async def get_marine_weather_pack(db: AsyncSession = Depends(get_db)) -> Response:
    """Hourly weather for the boat device. 503 when neither forecast could be fetched, so it keeps its old copy."""
    now = int(time.time())
    if not _hourly_cache["points"] or now - _hourly_cache["at"] >= FORECAST_TTL_SECONDS:
        points = [p for p in district_points() if p["district"] in weather_pack.DISTRICTS]
        air, marine = await weather_pack.fetch_hourly(points)
        if not air and not marine:
            raise HTTPException(status_code=503, detail="Forecast providers unavailable")
        # keep a partial answer only for this request
        _hourly_cache.update(at=now if air and marine else 0.0, points=points, air=air, marine=marine)
    fetched = int(_hourly_cache["at"]) or now
    body = weather_pack.build_pack(_hourly_cache["points"], _hourly_cache["air"], _hourly_cache["marine"],
                                   await get_active_warnings(db), fetched)
    return Response(content=body, media_type="application/octet-stream", headers={"Cache-Control": "no-store"})
