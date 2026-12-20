# MatsyaAI Marine Chartplotter — Firmware Development Milestones

**Target Hardware:** DOIT ESP32 DEVKIT V1 (`ESP32-D0WD-V3`) + 2.8" `240×320` ST7789 SPI TFT + SmartElex MLX90393 Magnetometer (I2C) + u-blox NEO-6M GY-GPS6MV2 (UART2) + 4 Tactile Switches (`GPIO 32/33/25/26`) + Optional FAT32 MicroSD (`CS=5`).

---

## Milestone 0 — Existing Project Audit (`DONE`)
- Audited PlatformIO configuration, all source files, memory/flash footprint (`default.csv` hit `92.7%` flash), backend routes (`/api/v1/marine_bundle` missing in backend), and hardcoded UI values.
- Confirmed single entry point in `src/main.cpp` and verified zero entry-point conflicts.

## Milestone 1 — Partition Upgrade, NVS Settings & Garmin UI Foundation (`DONE`)
- Switched partition table to `huge_app.csv` (`3.0 MB` app partition, freeing ~1.9 MB flash).
- Created `src/settings_store.h/.cpp` persisting themes, units, layers, magnetic declination, Wi-Fi/sync config, and safety thresholds in ESP32 NVS (`matsya_cfg`).
- Removed hardcoded default Wi-Fi password from `src/config.h` (`secrets.h` + NVS).
- Refined DAY / NIGHT / RED palettes, isolated `faultPreviewMask` from live `alerts`, added reusable card/badge/loading/soft-key button highlight & toast popup primitives in `src/ui_chartplotter_v2.h/.cpp`.

## Milestone 2 — Mutable Runtime Store & Upgraded Marine Chart Engine (`DONE`)
- Created `src/marine_store.h/.cpp` holding all 97 Phase 4 cells, 32 PFZ slots, landing centre nearest lookup, and row-by-row SD tile streaming (`tryDrawSdBasemapTile`) with graceful offline vector fallback.
- Upgraded `Marine Map` boot screen (`drawMarineChartScreen`) with lat/lon graticule & edge labels, North arrow, dynamic scale bar, Maharashtra city labels, boat heading arrow, pan mode (`NEXT` long hold), and Return-to-Boat (`PREV` long hold).

## Milestone 3 — Advanced GPS, Compass & Garmin Navigation HUD (`DONE`)
- Extended `NavEngine` (`src/nav_engine.h/.cpp`) with NVS-configurable magnetic declination, altitude, UTC + IST clocks, GPS data age, HDOP degradation warning, and 2-sample position-jump glitch filtering (`> 250 m / <= 2.5 s`).
- Rebuilt `Navigation` HUD (`drawCompassNavScreen`) with large True/Mag heading readout, SAT/HDOP/UTC/IST strip, rotating compass rose, boat chevron, current-compensated steering vector using real `MarineBundle` current (no hardcoded current), `kt`/`km/h` toggle, and 250 m arrival toast notification.

## Milestone 4 — Intelligent Fishing Zone System & Decision Assistant (`DONE`)
- Added 7 filter/sort modes (`ALL`, `HIGH`, `<=5KM`, `<=10KM`, `<=25KM`, `HAB`, `NEAR`) in `src/marine_store.h/.cpp`.
- Added Fishing Decision Assistant recommendation card (`recommendBestZone`) explaining why a zone was chosen plus explicit non-catch disclaimer.

## Milestone 5 — Honest Overview & Sea Conditions (`DONE`)
- Added `DistrictCondition` structs and threshold-checked weather cards in `src/ui_chartplotter_v2.cpp` + `src/data_sync.cpp`.
- Removed hardcoded `"SAFE_CONFIRMED"`, `"120 zones"`, and fabricated district wave math; offline/unavailable values display `"NO_WARN_DATA"` / `"UNAVAILABLE"` / `"STALE"`.

## Milestone 6 — Real `/api/v1/marine_bundle` Backend + Non-Blocking FreeRTOS Sync (`DONE`)
- Implemented `GET /api/v1/marine_bundle` (`schema_version: "2.0"`) in FastAPI (`backend/app/api/v1/marine.py`), dev server (`scripts/dev-server/local_api_server.js`), and `backend/tests/test_marine_bundle_api.py`.
- Implemented non-blocking FreeRTOS sync worker (`xTaskCreatePinnedToCore` on core 0, `WiFiClientSecure` TLS CA / SD `/certs/root_ca.pem` validation, schema `1.0`/`2.0` + Maharashtra bounds validation, `/marine_data.tmp` size+magic verification before atomic replace, unconditional `WIFI_OFF`, and backoff auto-sync).

## Milestone 7 — Independent SafetyGate & Alerts Overlay (`DONE`)
- Created `src/safety_gate.h/.cpp` implementing `SafetyGateManager gSafetyGate` with `SG_INFO`, `SG_WARNING`, and `SG_CRITICAL` across 16 rule codes (`SGC_GPS_LOST`..`SGC_ANCHOR_DRAG`) evaluated independently of ML predictions.
- Computes distance to an independent Maharashtra coastline polyline (`kSafetyCoast`), protected/shallow zones (Malvan Marine Sanctuary, Thane Creek Flamingo Sanctuary, Vengurla Rocks, Angria Reef), and target onshore proximity.
- Added persistent top `SafetyBanner` (`y = 24..40` on `Overview`, `Marine Map`, `Navigation`) and scrollable `SafetyGate` overlay (`MOVL_SAFETY`) with `ACK` (`LOCK` / `LONG NEXT`) and 16-entry history ring buffer.

## Milestone 8 — Advanced Marine Features & External Interfaces (`DONE`)
- Created `src/ext_interfaces.h` declaring future optional buses (`Depth Sounder`, `AIS Receiver`, `Barometer`, `Alarm Buzzer`), all explicitly reporting `NOT CONNECTED`.
- Created `src/marine_features.h/.cpp` (`MarineFeaturesManager gMarineFeatures`):
  - **MOB (Man Overboard):** Simultaneous `PREV + NEXT >= 1.5s` (or Screen 8 item) persists MOB lat/lon to ESP32 NVS (`matsya_mob`), takes top navigation target priority, and shows red rescue overlay/map marker.
  - **Anchor Watch:** Swing circle monitor with HDOP-aware tolerance margin (`4..25 m`), `+/- 10m` radius adjustment, map ring, and `SafetyGate` CRITICAL drag alert.
  - **16-Slot Waypoint Manager:** Persisted in NVS (`matsya_wpt`) + exported to SD `/waypoints.csv`.
  - **256-pt Track Recorder & Trip Computer:** Compact ring buffer (`track_`), SD `/tracks/trip_latest.csv` logging under `SpiBusGuard(SPI_DEV_SD)`, moving/total elapsed timers, max/avg SOG, and chart breadcrumb line.
  - **Landing Centre Assistant:** Live range/bearing to Maharashtra's 9 coastal landing centres with nearest-harbour highlighting and one-press navigation.

## Milestone 9 — Expanded Screen 8, System Diagnostics & Isolated Fault Preview (`DONE`)
- Expanded Screen 8 (`Layers & Sys`) to a scrollable 20-item menu covering all 8 chart layers, Display Theme, Distance/Speed units, NVS Magnetic Declination (`-2.0..+1.0 deg`), Auto Harbour Sync toggle, Wave Alert limit, overlay launchers (`Safety Alerts`, `Wpts / Trip / Hbr`, `Anchor Watch`, `System Diags`), isolated QA `Fault Preview`, and emergency `Trigger MOB`.
- Implemented 2-page `MOVL_DIAGNOSTICS` (`1/2 SYS`: FW/schema, GNSS chars/HDOP, MLX90393 raw XYZ, SD/Wi-Fi state, sync stats, FreeHeap/MinHeap, Flash usage, Uptime; `2/2 EXT`: `NOT CONNECTED` external interfaces + verified ESP32 pin map).

## Milestone 10 — Final Verification & Documentation (`DONE`)
- Built both `esp32_chartplotter_v2` and `esp32_garmin_classic` cleanly under `huge_app.csv` with static RAM `< 21%` and 2-strip `240x160` RGB565 rendering.
- Verified backend API integration tests and hardware/serial upload status.

## Milestone 13 — Trip, HOME and Maritime Boundaries (`TESTED ON PC, FLASHED AND BOOTS; GPS TRIP NOT YET TRIED OUTDOORS`)
- Going to a spot opens a trip page with the boat moving on the map, arrival from several good positions, and HOME as a place the skipper chooses.
- Boundaries and protected areas come from named sources instead of four hand-made circles, with warnings before and at the crossing, and a list of the last eight.
- To check on the device: boat movement with the real GPS, arrival and drift at a mooring, heading on the boat, drawing time with boundaries, the boundary file in a real sync.

## Milestone 12 — Offline Fishing Data (`BUILT AND TESTED ON PC, REAL WI-FI SYNC NOT YET TRIED`)
- The whole `marine_bundle` (97 cells with their grid squares, all INCOIS zones instead of the first 32, named spots, conditions, provenance) is stored in LittleFS, shown on the chart and can be navigated to without a network or SD card.
- Downloads go to flash and are checked after Wi-Fi is off; the old package is replaced only by a verified one. Root certificates are in the firmware.

## Milestone 11 — Matsya Plotter Interface (`BOOTS ON HARDWARE`)
- New default environment `esp32_matsya`: chart, steer, weather, data, waypoints and options in `src/plotter/`, in English and Marathi, with day, night and red colours.
- Same code runs in the browser simulator (`sim/index.html`) and the PC tests (`tests/test_plotter.cpp`).
- Hourly weather file from `GET /api/v1/marine_weather.bin`. The bundle now reports the current hour instead of midnight UTC, and warning severity instead of feed status.
- To check on the device: drawing time (printed on the serial monitor every 10 s), colours in sunlight, button feel, compass setup on the boat, real Wi-Fi sync, and power cuts.
- Recommended fishing spot: the plotter ranks the server's valid predictions by probability and distance, leaves out expired and unsafe ones, and shows the best on a card under the chart. OK, OK goes there. Explore map steps through the nearest markers or moves the map under a cross. Tested on a PC, not yet on the boat.
