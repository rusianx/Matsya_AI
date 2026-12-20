"""
MatsyaAI — hourly marine weather for the boat device, as one small binary file ("MWX4").

24 past hours + 48 forecast hours for five coastal districts, straight from Open-Meteo, plus the
level of the active IMD warning. Every number is one hourly value from the provider. A missing hour
is sent as missing (MISSING) and the device shows it as "N/A"; nothing is filled in or repeated.

The layout must match `WxPack` in firmware/src/plotter/weather.h and firmware/sim/mwx4.js.
"""

from __future__ import annotations

import asyncio
import logging
import math
import struct
import zlib
from datetime import datetime, timezone
from typing import Any, Dict, List, Optional, Sequence, Tuple

import httpx

from backend.app.services.expedition.forecast import MARINE_URL, WEATHER_URL

logger = logging.getLogger(__name__)

MAGIC, VERSION, HOURS, PAST_HOURS, MISSING = b"MWX4", 1, 72, 24, -32768
DISTRICTS = ["Palghar", "Mumbai", "Raigad", "Ratnagiri", "Sindhudurg"]
# (provider, variable, scale) in wire order. Wind arrives in knots, ocean current in km/h.
VARS: List[Tuple[str, str, float]] = [
    ("air", "temperature_2m", 10), ("air", "relative_humidity_2m", 1), ("air", "pressure_msl", 10),
    ("air", "visibility", 10 / 1000), ("air", "precipitation", 10), ("air", "weather_code", 1),
    ("air", "cloud_cover", 1), ("air", "uv_index", 10), ("air", "wind_speed_10m", 10),
    ("air", "wind_gusts_10m", 10), ("air", "wind_direction_10m", 1),
    ("marine", "wave_height", 100), ("marine", "wave_period", 10), ("marine", "wave_direction", 1),
    ("marine", "swell_wave_height", 100), ("marine", "swell_wave_period", 10), ("marine", "swell_wave_direction", 1),
    ("marine", "ocean_current_velocity", 100 / 1.852), ("marine", "ocean_current_direction", 1),
    ("marine", "sea_surface_temperature", 10), ("marine", "sea_level_height_msl", 100),
]
HEADER = struct.Struct("<4sHHIIHHHBBI64s24s")
DISTRICT = struct.Struct("<12sff")
HEADER_SIZE = HEADER.size + DISTRICT.size * len(DISTRICTS)
PACK_SIZE = HEADER_SIZE + len(DISTRICTS) * len(VARS) * HOURS * 2 + 4

WARN_UNKNOWN, WARN_NONE, WARN_CAUTION, WARN_SEVERE = 0, 1, 2, 3
SEVERE = {"SEVERE", "VERY_SEVERE", "EXTREMELY_SEVERE"}
CAUTION = {"MODERATE", "CAUTION", "WARNING", "ROUGH_SEA"}
NORMAL = {"NONE", "NORMAL", "NIL", "ALL_CLEAR", "SAFE"}


def _epoch(value: Any) -> int:
    try:
        dt = datetime.fromisoformat(str(value).replace("Z", "+00:00"))
        return int((dt if dt.tzinfo else dt.replace(tzinfo=timezone.utc)).timestamp())
    except (TypeError, ValueError):
        return 0


def warning_level(warnings: Dict[str, Any]) -> Tuple[int, int, str, str]:
    """(level, valid until, text, source) of the worst active bulletin.

    No bulletin in the database means "not checked", never "no warning": only an active bulletin
    that says conditions are normal gives WARN_NONE. An unrecognised severity counts as caution.
    """
    worst = (WARN_UNKNOWN, 0, "", "")
    for item in warnings.get("items") or []:
        sev = str(item.get("severity") or "").upper().replace(" ", "_")
        level = WARN_SEVERE if sev in SEVERE else WARN_NONE if sev in NORMAL else WARN_CAUTION
        if level > worst[0]:
            text = str(item.get("warning_type") or "").replace("_", " ").strip().capitalize()
            worst = (level, _epoch(item.get("valid_until")), text, str(item.get("source_name") or warnings.get("source") or ""))
    return worst


def _ascii(text: str, size: int) -> bytes:
    return text.encode("ascii", "ignore")[: size - 1]


def _value(raw: Any, scale: float) -> int:
    if raw is None or isinstance(raw, bool):
        return MISSING
    try:
        v = math.floor(float(raw) * scale + 0.5)
    except (TypeError, ValueError, OverflowError):  # text, NaN, infinity
        return MISSING
    return v if -32768 < v < 32768 else MISSING


def build_pack(
    points: Sequence[Dict[str, Any]],
    air: Optional[Sequence[Dict[str, Any]]],
    marine: Optional[Sequence[Dict[str, Any]]],
    warnings: Dict[str, Any],
    now: int,
) -> bytes:
    """Place each provider value by its own timestamp; hours the provider did not send stay missing."""
    t0 = now // 3600 * 3600 - PAST_HOURS * 3600
    level, until, text, source = warning_level(warnings)
    flags = (1 if marine else 0) | (2 if air else 0)
    out = bytearray(HEADER.pack(MAGIC, VERSION, HEADER_SIZE, t0, now, HOURS, len(VARS), len(DISTRICTS), level, flags,
                                until, _ascii(text, 64), _ascii(source, 24)))
    for p in points:
        out += DISTRICT.pack(_ascii(p["district"], 12), p["latitude"], p["longitude"])
    for i in range(len(points)):
        for provider, name, scale in VARS:
            series = air if provider == "air" else marine
            hourly = (series[i].get("hourly") or {}) if series and i < len(series) else {}
            row = [MISSING] * HOURS
            for t, raw in zip(hourly.get("time") or [], hourly.get(name) or []):
                h, rest = divmod(int(t) - t0, 3600)
                if rest == 0 and 0 <= h < HOURS:
                    row[h] = _value(raw, scale)
            out += struct.pack(f"<{HOURS}h", *row)
    out += struct.pack("<I", zlib.crc32(out))
    assert len(out) == PACK_SIZE
    return bytes(out)


async def _get(client: httpx.AsyncClient, url: str, provider: str, points: Sequence[Dict[str, Any]]) -> Optional[List[Dict]]:
    params = {
        "latitude": ",".join(str(p["latitude"]) for p in points),
        "longitude": ",".join(str(p["longitude"]) for p in points),
        "hourly": ",".join(v for s, v, _ in VARS if s == provider),
        "past_hours": PAST_HOURS, "forecast_hours": HOURS - PAST_HOURS,
        "timeformat": "unixtime", "timezone": "UTC",
    }
    if provider == "air":
        params["wind_speed_unit"] = "kn"
    try:
        res = await client.get(url, params=params)
        res.raise_for_status()
        body = res.json()
        rows = body if isinstance(body, list) else [body]
        return rows if len(rows) == len(points) else None
    except (httpx.HTTPError, ValueError) as exc:
        logger.warning("marine weather pack: %s forecast unavailable: %s", provider, exc)
        return None


async def fetch_hourly(points: Sequence[Dict[str, Any]], timeout: float = 20.0) -> Tuple[Optional[List[Dict]], Optional[List[Dict]]]:
    """(air, marine); either is None when that provider could not be reached."""
    async with httpx.AsyncClient(timeout=timeout, headers={"User-Agent": "MatsyaAI/1.0"}) as client:
        air, marine = await asyncio.gather(_get(client, WEATHER_URL, "air", points), _get(client, MARINE_URL, "marine", points))
    return air, marine
