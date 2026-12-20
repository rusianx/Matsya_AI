# Hosting the website and the device data

This guide puts the MatsyaAI website and the data the ESP32 chartplotter downloads on one public
address. After that the device can sync from any 2.4 GHz Wi-Fi network with internet access, not
only from the laptop on the same network.

The hosted service is a **demonstration**. It runs `scripts/dev-server/local_api_server.js` with
`MATSYA_HOSTED=1`, serving the prediction snapshot that is committed in `data/snapshots/`. It does
not run the FastAPI backend, the database or the model.

## What the hosted service does

| Address | What it serves |
|---|---|
| `/` and every page of the site | The built website (`frontend/dist`) |
| `/api/v1/health` | Status; reports `environment: hosted demonstration`, `database: none` |
| `/api/v1/marine_bundle` | The bundle the ESP32 downloads (cells, INCOIS zones, spots) |
| `/api/v1/marine_weather.bin`, `/api/v1/maritime-limits.bin` | Weather pack and boundaries for the device |
| `/api/v1/community/...` | **Closed** (answers 503), except the species list and the aggregated map. Accounts would be lost at every restart, and the development admin password is in the source code. |

Other rules in hosted mode:

- Request bodies are limited to 2 MB. Bad JSON gets a 400 answer.
- Marine warnings are returned as `UNAVAILABLE`, with no issue time and no validity time. The
  server has no live bulletin feed, so it does not make one up.
- The predictions are as old as the committed snapshot. The device shows its validity time and marks
  it STALE when it expires. To serve newer predictions, refresh the snapshot and redeploy.

## Deploying on Render (free plan)

The repository has a blueprint, `render.yaml`, at its root. It describes:

- one free Node 22 web service, `matsya-ai`, in Singapore;
- the build command: `cd frontend && npm ci --include=dev && npm run build`;
- the start command: `node scripts/dev-server/local_api_server.js`;
- the health check at `/api/v1/health`.

Steps (a team member with access to the GitHub repository does these):

1. Make sure these files are committed and pushed to the branch you will deploy:
   - `render.yaml` and `scripts/dev-server/hosting.js`
   - `scripts/dev-server/local_api_server.js`
   - `firmware/sim/mwx4.js` (the server uses it to build the weather pack)
   - `backend/static/offline/chlorophyll-points.json` and `backend/static/offline/maritime-limits.bin`
2. Sign in at render.com with GitHub. Choose **New > Blueprint** and pick the repository and branch.
3. Accept the service Render reads from `render.yaml`. The first build takes a few minutes.
4. Open `https://<service-name>.onrender.com/api/v1/health`. It should answer `"status": "ok"`.
   If the name `matsya-ai` is taken, Render picks another one; use the address it shows.

Free-plan behaviour to expect:

- The service sleeps after about 15 minutes without requests. The first request after that takes
  about a minute. The device shows **WAKING SERVER** and retries up to 4 times, waiting up to
  60 s each time. The website's first load is slow in the same way.
- Render always uses https. The device checks the certificate. `firmware/src/root_ca.h` holds the
  GlobalSign Root CA that Render's certificates chain to (valid until 28 January 2028).

## Pointing the device at the hosted address

The device keeps up to 5 Wi-Fi networks and the server address in its settings (NVS). Changing them
does not need a new firmware build.

1. On the device, open the **Sync** page and press **Up** (labelled **Wi-Fi**).
2. The screen shows a network name like `Matsya-D8A1` and an 8-digit password. Join it from a phone.
   The phone usually opens the page by itself; otherwise go to `http://192.168.4.1`.
3. Under **Add a network**, choose or type the Wi-Fi name and its password. Add the networks you
   will use, for example the harbour Wi-Fi and a phone hotspot.
4. Under **Server**, type the hosted address, for example `matsya-ai.onrender.com`. The device turns
   it into `https://matsya-ai.onrender.com/api/v1/marine_bundle`. Type `http://` only for a server
   on the local network.
5. Press **Back** on the device. The setup network closes and the radio turns off. It also closes by
   itself after 10 minutes without use.

At the next sync, the device scans for networks and tries the saved networks it can hear, strongest
first.

Limits:

- 2.4 GHz networks only. The ESP32 has no 5 GHz radio.
- Networks that open a login page in the browser (hotel, airport, some office Wi-Fi) do not work. Use a
  phone hotspot there.
- The network compiled into `firmware/src/secrets.h` is added to the list once, the first time the
  new firmware starts.

## Checking it

- From a computer: `curl -s https://<address>/api/v1/health` and
  `curl -s -o bundle.json -w "%{http_code} %{size_download}\n" https://<address>/api/v1/marine_bundle`.
- On the device: run a sync from the Sync page. **NOT MATSYA DATA** means the address answered but is
  not this service (a wrong address, or a Wi-Fi login page). **NO ANSWER FROM SERVER** means it could
  not be reached even after the retries.

## Running hosted mode locally

```bash
cd frontend && npm ci && npm run build && cd ..
MATSYA_HOSTED=1 PORT=8099 node scripts/dev-server/local_api_server.js
```

Then open `http://localhost:8099/`.
