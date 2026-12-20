# MatsyaAI Marine Chartplotter Firmware (DOIT ESP32 DEVKIT V1)

Offline-first marine chartplotter, safety monitor, and fishing-zone navigator for Maharashtra coastal waters, targeting the 30-pin **DOIT ESP32 DEVKIT V1 (`ESP32-D0WD-V3`)**.

---

## 0. The Matsya plotter (`esp32_matsya`, default)

The current interface lives in [`src/plotter/`](src/plotter). Sections 1 to 5 describe the modules it shares with the two earlier interfaces, which still build.

**Try it without hardware:** open [`sim/index.html`](sim/index.html) in a browser. It runs the same C++ as the device, with a simulated boat and live Open-Meteo weather. Every screen is marked DEMO.

### Buttons

| Button (pin) | Press | Hold |
|---|---|---|
| Up (32) | Zoom in, move up, previous spot | Repeats |
| Down (33) | Zoom out, move down, next spot | Repeats |
| OK (25) | Open, or "seen" for an alert. Chart: choose the recommended spot | Chart: menu (explore, centre, filters, stop). Exploring: change how you move. Questions: yes |
| Page (26) | Next section, or back | Chart, from anywhere |
| Up + Down together | | 1.5 s: person overboard |

Sections, in Page order: Chart, Steer, Weather, Data, Waypoints, Options, and the trip while one lasts.

On a trip:

| Button | Trip page | Arrival message | On the way home |
|---|---|---|---|
| Up, Down | Zoom; after 30 s the plotter frames boat and destination again | The same | The same |
| OK | HOME (asks first) | HOME, or Finish when home | Steering page |
| Page | Trip menu | Stay | Trip menu |
| Hold Page | Normal chart; OK there comes back to the trip | The same | The same |

The first OK on a warning strip only answers the warning. Up + Down is always person overboard.

### Fishing data: from the server to the boat

Nothing is predicted on the device. It shows what `GET /api/v1/marine_bundle` sent:

| On the chart | Data | Meaning |
|---|---|---|
| Green circle, amber square, light blue diamond (high, medium, low), each with its 0.25° square (the land covers the part that is not sea; markers that would touch become one with a count) | `cells[]` (97) | Model probability of *apparent fishing activity*, by the model's own tier. Not a chance of a catch |
| Violet hexagon | `pfz[]` (about 110) | Official INCOIS zone. It has no score |
| Teal house shape | `spots[]` | Places the server names. Today these are its six best cells, so the cell shows the server ID instead of a second marker |
| Hollow marker, dashed square | any of them | STALE: past its day, made from old input, or the date is not known |

**To go to one:** the card under the chart names the best spot nearby. Press **OK** to select it and **OK** again to go. On that second screen Up opens the details (5 pages) and Down the other spots. The route check only looks at the stored chart; a straight line is not proof of safe water.

**To explore:** press Down on that screen, or hold OK on the chart and take Explore map. Holding OK changes how you move:

| Mode | Up, Down | OK |
|---|---|---|
| Spot to spot | Next of the 8 nearest predictions and 8 nearest zones | Select it |
| Cross, north and south | Move the map | Select the marker under the cross, or that point of the sea |
| Cross, west and east | Move the map | The same |

Page goes back to the chart and its recommendation. While under way the card shows the destination and progress, and OK opens it, with the way to stop.

### How the recommended spot is chosen

Nothing is predicted here either; the plotter only ranks what the server sent (`plotter/recommend.h`, `ui_recommend.cpp`):

`score = probability / best probability in the package x 1 / (1 + km / 25)`

So a spot 25 km away counts half. If the straight line crosses land, the score is halved.

| Left out | Field |
|---|---|
| Expired, undated, or made from old input | `prediction_timestamp` (good until the end of the next day), `prediction_freshness` |
| More than 60 km away (about 5 hours at 6 kt), on land, off the chart, hidden by the filters, or in the lowest "trace" tier | `lat`, `lon`, `tier` |
| Waves or wind above the skipper's limits in the next 6 hours, severe official warning, protected area | weather file, chart |

INCOIS zones have no score, so they are never mixed in. If no prediction qualifies, the nearest valid zone is offered as "Nearest official zone". If the weather is old or missing the card says "Not checked". Without GPS nothing is recommended, and no distance or bearing is shown.

It is ranked again after 250 m, every minute, when GPS returns, and after a sync or a changed setting. Another spot must be 10 % better to take over. The weights are `MATSYA_RANK_STRENGTH`, `_NEAR`, `_HALF_KM`, `_MAX_KM`, `_LAND_FACTOR`, `_KEEP` and `_MIN_TIER` in `config.h`; set them in `platformio.ini`, for example `-DMATSYA_RANK_HALF_KM=40.0f`.

**To sync:** Options, Sync, OK. Wi-Fi is on only while files download:

1. `marine_bundle` and `marine_weather.bin` go to temporary files in flash, with a running checksum. They are read back and compared, also with the server's `X-Content-CRC32`.
2. Wi-Fi is switched off. Schema, positions and the weather checksum are checked.
3. The package is written as `/marine.new`, read back, and renamed over `/marine`. Until then the old package is untouched, whatever fails.

The Sync page shows the counts, age, validity, state and free storage. Files live in LittleFS (896 KB, package 8 KB, weather 20 KB); NVS holds only settings. Up to 128 cells, 128 zones and 24 named spots fit; "128 / 140" on the Sync page means some did not.

**Wi-Fi and server address:** create `src/secrets.h` (kept out of git):

```cpp
#define MATSYA_WIFI_SSID "boat-hotspot"
#define MATSYA_WIFI_PASS "password"
#define MATSYA_SYNC_URL  "https://your-server/api/v1/marine_bundle"
```

For `https://` the roots of Let's Encrypt, Google and DigiCert are built in (`src/root_ca.h`). For a server with its own authority, define `MATSYA_LOCAL_CA` in `src/local_ca.h`. To set the address here, remove the `MATSYA_SYNC_URL` line from `platformio.ini`. Plain `http://` is for tests on your own network only.

### The trip: there, arrival and back

Going to a place opens the trip page: the boat on a map that stands still, the line to the destination, distance, bearing, speed, arrival time, GPS quality and the nearest boundary.

`going → destination reached → returning home → home reached`

- **Boat:** drawn gliding from the last real GPS position to the newest, so up to a second late and never ahead. When GPS is lost it stays, turns hollow, and the numbers become `--`. It is turned by a calibrated compass, else by the GPS course above 1.5 kt, else it is a dot.
- **Arrival:** 5 good GPS positions in a row within 120 m. Good means 4 satellites, HDOP within the limit in Options, no jump, and a likely error under 60 m. With weak GPS the page says that arrival cannot be confirmed. It never turns for home by itself. There is no buzzer, so the message is only on the screen.
- **Arrival time:** only after 20 s of progress towards the destination.
- **HOME:** Options, HOME: your position, where the trip began, or a harbour. Nothing is assumed. A trip that started within 1 km of HOME returns to that HOME, unless you choose another on the way.
- Power cut: stage, destination and HOME come back.

The numbers are `MATSYA_ARRIVE_*` and `MATSYA_HOME_NEAR_M` in `src/config.h`.

### Boundaries and special zones

| Boundary | Source | Basis | Warning |
|---|---|---|---|
| India-Pakistan | Marine Regions (VLIZ), EEZ v12 | Calculated median line, **not an agreed border** | 10 NM before; full red screen when crossed |
| India 200 NM | Marine Regions, EEZ v12 | Calculated | 5 NM before |
| India 24 NM and 12 NM | Marine Regions v4 | Calculated | Only a short message |
| Malvan core and buffer zone | Maharashtra notification, 13 Apr 1987 | Printed corner points; approximate | 1 km before |
| Thane Creek sanctuary and eco zone | Gazette S.O. 4293(E), 14 Oct 2021 | Printed corner points | 1 km before |

Marine Regions data is CC BY (Flanders Marine Institute) and, by its own terms, not for legal or navigational use. The zones cover Maharashtra only. **Not included, because no official coordinates were found:** safety zones around offshore platforms, trawling depth rules, Angria Bank and Vengurla Rocks.

A crossing needs 3 good positions in a row on the other side. Coming back needs 200 m past a line or 60 m past a zone edge, so drifting along an edge gives one warning. A warning also comes when the present course reaches the edge within 10 minutes. With weak GPS near an edge the plotter says it cannot tell, and clears nothing. Crossings are kept in Options, Boundaries, Last warnings. Data older than 365 days, or a place without data, is marked.

`tools/build_limits.py` makes `src/plotter/gen_limits.cpp` and `backend/static/offline/maritime-limits.bin` from `tools/data/limits.json`. A sync fetches that file from `offline-assets/` beside the sync URL and uses it when it is newer.

### Colours

Options, Screen colours: Day, Night, Red, or Auto (day colours between sunrise and sunset, else night, worked out from GPS time and position). It changes every screen and the map, and is kept after a restart.

### Where each value comes from

| Value | Source | When it is missing |
|---|---|---|
| Position, SOG, COG, trip, XTE, ETA | GPS | `--` and "GPS LOST" |
| Heading | Compass; GPS course above 1.5 kt if the compass fails | "No direction" |
| Wind, waves, swell, current, sea level, air, sea surface temperature, pressure | Hourly forecast from the last sync | "N/A"; marked OLD after 12 h |
| Chlorophyll | Satellite (NOAA VIIRS), median of each 0.25° square, with the day it was seen. Run `data_pipeline/oceanography/acquire_maharashtra_ocean_data.mjs` for a newer picture | "N/A", also under cloud |
| Official warning level | IMD bulletin in the backend | "Warnings not checked" |
| Sunrise, sunset | Calculated from position and date | `--` until the date is known |
| Depths | GEBCO contours and spot depths, approximate | "N/A" |
| Battery voltage | Voltage divider on an ADC1 pin: set `PIN_BATTERY_ADC` in `platformio.ini` | "Sensor unavailable" |
| Water, engine and battery temperature, depth sounder, barometer | No driver yet; `SensorInputs` in `ui.h` takes the temperatures | "Sensor unavailable" |

The map is built from OpenStreetMap (© OpenStreetMap contributors, ODbL) and GEBCO. **It is not an official navigation chart.**

### Files in `src/plotter/`

| File | Job |
|---|---|
| `app.cpp` | ESP32 only: display, button task, flash storage, sync |
| `ui.h`, `ui_core.cpp` | State, buttons, alerts, saving and restoring |
| `spots.cpp`, `ui_spots.cpp` | Fishing data and its file format; markers, squares, choosing, details, filters |
| `recommend.h`, `ui_recommend.cpp` | Ranking, the recommended spot, its card and mark |
| `expedition.h`, `ui_expedition.cpp` | Trip stages and arrival; the trip page and HOME |
| `limits.h`, `ui_limits.cpp` | Boundaries: data, geometry, crossings; lines, warnings and pages |
| `flash_store.h` | Safe replacement of a file in flash |
| `ui_chart.cpp`, `ui_steer.cpp`, `ui_weather.cpp`, `ui_data.cpp`, `ui_options.cpp`, `widgets.cpp` | The screens |
| `gfx.cpp`, `theme.cpp`, `units.cpp`, `buttons.cpp`, `route.cpp`, `weather.cpp`, `chart_query.cpp` | Drawing, colours, units, buttons, route maths, weather file, chart questions |
| `gen_*.cpp` | Generated by `tools/generate_assets.py` from `tools/data/` and `tools/fonts/`; `gen_limits.cpp` by `tools/build_limits.py`. Do not edit |

English and Marathi text is in `tools/data/strings.tsv`.

### Build and test

```powershell
pio run -e esp32_matsya -t upload --upload-port COM3

pip install ziglang                        # compiler for the next two
python firmware/sim/build_sim.py --test    # tests, including every screen in every colour, language and unit set
python firmware/sim/build_sim.py --test bundle.json   # also checks a saved answer of your server
python firmware/sim/build_sim.py           # rebuilds sim/index.html

pip install uharfbuzz freetype-py
python firmware/tools/generate_assets.py   # after changing strings, fonts or chart data
```

### Weather file

`marine_weather.bin` holds 24 past and 48 forecast hours for five districts, with a checksum. It comes from the same folder as the sync URL. The layout is in `src/plotter/weather.h`, `backend/app/services/marine_weather_pack.py` and `sim/mwx4.js`; change all three together.

### What survives a power cut

Trip, stage and route are saved every minute and at every change of stage, the track every 3 minutes, and an overboard position the moment it is marked. After a restart the plotter asks whether to carry on.

---

## 1. Architecture Overview

```text
+-------------------------------------------------------------------+
|                        src/main.cpp                               |
|  Boot -> Wi-Fi/BT OFF -> NVS Settings -> SD & Sensors -> Loop     |
|  - Simultaneous PREV+NEXT (>=1.5s): Emergency MOB (NVS)           |
|  - Non-blocking FreeRTOS Sync Poll & Auto-Sync Backoff            |
+---------+----------------+-----------------+----------------------+
          |                |                 |
          v                v                 v
+-----------------+ +--------------+ +------------------------------+
| NavEngine       | | SafetyGate   | | MarineFeatures & Store       |
| (nav_engine)    | | (safety_gate)| | (marine_features/store)      |
| - NEO-6M UART2  | | - 16 Rules   | | - 97 Phase4 Cells, 32 PFZ    |
| - MLX90393 I2C  | | - Coast Dist | | - MOB (NVS), Anchor Watch    |
| - Jump Filter   | | - MPA Check  | | - 16 Waypoints (NVS + CSV)   |
| - IST/UTC/Decl  | | - 16-Hist RB | | - 256-pt Track + Trip Stats  |
+-----------------+ +--------------+ +------------------------------+
          \                |                 /
           v               v                v
+-------------------------------------------------------------------+
|      MatsyaChartplotterUI (ui_chartplotter_v2.h/.cpp)             |
|  2-Strip 240x160 RGB565 Sprite (~76.8 KB) behind SpiBusGuard      |
|  - 8 Primary Screens + 5 Overlays + Persistent Safety Banner      |
|  - DAY / NIGHT / RED Palettes + Isolated Fault QA Preview         |
+-------------------------------------------------------------------+
          |                                  |
          v                                  v
+-------------------------+        +--------------------------------+
| DataSync (data_sync)    |        | ext_interfaces.h               |
| - Core 0 Wi-Fi Task     |        | - Depth/AIS/Baro/Buzzer        |
| - TLS CA + Schema v2.0  |        |   marked NOT CONNECTED         |
| - Atomic SD Replace     |        +--------------------------------+
+-------------------------+
```

### Firmware Source Modules (`firmware/src/`)

| Module | Purpose |
|---|---|
| [`platformio.ini`](platformio.ini) | Dual PlatformIO environments (`esp32_chartplotter_v2`, `esp32_garmin_classic`), `huge_app.csv` (`3.0 MB` app partition), `ST7789_DRIVER` |
| [`src/main.cpp`](src/main.cpp) | Main application state machine, 4-button debounced gestures + `PREV+NEXT` MOB combo, NVS sync persistence, dual-target entrypoint |
| [`src/config.h`](src/config.h) | Pin definitions, telemetry structs (`GpsFix`, `CompassState`, `MarineBundle`, `SeaConditions`), and `SpiBusGuard` VSPI recursive mutex |
| [`src/settings_store.h`](src/settings_store.h) / [`src/settings_store.cpp`](src/settings_store.cpp) | ESP32 NVS (`matsya_cfg`) persistence for theme, units, 8 map layers, declination, sync URL/credentials, and weather thresholds |
| [`src/marine_store.h`](src/marine_store.h) / [`src/marine_store.cpp`](src/marine_store.cpp) | Mutable runtime store (97 Phase 4 cells, 32 PFZ points, 9 harbours), 7 fishing filters, recommendation scorer, row-by-row SD tile streamer |
| [`src/nav_engine.h`](src/nav_engine.h) / [`src/nav_engine.cpp`](src/nav_engine.cpp) | `NavMath` geodesy + NEO-6M UART2 + MLX90393 I2C fusion, NVS figure-8 calibration, declination, IST/UTC clocks, jump filter |
| [`src/safety_gate.h`](src/safety_gate.h) / [`src/safety_gate.cpp`](src/safety_gate.cpp) | Independent 16-code rule engine (`INFO`/`WARNING`/`CRITICAL`), Maharashtra coast/MPA checks, acknowledge & 16-entry history |
| [`src/marine_features.h`](src/marine_features.h) / [`src/marine_features.cpp`](src/marine_features.cpp) | NVS-persisted MOB, HDOP-margin Anchor Watch, 16-slot Waypoints, 256-pt Track Recorder (`/tracks/trip_latest.csv`), Trip Computer |
| [`src/data_sync.h`](src/data_sync.h) / [`src/data_sync.cpp`](src/data_sync.cpp) | MicroSD `/marine_data.json` loader + Core 0 FreeRTOS TLS/HTTP sync worker (`/api/v1/marine_bundle`) with atomic file replacement |
| [`src/ui_chartplotter_v2.h`](src/ui_chartplotter_v2.h) / [`src/ui_chartplotter_v2.cpp`](src/ui_chartplotter_v2.cpp) | 8-screen `240x320` portrait chartplotter UI, 5 modal overlays, persistent safety banner, and `DAY`/`NIGHT`/`RED` palettes |
| [`src/ext_interfaces.h`](src/ext_interfaces.h) | Hardware interface descriptors for unattached buses (`Depth Sounder`, `AIS Receiver`, `Barometer`, `Alarm Buzzer` -> `NOT CONNECTED`) |
| [`src/ui_garmin.h`](src/ui_garmin.h) / [`src/ui_garmin.cpp`](src/ui_garmin.cpp) | Classic 3-page landscape (`320x240`) HUD target (`esp32_garmin_classic`) |

---

## 2. Verified Hardware Wiring (3.3V Logic Only)

| Module | Signal | ESP32 Label / GPIO | Notes |
|---|---|---|---|
| **Power Rails** | `3V3` / `GND` | `3V3` / `GND` | Shared breadboard `+` (3.3V) and `-` (GND) rails |
| **2.8" ST7789 SPI TFT (240x320)** | `MOSI` / `MISO` / `SCK` | `D23` / `D19` / `D18` | Shared VSPI bus protected by `SpiBusGuard` |
| | `CS` / `DC` / `RESET` | `D15` / `D2` / `D4` | Hold `BOOT` or unplug `D2` if serial flash fails |
| **MicroSD (Optional FAT32)** | `SD_CS` | `D5` (**GPIO 5**) | Optional `4 MHz` SPI; firmware falls back offline cleanly |
| **u-blox NEO-6M GY-GPS6MV2** | `TX` -> ESP32 / `RX` <- ESP32 | `RX2` (`16`) / `TX2` (`17`) | Hardware `UART2` @ `9600 bps` |
| **SmartElex MLX90393** | `SDA` / `SCL` | `D21` / `D22` | Hardware `I2C` (`0x0C..0x1B` auto-probe) |
| **4 Tactile Switches** | `PREV` / `NEXT` / `LOCK` / `PAGE` | `D32` / `D33` / `D25` / `D26` | `INPUT_PULLUP` Active LOW |

---

## 3. Screens, Overlays & Physical Controls

### Primary Screens (`PAGE` short press cycles)
1. **Marine Map** (Default boot screen): Coastline vector + optional SD raster tile (`/tiles/maha_z<z>.rgb565`), 97 Phase 4 cells, 32 PFZ markers, 9 landing centres, 256-pt breadcrumb track, 16 waypoints, Anchor circle, MOB marker, North arrow, scale bar, pan/cell-select modes.
2. **Fishing Zones**: 7 filter/sort modes (`ALL`, `HIGH`, `<=5KM`, `<=10KM`, `<=25KM`, `HAB`, `NEAR`) + Decision Assistant recommendation card (explicitly notes activity probability is not guaranteed catch).
3. **Navigation**: Rotating compass rose, True/Mag heading, SAT/HDOP/IST/UTC strip, current drift crab vector, and priority target routing (**MOB -> Active Waypoint -> PFZ Cell**).
4. **Sea Conditions**: Threshold-driven marine summary + hourly/parameter cards; marks absent feeds honestly as `UNAVAILABLE` / `STALE`.
5. **Harbour Sync**: FreeRTOS background Wi-Fi/TLS sync progress, schema `v2.0` validation, atomic SD caching, and automatic `WIFI_OFF`.
6. **Calibration**: 10s figure-8 MLX90393 calibration saved to ESP32 NVS (`matsya_mlx`).
7. **Layers & Sys**: 20-item scrollable menu (8 map layers, theme, distance/speed units, mag declination, auto-sync, wave limit, overlay tools, QA fault preview, emergency MOB).
8. **Overview**: Independent SafetyGate callout banner, 2x2 dynamic KPIs, and 5 coastal district rows.

### Modal Overlays
- **SafetyGate (`MOVL_SAFETY`)**: Active safety alerts, coast proximity, acknowledge actions, and 16-entry history ring buffer (`LONG PREV` on Overview/Nav/Sea Conditions or Screen 8).
- **MOB Alert (`MOVL_MOB`)**: Triggered anywhere via **simultaneous `PREV + NEXT >= 1.5s`** (or Screen 8 item 20); NVS-persisted rescue range/bearing/steer.
- **Anchor Watch (`MOVL_ANCHOR`)**: Arms anchor circle at valid GPS fix with HDOP margin (`LONG NEXT` on Sea Conditions or Screen 8).
- **Marine Tools (`MOVL_MARINE_TOOLS`)**: Tabbed `Waypoints` (16 slots), `Trip Comp` (distance/timers/max-avg SOG/track log), and `Harbours` (`LONG NEXT` on Overview or Screen 8).
- **System Diagnostics (`MOVL_DIAGNOSTICS`)**: 2-page live sensor/heap/flash/sync status + honest `NOT CONNECTED` external hardware buses (`Depth Sounder`, `AIS Receiver`, `Barometer`, `Alarm Buzzer`).

### Button Mapping
- `PREV` / `NEXT`: Scroll / Prev-Next cell / Cursor up-down (Long `0.9s`: Context action — Center Boat, Pan Mode, Filter Mode, Open Safety/Tools/Anchor, Delete Waypoint).
- `LOCK`: Lock target / Toggle / Acknowledge / Arm (`Hold 2.5s`: Compass Calibration).
- `PAGE`: Next screen / Close overlay (`Double-tap`: Cycle `DAY` -> `NIGHT` -> `RED`; `Hold 3.0s`: Harbour Wi-Fi Sync).
- **`PREV + NEXT` (Simultaneous >= `1.5s`)**: Emergency Man Overboard (MOB).

---

## 4. Backend Sync Contract (`GET /api/v1/marine_bundle`)

FastAPI endpoint (`backend/app/api/v1/marine.py`) and local dev server (`scripts/dev-server/local_api_server.js`) serve `schema_version: "2.0"` JSON payloads consumed by `DataSync` (default target configurable via NVS `matsya_cfg` or `secrets.h`):
- `schema_version`, `generated_at`, `source`, `region`, `bundle_bytes`
- `conditions`: `safety_status`, `advisory_source`, `wave_height_m`, `wave_period_s`, `wind_speed_kts`, `wind_dir`, `sst_c`, `current_speed_kts`, `current_dir_deg`, `tide_state`, `optimal_window`, `sunrise_ist`, `sunset_ist`, `is_stale`, `districts[5]`
- `spots[]` (top fishing spots), `cells[]` (97 grid cells), `pfz[]` (INCOIS advisories, up to 128)
- `provenance`: `model_version`, `prediction_mode`, `prediction_timestamp`, `prediction_freshness`, `pfz_issued_at`, `pfz_valid_until`, `chlorophyll_observed_at`
- `cells[].chl_x100`: satellite chlorophyll, mg/m³ × 100, or null
- Response header `X-Content-CRC32`: checksum of the body, 8 hex digits

---

## 5. Build & Upload in PlatformIO

```powershell
# Build both firmware environments
pio run -e esp32_chartplotter_v2 -e esp32_garmin_classic

# Upload default 8-screen Portrait ST7789 Chartplotter
pio run -e esp32_chartplotter_v2 -t upload --upload-port COM3
pio device monitor -b 115200
```

### Known Hardware Limitations
- Depth sounder, AIS receiver, barometer, and buzzer alarm hardware are **not connected** in the current bench build; Screen `System Diags` (`2/2 EXT`) reports each as `NOT CONNECTED`.
- Without a valid outdoor GNSS fix (`gps.valid == false`), Anchor Watch arming is refused and coast/MPA checks report `--` rather than inventing coordinates.
- If colours appear inverted on the ST7789 panel, toggle `-DMATSYA_TFT_INVERT=1` in [`platformio.ini`](platformio.ini).
