# 🐟 MatsyaAI Maharashtra

**End-to-End Marine Decision-Support Platform, Phase 4 SpatioOcean ML Engine, Offline Expedition PWA, Community Intelligence Network & ESP32 Hardware Marine Chartplotter for Maharashtra's Coastal Waters**

[![Region](https://img.shields.io/badge/Region-Maharashtra%20Coast%20(15.3%C2%B0N--20.3%C2%B0N)-0b6bcb)](#geographic-scope--canonical-landing-centres)
[![ML Engine](https://img.shields.io/badge/ML-Phase4__SpatioOcean__v1%20(ROC--AUC%200.9254)-067647)](#3-phase-4-spatioocean-machine-learning-engine)
[![Calibration](https://img.shields.io/badge/Calibration-Dual%20Platt%20(ECE%200.0067)-1d5fb4)](#dual-platt-probability-calibration)
[![Firmware](https://img.shields.io/badge/ESP32%20Firmware-ST7789%20240%C3%97320%20%7C%20RAM%2020.7%25-38bdf8)](#7-esp32-hardware-marine-chartplotter-firmware)
[![Backend Tests](https://img.shields.io/badge/Pytest-34%20Passed-22c55e)](#11-end-to-end-verification-matrix)

MatsyaAI is a fisherman-first maritime intelligence ecosystem built for small-scale and mechanized vessels operating along the **720 km Maharashtra coastline** (**Palghar, Thane, Mumbai, Raigad, Ratnagiri, and Sindhudurg**). It fuses multi-agency oceanographic feeds, satellite remote sensing, deterministic maritime safety governance, an installable bilingual (**English / मराठी**) offline Progressive Web App, a privacy-preserving fisherman community network, and a **Garmin-inspired physical ESP32 chartplotter** to answer three vital questions before and during every voyage:

1. **Can I safely go to sea right now?** — Evaluated by an independent, deterministic **SafetyGate** engine (wave height, wind speed, swell period, official IMD advisories, shore proximity, and Marine Protected Areas) that **never** gets overridden by fishing predictions.
2. **Where are the highest-probability, fuel-efficient fishing zones today?** — Evaluated across **97 coastal & offshore `0.25° × 0.25°` grid cells** by the two-stage **`Phase4_SpatioOcean_v1`** model (`175,764` 5-year causal samples, dual Platt calibration) alongside official **INCOIS Potential Fishing Zone (PFZ)** advisories.
3. **How do I navigate there and return safely with zero cellular signal offshore?** — Delivered through both the **Offline Expedition PWA** (IndexedDB voyage packages + live GPS/compass HUD) and the **standalone 4-button ESP32 Marine Chartplotter** (`2.8"` `240×320` ST7789 TFT + `NEO-6M` GPS + `MLX90393` 3-axis magnetometer + `NVS/SD` offline bundle cache).

---

## Table of Contents

1. [System Architecture](#1-system-architecture)
2. [Official Oceanographic & Meteorological Data Sources](#2-official-oceanographic--meteorological-data-sources)
3. [Phase 4 SpatioOcean Machine Learning Engine](#3-phase-4-spatioocean-machine-learning-engine)
4. [Independent Marine SafetyGate Governance](#4-independent-marine-safetygate-governance)
5. [Bilingual Web Platform & Offline Expedition PWA](#5-bilingual-web-platform--offline-expedition-pwa)
6. [Community Intelligence Network (`k`-Anonymity & ML Isolation)](#6-community-intelligence-network-k-anonymity--ml-isolation)
7. [ESP32 Hardware Marine Chartplotter (`firmware/`)](#7-esp32-hardware-marine-chartplotter-firmware)
8. [REST API & `/api/v1/marine_bundle` Hardware Contract](#8-rest-api--apiv1marine_bundle-hardware-contract)
9. [Complete Repository Structure](#9-complete-repository-structure)
10. [Installation, Local Development & Production Deployment](#10-installation-local-development--production-deployment)
11. [End-to-End Verification Matrix](#11-end-to-end-verification-matrix)
12. [Geographic Scope & Canonical Landing Centres](#12-geographic-scope--canonical-landing-centres)
13. [Environment Variables & Security Controls](#13-environment-variables--security-controls)
14. [Documentation Index](#14-documentation-index)
15. [Data Integrity Policy & Maritime Disclaimer](#15-data-integrity-policy--maritime-disclaimer)

---

## 1. System Architecture

```mermaid
flowchart TD
    subgraph Sources["1. Official & Satellite Data Feeds"]
        INCOIS["INCOIS PFZ Advisories"]
        IMD["IMD Coastal Weather Warnings"]
        OM["Open-Meteo Marine & Wind Forecast"]
        SAT["NASA MUR SST · NOAA VIIRS Chl-a · CMEMS U/V Currents"]
        BATHY["GEBCO 30 arc-sec Bathymetry & Malvan MPA"]
        GFW["Global Fishing Watch (GFW v3) 5-Year AIS Corpus"]
    end

    subgraph Core["2. Storage, ML & Safety Governance"]
        ING["Ingestion & Provenance Workers<br/>(data_pipeline/ · backend/app/services/)"]
        DB[("PostgreSQL 16 + PostGIS 3.4<br/>& Offline GeoJSON / Snapshots")]
        P4["Phase4_SpatioOcean_v1<br/>Stage 1 Habitat (32 feats) → Stage 2 Operational (50 feats)<br/>Dual Platt Calibrators (Daily & Seasonal)"]
        SG["Independent SafetyGate<br/>Wave · Wind · IMD · Coastline · MPA · Freshness"]
    end

    subgraph API["3. Backend Service Layer (FastAPI / Local Dev Node Server)"]
        REST["/api/v1/map · /predictions · /pfz · /sources<br/>/expedition/* · /community/*"]
        BUNDLE["/api/v1/marine_bundle (Schema v2.0)<br/>Compact Hardware & Offline Telemetry Payload"]
    end

    subgraph Clients["4. Fisherman Interfaces (Online & Zero-Connectivity At Sea)"]
        WEB["React 19 + Leaflet Web Dashboard<br/>(Bilingual EN/MR · Multi-Layer Ocean Map)"]
        PWA["Offline Expedition PWA (#expedition)<br/>(IndexedDB · 72h Route Package · Catch Sync)"]
        ESP["ESP32 Marine Chartplotter (firmware/)<br/>240×320 ST7789 · NEO-6M GPS · MLX90393 Compass<br/>4 Tactile Buttons · 16-Rule Embedded SafetyGate"]
    end

    Sources --> ING --> DB
    GFW --> P4
    DB --> P4
    DB --> SG
    P4 --> REST
    P4 --> BUNDLE
    SG --> REST
    SG --> BUNDLE
    REST --> WEB
    REST --> PWA
    BUNDLE --> ESP
```

---

## 2. Official Oceanographic & Meteorological Data Sources

MatsyaAI enforces a **Zero-Fabrication Data Policy**: every environmental layer carries explicit timestamps, source provenance, and staleness flags.

| Domain | Source / Dataset | Spatial / Temporal Resolution | Usage in MatsyaAI |
|--------|------------------|-------------------------------|-------------------|
| **Potential Fishing Zones** | **INCOIS** (Indian National Centre for Ocean Information Services) | Sectoral advisories & coordinates | Official PFZ overlays on Web Map, Expedition packages & ESP32 Chart (`pfz[]`) |
| **Coastal Warnings** | **IMD** (India Meteorological Department) | District & coastal bulletins | Independent SafetyGate hazard override & expiry enforcement |
| **Sea Surface Temperature** | **NASA JPL MUR SST** (`GHRSST` Level-4) | `0.01°` daily multi-scale ultra-high resolution | Stage 1/2 `sst` & thermal front magnitude (`\|∇SST\|`), offline map contours, ESP32 SST card |
| **Chlorophyll-*a*** | **NOAA / NASA SNPP VIIRS Chl-*a*** | `4 km` daily + 3/7/14-day cloud-resilient trailing means | Primary productivity & upwelling proxy (`chl_a`, `chl_a_lag14_mean`, `chl_a_anomaly`) |
| **Bathymetry & Slope** | **GEBCO** 30 arc-second global grid | `~900 m` (`100%` coverage across all 97 cells) | `depth_m`, `seabed_slope`, and `10m / 20m / 50m / 100m` vector depth contours |
| **Ocean Currents** | **Copernicus Marine (CMEMS)** Global Ocean Physics | Daily surface `U/V` velocity vectors | `ocean_current_velocity`, `current_convergence_proxy`, drift vectors & ESP32 steering HUD |
| **Waves, Swell & Wind** | **Open-Meteo Marine & Weather Forecast API** | Hourly coastal & route grid (`72h` window) | Significant wave height, wave period, swell height, `10 m` wind speed/direction, 5-district bars |
| **Historical Effort Target** | **Global Fishing Watch (GFW v3)** apparent fishing effort | Daily `0.25°` gridded fishing hours (`2020–2024`) | Ground-truth supervised label (`apparent fishing hours > 1.0 h` next calendar day) |
| **Protected Areas** | **Malvan Marine Wildlife Sanctuary & Coastal MPAs** | Verified polygon boundaries | Map restricted-zone overlay & SafetyGate `SGC_MPA_ZONE` proximity alert |

---

## 3. Phase 4 SpatioOcean Machine Learning Engine

> **Model ID:** `Phase4_SpatioOcean_v1` (`p4_20261125T213628Z_0453e792`)  
> **Pipeline & Audits:** `ml/models/phase4_pipeline.py`, `ml/evaluation/leakage_validator.py`, `ml/evaluation/phase4_probability_audit.py`  
> **Production Artifacts:** `backend/app/ml/artifacts/`

### Scientific Design & Chronological Split

Random K-fold splitting on spatiotemporal ocean panels leaks adjacent-day and adjacent-cell autocorrelation. `Phase4_SpatioOcean_v1` enforces a **strict multi-year chronological split** across **`175,764` cell-days** (`97` unique `0.25° × 0.25°` Maharashtra cells, `15.625°N–20.125°N`, `72.125°E–73.875°E`):

| Partition | Date Range | Cell-Day Samples | Positives (`>1.0h`) | Role |
|-----------|------------|-----------------:|--------------------:|------|
| **Training** | `2020-01-15` → `2023-03-17` | `96,224` | `8,312` | 6-fold expanding-window Stage 1 OOF + Stage 2 training |
| **Validation** | `2023-03-18` → `2023-12-31` | `28,033` | `1,288` (`4.59%`) | Dual Platt calibration fitting & operating threshold selection |
| **Holdout Test** | `2024-01-01` → `2024-12-30` | `35,405` | `2,165` (`6.11%`) | Strictly unseen full-year operational evaluation |

### Two-Stage Causal Feature Architecture (`Leakage Validator: PASS`)

1. **Stage 1 — Pure Oceanographic Habitat Suitability (`32` Features, Zero AIS Inputs):**
   - Uses thermal (`sst`, `sst_spatial_gradient`), biological (`chl_a`, `chl_a_lag3/7/14_mean`, `chl_a_anomaly`), bathymetric (`depth_m`, `seabed_slope`), dynamic (`wave_height`, `wave_period`, `wave_direction_sin/cos`, `swell_wave_height`, `ocean_current_velocity`, `current_convergence_proxy`, `wind_speed`), geographic (`latitude`, `longitude`, `distance_to_coast_km`, `is_coastal`), calendar harmonics (`sin/cos_day_of_year`), and explicit missingness indicators (`*_isna`).
   - Generates out-of-fold `habitat_suitability_score` via **6 chronological expanding-window folds** so zero future target information enters Stage 2.
2. **Stage 2 — Operational Spatio-Temporal Classifier (`50` Features):**
   - Fuses `habitat_suitability_score` + `31` environmental/geographic features + `10` strictly causal self-effort lags (`1d, 2d, 3d, 7d mean/max/std/pos_freq, 14d mean, regional_T`) + `7` spatial neighbor ring features (`1-ring 0.25°` and `2-ring 0.50°` fleet context).
   - Reduces raw self-cell AIS persistence reliance from `95.26%` (Phase 3 baseline) down to `78.86%` (`-16.40 pts`), more than doubling non-AIS environmental & spatial signal share.

### Holdout Evaluation Performance (`2024` Unseen Full Year, `n = 35,405`)

| Metric | Validation (`2023`) | Holdout Test (`2024`) | Notes |
|--------|--------------------:|----------------------:|-------|
| **ROC-AUC** | `0.9160` | **`0.9254`** | Strong discrimination across 97 coastal/offshore cells |
| **PR-AUC** | `0.4302` | **`0.5444`** | Nearly `9×` lift over `6.11%` base prevalence |
| **Expected Calibration Error (ECE)** | `0.004245` | **`0.006678`** | `~64×` better calibrated than uncalibrated Stage 1 (`0.2734`) |
| **Brier Score** | `0.0329` | **`0.0387`** | Sharp, well-calibrated probability estimates |
| **Precision / Recall / F1 (`thr=0.23`)** | `0.457 / 0.469 / 0.463` | **`0.507 / 0.556 / 0.531`** | Balanced operational classification (`TP=1,204`, `TN=32,070`) |
| **Top-5 Ranking Precision (`P@5`)** | `39.41%` (active days) | **`50.04%`** (active days) | `38.25%` across all calendar days |
| **Top-10 Ranking Precision (`P@10`)** | `32.52%` (active days) | **`40.11%`** (active days) | `30.66%` across all calendar days |

### Dual Platt Probability Calibration

To handle both real-time operational feeds and AIS-delayed seasonal climatology cleanly without probability distortion—and audited against double-calibration suppression (`live_max_abs_diff_vs_single_pass = 0.0`):

$$P_{\text{cal}}(y = 1 \mid z) = \frac{1}{1 + \exp(-(a \cdot z + b))}$$

- **Daily Operational Calibrator (`phase4_calibrator.joblib`):** $a = 1.000473$, $b = -2.447351$, threshold $= 0.23$
- **Seasonal Climatology Calibrator (`phase4_seasonal_calibrator.joblib`):** $a = 0.517074$, $b = -2.819718$, threshold $= 0.12$

---

## 4. Independent Marine SafetyGate Governance

SafetyGate runs as a decoupled deterministic rule engine on **all three runtimes** (FastAPI Backend, Offline Expedition PWA in TypeScript, and ESP32 Firmware in C++ `firmware/src/safety_gate.h/.cpp`). High fishing probability **never** masks a hazardous sea state.

### 16 Embedded & Platform SafetyGate Rules

| Category | Alert Codes | Trigger Condition | Severity |
|----------|-------------|-------------------|----------|
| **GNSS Integrity** | `SGC_GPS_LOST`, `SGC_GPS_STALE`, `SGC_HDOP_DEGRADED`, `SGC_GPS_JUMP` | No 3D/2D fix, sentence age `> 5s`, HDOP `> 2.5`, or instantaneous position jump | `WARNING` / `CRITICAL` |
| **Marine Weather** | `SGC_HIGH_WAVE`, `SGC_HIGH_WIND`, `SGC_OFFICIAL_WARN`, `SGC_LOW_VISIBILITY` | Waves/wind exceed user safety profile (default `1.8m` warn / `2.5m` crit; `18kt` / `25kt`) or active IMD coastal warning | `WARNING` / `CRITICAL` |
| **Coastal & Spatial** | `SGC_SHORE_PROX`, `SGC_MPA_ZONE`, `SGC_TARGET_ON_SHORE` | Vessel `< 500 m` from Maharashtra shoreline, entering Malvan/coastal MPA polygon, or locked target east of coastline | `WARNING` / `CRITICAL` |
| **Emergencies** | `SGC_MOB_ACTIVE`, `SGC_ANCHOR_DRAG` | Active Man Overboard beacon or GPS drift exceeding anchor swing radius + HDOP margin | `CRITICAL` |
| **Device & Freshness** | `SGC_COMPASS_FAULT`, `SGC_SD_ABSENT`, `SGC_SYNC_STALE` | Magnetometer I2C disconnect/saturation, missing SD card, or expired/stale forecast bundle | `INFO` / `WARNING` |

---

## 5. Bilingual Web Platform & Offline Expedition PWA

Located in `frontend/` (React 19 + TypeScript + Vite + Leaflet + IndexedDB + Service Worker):

- **Public Marine Landing Experience (`HomePage.tsx`, `src/website/`):** Interactive underwater/ocean canvas visuals, live coastal telemetry preview, and direct launch into the operational platform.
- **Operational Dashboard (`Overview`, `MarineMap`, `Safety`, `Weather`, `Districts`, `Navigation`):**
  - Renders all **97 Phase 4 `0.25°` prediction cells** colored by calibrated activity tier, selectable for full habitat/consistency breakdowns.
  - Toggleable scientific overlays: **INCOIS PFZ**, **GEBCO Bathymetry (`10/20/50/100m`)**, **MUR SST**, **VIIRS Chl-*a***, **CMEMS Ocean Currents**, **9 Canonical Harbours**, and **Malvan MPA**.
  - Full **English (`EN`)** and **Marathi (`मराठी`)** localization (`frontend/src/i18n/`).
- **Offline Expedition Mode (`/#expedition`, `frontend/src/expedition/`):**
  1. **Plan (In Harbour):** Pick departure harbour + target cell/PFZ. Backend builds a signed **Expedition Package** (`POST /api/v1/expedition/packages`) containing route waypoints, emergency return harbours, IMD warnings with expiry timestamps, 72-hour route wave/wind forecast, and AI grid cells.
  2. **Download:** Precaches offline shoreline & bathymetry GeoJSON layers into browser IndexedDB/Cache Storage and computes package `valid_until` as the earliest component expiry.
  3. **At Sea (Zero Signal):** Real-time helm HUD driven by device GPS & compass—live bearing, distance, cross-track error (XTE), ETA, nearest safe harbour escape vector, 30s/50m breadcrumb track recording, and offline SafetyGate re-evaluation (**expired forecasts automatically downgrade from safe**).
  4. **Catch Log & Harbour Sync:** Offline catch/effort logging with idempotent upload (`POST /api/v1/expedition/sync`) when connectivity returns.

---

## 6. Community Intelligence Network (`k`-Anonymity & ML Isolation)

Small artisanal boats across Maharashtra rarely carry satellite AIS transponders. MatsyaAI's **Community Intelligence Network** (`backend/app/api/v1/community.py`, `frontend/src/community/`, `ml/community/`) bridges this data gap safely:

- **Strict Production ML Isolation:** Community trip reports are stored in dedicated PostGIS tables (`fishing_trips`, `fishing_catches`, `trip_observations`, `trip_media`) and **never** automatically overwrite or poison frozen `Phase4_SpatioOcean_v1` weights.
- **`k`-Anonymity Public Map Privacy:** Exact GPS points belong strictly to the submitting fisherman and authorized reviewers. Public aggregation (`GET /api/v1/community/map/aggregated`) reveals a `0.25°` grid summary **only when `>= 3` verified reports from `>= 2` distinct contributors** exist in that cell.
- **Ethical Incentive Structure:** Non-quantity contribution ledger (`contribution_history`) awards identical completeness points to honest **zero-catch** trips (`CPUE = 0.0`) and positive catches so fishermen are never incentivized to exaggerate weights.
- **16 Seeded Maharashtra Commercial Species:** Bilingual English, Marathi, and scientific taxonomy with biological plausibility weight checks.
- **Hardened Security:** `PBKDF2-SHA256` password hashing, `HMAC-SHA256` bearer tokens, explicit data/ML consent toggles, idempotent `client_submission_id` offline submissions, and private photo storage isolated outside static web roots.

---

## 7. ESP32 Hardware Marine Chartplotter (`firmware/`)

MatsyaAI includes a complete, production-verified embedded C++ firmware (`firmware/`) turning an inexpensive ESP32 + 2.8" SPI TFT + GPS + Magnetometer into a rugged, Garmin-inspired physical marine chartplotter.

### Bill of Materials & Verified Breadboard Pinout

> **Power Rule:** All modules operate on the **shared `3.3V` (`3V3`)** and **`GND`** breadboard rails. Never connect `5V / VIN` to the ST7789 logic, MLX90393, or NEO-6M signal pins. Disconnect USB before rewiring.

| Hardware Component | Module Pin | ESP32 Pin (`DOIT DEVKIT V1`) | Bus / Protocol | Purpose |
|--------------------|------------|-----------------------------:|----------------|---------|
| **2.8" SPI TFT (`ST7789`, `240×320`)** | `VCC` & `LED` | Shared `3V3` (`+`) Rail | `3.3V` Power | Display logic & backlight |
| | `GND` | Shared `GND` (`-`) Rail | Ground | Common ground |
| | `SDI (MOSI)` | `GPIO 23` | `VSPI` (`40 MHz`) | Shared SPI Master-Out |
| | `SDO (MISO)` | `GPIO 19` | `VSPI` | Shared SPI Master-In |
| | `SCK` | `GPIO 18` | `VSPI` | Shared SPI Clock |
| | `CS` | `GPIO 15` | `VSPI` CS0 | Display chip select (`SpiBusGuard`) |
| | `DC` | `GPIO 2` | Control | Data / Command select |
| | `RESET` | `GPIO 4` | Control | Hardware display reset |
| | `T_CLK..T_IRQ` | *Leave Disconnected* | — | Touch disabled (`-DTOUCH_CS=-1`); 4 physical buttons used |
| **Onboard SD Slot *(Optional)*** | `SD_CS` | `GPIO 5` | `VSPI` CS1 (`4 MHz`) | Shares `GPIO 23 / 19 / 18` (FAT32 card via SD adapter) |
| **u-blox NEO-6M GPS (`GY-GPS6MV2`)** | `VCC` / `GND` | `3V3` / `GND` Rails | Power | Active ceramic patch antenna via U.FL |
| | `GPS TX` | `GPIO 16` (`RX2`) | `UART2` (`9600 bps`) | NMEA stream into ESP32 |
| | `GPS RX` | `GPIO 17` (`TX2`) | `UART2` (`9600 bps`) | ESP32 commands to GPS |
| **SmartElex MLX90393 Compass** | `3.3V` / `GND` | `3V3` / `GND` Rails | Power | 3-axis Hall magnetometer |
| | `SDA` | `GPIO 21` | `I2C` (`400 kHz`) | Magnetometer data |
| | `SCL` | `GPIO 22` | `I2C` (`400 kHz`) | Magnetometer clock |
| **4 Physical Tactile Buttons** | `PREV` (`◀`) | `GPIO 32` → Button → `GND` | `INPUT_PULLUP` | Active `LOW` debounced key |
| | `NEXT` (`▶`) | `GPIO 33` → Button → `GND` | `INPUT_PULLUP` | Active `LOW` debounced key |
| | `LOCK` (`●`) | `GPIO 25` → Button → `GND` | `INPUT_PULLUP` | Active `LOW` debounced key |
| | `PAGE` (`☰`) | `GPIO 26` → Button → `GND` | `INPUT_PULLUP` | Active `LOW` debounced key |

### Embedded Systems Engineering Highlights

- **Zero-Flicker Double-Strip Rendering (`76.8 KB` Budget):** Instead of allocating a `153.6 KB` full-screen RGB565 framebuffer that fragments ESP32 heap during TLS handshakes, `MatsyaChartplotterUI` renders each `240×320` frame in two `240×160` passes (`TFT_eSprite`), keeping total static RAM usage at **`20.7%` (`67,992 B / 327,680 B`)**.
- **Recursive Mutex SPI Arbitration (`SpiBusGuard`):** Prevents bus collisions between `40 MHz` ST7789 sprite pushes and `4 MHz` FAT32 SD card transactions on shared `VSPI`.
- **Dual-Core Non-Blocking Sync & Battery Protection:** Harbour Wi-Fi/TLS synchronization runs in an isolated FreeRTOS task on **Core 0** while **Core 1** maintains deterministic GPS NMEA parsing, compass circular smoothing, and UI responsiveness. `WifiRadioOffGuard` powers down Wi-Fi and Bluetooth (`WIFI_OFF`, `btStop()`) immediately after sync.
- **3 Sunlight & Night-Vision Themes:** **At-Sea Dark (`MATSYA_THEME_DARK`, default boot)**, **Daylight Sun (`MATSYA_THEME_LIGHT`)**, and **Night-Watch Red (`MATSYA_THEME_RED`)** switchable instantaneously at runtime (`2× PAGE`).

### 9 Primary Screens & 5 Tactical Overlays

| # | Screen Enum | Title | Core Functionality |
|--:|-------------|-------|--------------------|
| `0` | `MSCR_HOME` | **MatsyaAI Hero Home** | Animated Arabian Sea wave splash matching `HomePage.tsx`, live `GPS / MAG / SD` status pills, instant chart launch |
| `1` | `MSCR_OVERVIEW` | **Coast & Safety Overview** | Independent SafetyGate banner, `2×2` summary KPIs, and 5 Maharashtra coastal district wave hazard bars |
| `2` | `MSCR_MARINE_CHART` | **Maharashtra Marine Chart** | 51-vertex coastline, 6 islands, Sahyadri ridge, shaded `10/20/50/100m` depth bands, dotted graticule, 97 see-through hatched Phase 4 cells, INCOIS PFZ, 9 harbours, Malvan MPA, breadcrumb track, 3 zoom levels, pan mode, boat chevron & dashed bearing vector |
| `3` | `MSCR_HOTSPOTS` | **AI Fishing Zones (97 Cells)** | Ranked cells with live GPS distance/bearing, habitat %, historical consistency (`0..5 yrs`), 7 filters (`ALL`, `HIGH`, `<5km`, `<10km`, `<25km`, `HABITAT`, `NEAREST`) & Fishing Decision Assistant |
| `4` | `MSCR_COMPASS_NAV` | **Compass & Steering HUD** | Large declination-corrected True Heading (`-0.5°` default, configurable), rotating compass rose, target bug, `TURN L/R` cue, drift vector, SOG, COG fallback, distance & ETA |
| `5` | `MSCR_SEA_CONDITIONS` | **Sea & Weather Conditions** | Marine verdict summary + 6 telemetry cards: SST (`°C` + thermal front), Ocean Current, Wave Height/Period, Wind Speed/Dir, Tide State, and Fishing Window with provenance/age badges |
| `6` | `MSCR_HARBOUR_SYNC` | **Harbour Wi-Fi Bundle Sync** | Connects on-demand to `/api/v1/marine_bundle`, validates schema/bounds, writes atomically (`/marine_data.tmp` → `/marine_data.json`), falls back to embedded 97-cell dataset offline |
| `7` | `MSCR_COMPASS_CAL` | **Figure-8 Calibration** | Interactive 10-second `MLX90393` hard-iron offset & soft-iron scale calibration persisted to NVS |
| `8` | `MSCR_DISPLAY_SYS` | **Layers, Settings & QA** | 20-item menu: 8 map layer toggles, theme, `km/nm` & `kts/km/h` units, wave/wind safety thresholds, magnetic declination, auto-sync, non-destructive QA fault preview, tool launchers |

**5 Modal Overlays:**
1. **`MOVL_SAFETY`** — Priority SafetyGate alert popup & 16-entry chronological warning history with acknowledgment workflow.
2. **`MOVL_MOB` (Man Overboard)** — Triggered from any screen via **`PREV + NEXT` (`1.5s` hold)**; saves MOB coordinates to NVS across reboots and displays continuous emergency return bearing & distance.
3. **`MOVL_ANCHOR`** — Arms/disarms Anchor Drift Watch with configurable radius (`20m–250m`) + live GPS HDOP uncertainty margin.
4. **`MOVL_MARINE_TOOLS`** — 3-tab mariner hub: **16-Slot Waypoint Manager**, **Trip Computer & 256-pt CSV Track Recorder (`/tracks/trip_latest.csv`)**, and **Nearest Safe Harbour Assistant** (9 Maharashtra harbours).
5. **`MOVL_DIAGNOSTICS`** — 2-page hardware telemetry (`1/2 SYS`: Heap, Flash, Uptime, NMEA chars, Sync counters; `2/2 EXT`: honest `NOT CONNECTED` status for future NMEA0183 / AIS / Depth / Buzzer interfaces).

### Physical 4-Button Control Matrix

| Button | GPIO | Short Press | Long Press | Combination / Multi-Tap |
|--------|-----:|-------------|------------|-------------------------|
| **`PREV` (`◀`)** | `32` | Previous cell / row / menu item | `0.9s`: Center map on boat / Previous zone filter | **`PREV + NEXT` (`1.5s`):** Trigger **Emergency MOB** |
| **`NEXT` (`▶`)** | `33` | Next cell / row / menu item | `0.9s`: Toggle map pan mode / Next zone filter | *(Shared MOB chord above)* |
| **`LOCK` (`●`)** | `25` | Lock/unlock target · Toggle setting · Acknowledge alert | `2.5s`: Launch `MLX90393` Figure-8 Compass Calibration | Confirms waypoint / anchor actions |
| **`PAGE` (`☰`)** | `26` | Cycle primary screen / Exit overlay | `3.0s`: Trigger immediate Harbour Wi-Fi Sync | **Double-Tap (`2×`):** Cycle `DARK → DAY → RED` theme |

---

## 8. REST API & `/api/v1/marine_bundle` Hardware Contract

Both the **FastAPI Backend** (`backend/app/main.py`) and the **Zero-DB Local Node Dev Server** (`scripts/dev-server/local_api_server.js`) expose the unified `/api/v1` contract:

| Endpoint Group | Key Routes | Description |
|----------------|------------|-------------|
| **Health & Sources** | `GET /api/v1/health`, `GET /api/v1/sources/freshness` | System health, PostGIS connectivity, and per-source ingestion timestamps |
| **Map & Predictions** | `GET /api/v1/predictions`, `GET /api/v1/map/layers`, `GET /api/v1/pfz` | Calibrated 97-cell Phase 4 predictions, provenance metadata, INCOIS PFZ & ocean GeoJSON layers |
| **Hardware Sync** | `GET /api/v1/marine_bundle` | Compact schema `v2.0` JSON payload engineered for ESP32 streaming validation |
| **Offline Expedition** | `POST /api/v1/expedition/packages`, `POST /api/v1/expedition/sync` | Pre-departure 72h route/forecast/advisory packaging and idempotent offline catch/track sync |
| **Community Network** | `GET /api/v1/community/species`, `GET /api/v1/community/map/aggregated`, `POST /api/v1/community/trips`, `/auth/*` | `k`-anonymous coastal observations, RBAC verified trip submissions, and private media |

### `/api/v1/marine_bundle` Schema `v2.0` Structure

```json
{
  "schema_version": "2.0",
  "generated_at": "2026-12-19T09:30:00Z",
  "valid_until": "2026-12-19T21:30:00Z",
  "region": "Maharashtra Coast",
  "provenance": {
    "model_version": "Phase4_SpatioOcean_v1",
    "prediction_mode": "seasonal_climatology",
    "pfz_status": "LIVE",
    "forecast_status": "LIVE"
  },
  "conditions": {
    "has_live_wave": true,
    "has_live_wind": true,
    "has_live_sst": true,
    "has_live_current": true,
    "is_stale": false,
    "wave_height_m": 1.1,
    "wave_period_s": 7.2,
    "wind_knots": 12.4,
    "wind_dir_cardinal": "NW",
    "sst_c": 28.2,
    "thermal_front": true,
    "current_knots": 0.45,
    "current_dir_cardinal": "SSW",
    "safety_status": "SAFE",
    "districts": [
      { "name": "Palghar", "wave_m": 1.3, "status": "SAFE" },
      { "name": "Mumbai", "wave_m": 1.2, "status": "SAFE" },
      { "name": "Raigad", "wave_m": 1.1, "status": "SAFE" },
      { "name": "Ratnagiri", "wave_m": 1.1, "status": "SAFE" },
      { "name": "Sindhudurg", "wave_m": 0.9, "status": "SAFE" }
    ]
  },
  "cells": [
    {
      "lat": 16.875,
      "lon": 73.125,
      "prob_tenths": 282,
      "hab_pct": 64,
      "tier": 3,
      "dist_km_x10": 84,
      "consistency_years": 4
    }
  ],
  "pfz": [{ "name": "Ratnagiri NW", "lat": 17.02, "lon": 73.08 }],
  "spots": [{ "id": "P4-01", "name": "Ratnagiri Shelf", "lat": 16.875, "lon": 73.125, "confidence_pct": 28, "depth_m": 34 }]
}
```

---

## 9. Complete Repository Structure

```text
Matsya_AI/
│
├── frontend/                         # React 19 + TypeScript + Vite + Leaflet PWA
│   ├── src/
│   │   ├── components/               # Reusable marine cards, KPI badges, charts & layout chrome
│   │   ├── pages/                    # HomePage, Overview, MarineMap, Safety, Weather, Districts, Community
│   │   ├── website/                  # Landing page hero & UnderwaterFishCanvas animation
│   │   ├── expedition/               # Offline Expedition subsystem
│   │   │   ├── components/           # Plan, Download, At-Sea HUD, CompassRose, Catch Log, Sync UI
│   │   │   ├── engine/               # Geodesy, offline SafetyGate, XTE navigator, voyage recorder
│   │   │   ├── services/             # IndexedDB store, offline GeoJSON layers, sync client
│   │   │   └── __tests__/            # Expedition unit & integration tests
│   │   ├── community/                # Fisherman Community Network UI & trip submission forms
│   │   ├── map/                      # Multi-layer Leaflet chart (Phase 4 grid, PFZ, GEBCO, SST, Chl-a, MPA)
│   │   ├── i18n/                     # Bilingual dictionaries (English + Marathi)
│   │   └── services/ & types/        # Typed REST clients & API contracts
│   └── package.json
│
├── backend/                          # Python FastAPI + SQLAlchemy/GeoAlchemy2 + PostGIS API
│   ├── app/
│   │   ├── api/v1/                   # health, map, pfz, predictions, marine (bundle), expedition, community
│   │   ├── core/                     # Settings, PostGIS session, PBKDF2/HMAC security, 9 landing centres
│   │   ├── ml/                       # Phase4_SpatioOcean_v1 inference, Platt calibrators & SafetyGate
│   │   ├── models/ & schemas/        # PostGIS ORM entities & Pydantic v2 validation schemas
│   │   └── services/                 # Ingestion workers, freshness tracker, community verification
│   ├── alembic/                      # Database schema & PostGIS migrations
│   ├── static/offline/               # Prebuilt GEBCO contours, MUR SST, VIIRS Chl-a, currents & Malvan MPA
│   ├── scripts/                      # CLI utilities for grid seeding, bathymetry & batch inference
│   ├── tests/                        # Pytest verification suite (34 passing integration/audit tests)
│   └── requirements.txt
│
├── firmware/                         # ESP32 PlatformIO C++ Marine Chartplotter Firmware
│   ├── src/
│   │   ├── main.cpp                  # Non-blocking sensor/UI executive & 4-button gesture state machine
│   │   ├── config.h                  # Verified DOIT ESP32 DEVKIT V1 GPIO pinout & operational constants
│   │   ├── ui_chartplotter_v2.h/.cpp # 240×320 ST7789 2-strip sprite UI (9 screens, 5 overlays, 3 themes)
│   │   ├── ui_garmin.*               # Optional 320×240 classic landscape HUD target
│   │   ├── nav_engine.h/.cpp         # NEO-6M UART2 parser, MLX90393 hard/soft-iron compass & geodesy
│   │   ├── safety_gate.h/.cpp        # 16-rule embedded SafetyGate, coast distance & MPA polygon checks
│   │   ├── marine_features.h/.cpp    # NVS MOB, HDOP Anchor Watch, 16 Waypoints, CSV Track, Trip, 9 Harbours
│   │   ├── data_sync.h/.cpp          # Core-0 TLS /api/v1/marine_bundle sync, atomic SD write & 97-cell fallback
│   │   ├── settings_store.h/.cpp     # NVS persistent configuration (schema v2)
│   │   ├── spi_bus.h                 # Recursive mutex SpiBusGuard for shared TFT + SD VSPI bus
│   │   └── ext_interfaces.h          # Future NMEA0183 / AIS / Depth / Buzzer interfaces (honest NOT CONNECTED)
│   └── platformio.ini                # esp32_chartplotter_v2 & esp32_garmin_classic build environments
│
├── ml/                               # Machine Learning Research, Training & Scientific Audits
│   ├── models/                       # Phase 4 two-stage SpatioOcean training pipeline
│   ├── features/                     # Causal temporal lags, 1/2-ring spatial neighbors & ocean features
│   ├── evaluation/                   # leakage_validator.py & phase4_probability_audit.py
│   └── community/                    # Isolated experimental community dataset trainer
│
├── data_pipeline/                    # Automated Oceanography & Official Advisory Collectors
│   ├── oceanography/                 # acquire_maharashtra_ocean_data.mjs (GEBCO, MUR SST, VIIRS, CMEMS, MPA)
│   └── incois/ · imd/ · fisheries/   # Official source adapters & schema documentation
│
├── data/snapshots/                   # Verified baseline JSON snapshots for zero-DB local execution
├── scripts/
│   ├── dev-server/                   # Zero-Postgres local Node API server (local_api_server.js)
│   └── dev-https/                    # Local CA & HTTPS certificate generator for phone PWA testing
├── tools/
│   ├── diagnostics/                  # Live data source probes & verification scripts
│   └── docs-builder/                 # Automated technical monograph PDF builder
├── docs/                             # Comprehensive architecture, science, hardware & report documentation
├── docker/                           # Development & hardened production Nginx/FastAPI Dockerfiles
├── docker-compose.yml                # 4-service development stack (frontend, backend, PostGIS, ingestion)
├── docker-compose.prod.yml           # Hardened production stack (PostGIS, 4-worker Uvicorn, TLS Nginx)
└── .env.example
```

---

## 10. Installation, Local Development & Production Deployment

### A. Quick Start Without Docker (Fastest Local Setup)

You can run the entire Web Platform, Offline Expedition PWA, Community Network, and `/api/v1/marine_bundle` hardware sync endpoint locally in two terminals:

**Terminal 1 — Backend API (choose FastAPI or Zero-DB Node Dev Server):**
```bash
# Option 1: Lightweight Local Node API Server (no PostgreSQL setup required; fetches live Open-Meteo & INCOIS + Phase 4 snapshots)
node scripts/dev-server/local_api_server.js

# Option 2: Full Python FastAPI Server (with PostgreSQL 16 + PostGIS 3.4)
pip install -r backend/requirements.txt
uvicorn backend.app.main:app --reload --host 0.0.0.0 --port 8000
```

**Terminal 2 — React + Vite Frontend:**
```bash
cd frontend
npm install
npm run dev
```
- Open **`http://localhost:5173`** (or **`https://localhost:5173`** when `frontend/certs/` exists).
- Verify backend health at **`http://localhost:8000/api/v1/health`** and hardware bundle output at **`http://localhost:8000/api/v1/marine_bundle`**.

---

### B. Full Docker Compose Stack (PostgreSQL 16 + PostGIS 3.4 + FastAPI + Ingestion + Frontend)

```bash
git clone https://github.com/Abhishelar1928/Matsya_AI.git
cd Matsya_AI
cp .env.example .env

docker compose up --build -d

# Apply Alembic PostGIS migrations on initial database creation
docker compose exec backend sh -c "cd /app/backend && PYTHONPATH=/app alembic upgrade head"
docker compose restart ingestion
```

---

### C. Flashing & Testing the ESP32 Hardware Chartplotter (`firmware/`)

1. Install [PlatformIO Core CLI](https://docs.platformio.org/en/latest/core/installation/index.html) or the **PlatformIO IDE** extension in VS Code.
2. *(Optional)* Configure your phone hotspot or harbour Wi-Fi credentials in `firmware/src/secrets.h` (git-ignored) so Core-0 Harbour Sync can pull live `/api/v1/marine_bundle` updates:
   ```cpp
   #pragma once
   #define MATSYA_WIFI_SSID      "Your_Hotspot_SSID"
   #define MATSYA_WIFI_PASS      "Your_Hotspot_Password"
   #define MATSYA_SYNC_URL       "http://<YOUR-LAPTOP-LAN-IP>:8000/api/v1/marine_bundle"
   ```
3. Build and upload to your **DOIT ESP32 DEVKIT V1**:
   ```bash
   cd firmware

   # Current firmware: the Matsya plotter (try it first in a browser: firmware/sim/index.html)
   pio run -e esp32_matsya

   # Upload it over USB (replace COM3 with your serial port)
   pio run -e esp32_matsya -t upload --upload-port COM3

   # The two earlier screens still build
   pio run -e esp32_chartplotter_v2 -e esp32_garmin_classic

   # Open 115200-baud serial telemetry monitor
   pio device monitor -b 115200
   ```
   *(If Windows does not show a `COM` port when plugging in the ESP32, use a data-capable USB cable and install the Silicon Labs **CP210x** or **CH340** USB-to-UART driver.)*

---

### D. Testing Offline Expedition PWA on a Real Smartphone (Trusted Local HTTPS)

Mobile browsers require **HTTPS** for live `navigator.geolocation` GPS and Service Worker offline caching:

```bash
bash scripts/dev-https/generate-dev-certs.sh
```
1. Connect your phone and computer to the same Wi-Fi network.
2. Visit `https://<YOUR-PC-IP>:5173/dev-ca.crt` on the phone to install the local development CA certificate (`Settings → Security → Install CA Certificate` on Android; `Profile Install + Certificate Trust Settings` on iOS).
3. Open `https://<YOUR-PC-IP>:5173/#expedition` and tap **Add to Home Screen** to install the offline marine PWA.

---

### E. Hardened Production Deployment (`docker-compose.prod.yml`)

Deploys `postgis/postgis:16-3.4`, a 4-worker `uvicorn` FastAPI container (`ENVIRONMENT=production`), and `nginx:1.27-alpine` enforcing TLS 1.2/1.3, HSTS, `6 MB` upload caps, isolated private media (`location /var/matsya/ { return 404; }`), and proxy-aware auth rate limiting (`10 req/min` on auth, `60 req/min` on `/api/`):

```bash
docker compose -f docker-compose.prod.yml up --build -d
```

---

## 11. End-to-End Verification Matrix

| Subsystem | Verification Command | Verified Result |
|-----------|----------------------|-----------------|
| **Backend API, Bundle & Provenance** | `pytest backend/tests/test_marine_bundle_api.py backend/tests/test_phase4_integration.py backend/tests/test_prediction_provenance.py -v` | **`34 passed`** |
| **Phase 4 Leakage & Calibration Audit** | `python ml/evaluation/phase4_probability_audit.py` | **Leakage `PASS`** · Single-pass diff `0.0` · 2024 ROC-AUC `0.9254` · ECE `0.006678` |
| **ESP32 Chartplotter v2 (`240×320`)** | `pio run -e esp32_chartplotter_v2` | **`SUCCESS`** — RAM `20.7%` (`67,992 B`) · Flash `40.1%` (`1,262,905 B`) |
| **ESP32 Classic HUD (`320×240`)** | `pio run -e esp32_garmin_classic` | **`SUCCESS`** — RAM `20.8%` (`68,128 B`) · Flash `38.7%` (`1,216,225 B`) |
| **Physical Hardware Upload (`COM3`)** | `pio run -e esp32_chartplotter_v2 -t upload --upload-port COM3` | **`SUCCESS`** — `ESP32-D0WD-V3`, SHA-256 verified, RTS reset |

---

## 12. Geographic Scope & Canonical Landing Centres

MatsyaAI covers the six coastal districts of **Maharashtra** (`15.3° N – 20.3° N`) and includes **9 canonical landing centres / safe return harbours** preloaded across the backend, web map, Expedition router, and ESP32 firmware:

- **Palghar & Thane:** Dahanu, Satpati, Arnala
- **Mumbai:** Sassoon Dock, Versova
- **Raigad:** Alibaug / Mandwa, Harnai / Murud
- **Ratnagiri:** Jaigad, Mirkarwada (Ratnagiri Harbour)
- **Sindhudurg:** Devgad, Malvan *(adjacent to Malvan Marine Sanctuary MPA boundary)*

---

## 13. Environment Variables & Security Controls

Copy `.env.example` to `.env` (never commit `.env` or `firmware/src/secrets.h`):

| Variable | Description | Default / Example |
|----------|-------------|-------------------|
| `DATABASE_URL` | Async SQLAlchemy PostGIS connection URL | `postgresql+asyncpg://matsya:matsya_dev@db:5432/matsya_ai` |
| `ENVIRONMENT` | Runtime profile (`development` or `production`) | `development` |
| `CORS_ORIGINS` | Allowed frontend origins (JSON list) | `["http://localhost:5173","https://localhost:5173"]` |
| `COMMUNITY_AUTH_SECRET` | `>= 32`-byte secret signing HMAC-SHA256 tokens | *(Required in production)* |
| `COMMUNITY_ALLOW_ADMIN_BOOTSTRAP` | Disables open admin creation in production | `false` |
| `COMMUNITY_MEDIA_DIR` | Private directory outside static web root for trip photos | `/var/matsya/community_media` |
| `LOG_LEVEL` | Structured application log verbosity | `INFO` |

---

## 14. Documentation Index

Detailed engineering, scientific, and hardware documents live under `docs/`:

- **System & Database Architecture:** `docs/architecture/` (`COMMUNITY_NETWORK_DEEP_DIVE.md`, `OFFLINE_EXPEDITION_AND_LAYERS.md`)
- **Phase 4 SpatioOcean ML Specification & Audit:** `docs/science/PHASE4_SPATIOOCEAN_SPECIFICATION.md`
- **Frontend & Bilingual PWA Guide:** `docs/guides/FRONTEND_AND_WEBSITE_ARCHITECTURE.md`
- **ESP32 Hardware Wiring, Pinout & Firmware Architecture:** `docs/hardware/`
- **Production Hardening & Verification Spec:** `docs/reports/PRODUCTION_AND_VERIFICATION_SPEC.md`
- **REST API Reference:** `docs/api/`

---

## 15. Data Integrity Policy & Maritime Disclaimer

1. **Zero Fabricated Measurements:** MatsyaAI never invents missing sensor, weather, or oceanographic numbers. Unavailable fields return explicit flags (`false` / `"UNAVAILABLE"`), offline datasets display provenance and age badges (`CACHED` / `STALE`), and unattached hardware expansion buses (`AIS`, `NMEA0183 Depth`, `Barometer`, `Buzzer`) report `NOT CONNECTED`.
2. **Activity Probability ≠ Guaranteed Catch:** `Phase4_SpatioOcean_v1` estimates the calibrated probability of apparent fishing vessel effort (`> 1.0 h`) based on ocean habitat and historical fleet dynamics—it does not guarantee fish biomass or catch.
3. **Decision-Support Aid Only:** Simplified coastal vector polygons, great-circle bearings, and GEBCO bathymetric contours are **not** certified hydrographic navigational charts (NHO/ENC). Skippers remain solely responsible for vessel safety and must obey official **IMD**, **INCOIS**, **Fisheries Department**, and **Indian Coast Guard** directives at all times.
