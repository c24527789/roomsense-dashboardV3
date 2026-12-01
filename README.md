# RoomSense

Smart room monitoring with an Arduino Nano ESP32, two PIR sensors, a DHT11, a Flask API, SQLite, a live dashboard and Power BI CSV exports.

## Start the project (Windows)

1. Extract the ZIP and open Command Prompt in the `RoomSense` folder.
2. Install dependencies: `py -m pip install -r requirements.txt`
3. Run the server: `py app.py` (keep this terminal open).
4. Open `http://127.0.0.1:5000` in your browser.
5. Connect the computer and Arduino to the same Wi-Fi network already configured in the sketch. Run `ipconfig` on the computer to confirm that its Wi-Fi IPv4 address is **172.20.10.5**. The unchanged Arduino is hardcoded to `http://172.20.10.5:5000/api/sensors`; it cannot send to a different address unless the network is configured accordingly. If the IP differs, configure the local network to give the computer that address (only if available on the correct subnet). Allow Python through Windows Firewall on the appropriate trusted network if needed. Do not expose port 5000 to the public internet.
6. Use the existing Arduino sketch without modifications. If uploading again, select Arduino Nano ESP32, use its existing pin numbering configuration and install the DHT sensor library and its dependencies. The sketch waits for the PIR sensors to warm up for 60 seconds after its Wi-Fi connection attempt.
7. In the Arduino Serial Monitor (115200 baud), a successful upload shows `Flask HTTP response: 201`. The dashboard refreshes every five seconds; the Arduino sends periodic readings every 30 seconds as well as startup, entry and exit readings.

If `py` is not available, use `python` instead. No sudo is necessary.

## Configuration

`settings.json` is supplied with the matching API key and simulation disabled. Keep it private. To test without hardware, set `simulate` to `true`, restart Flask, and select Simulation on the dashboard. Environment variables `ROOMSENSE_API_KEY` and `ROOMSENSE_SIMULATE` override these settings. Real and simulated readings are stored separately by source in the same database.

The included `.ino` is byte-for-byte identical to the supplied sketch. It contains Wi-Fi credentials and an API key: do not publish the ZIP, the sketch or `settings.json` publicly. `.gitignore` excludes these local secret-bearing files, but does not remove previously tracked secrets from Git history. Rotate exposed credentials if they were previously published (doing so would require updating the sketch).

The server creates `readings.db` automatically. If you have an older database, back it up and place it next to `app.py` before starting the server; supported older RoomSense schemas are upgraded to accept optional sensor readings and save the event field. Existing rows without an event show a dash.

The room capacity is 10, matching the Arduino. The LED indicates entry/exit activity, not whether room lights are on. The Arduino sends `lights: null`, so the dashboard displays Not monitored. Failed DHT11 readings remain blank rather than being replaced with invented data. The dashboard warns when readings are older than 75 seconds. Arduino occupancy resets on restart; PIR counting is not guaranteed accurate for simultaneous movement. The server stores counts over capacity and does not change the Arduino count.

## Power BI

Option A: With Flask running, use Get Data > Web in Power BI Desktop and enter `http://127.0.0.1:5000/api/sensors/export.csv?source=device`. Load the CSV, set timestamp_utc to Date/Time, temperature and humidity to Decimal Number, occupancy to Whole Number, and event/source to Text. Build line charts with timestamp on the X axis and the relevant reading on Y. Use Power BI's Refresh to retrieve new rows.

Option B: In a second terminal, run `py export_powerbi.py` once, or `py auto_export.py` to refresh `powerbi_data.csv` every 30 seconds. Use Get Data > Text/CSV in Power BI Desktop to load that file. Power BI still needs a refresh to update its visuals; the script updates the CSV only. To export simulation instead, supply `--url "http://127.0.0.1:5000/api/sensors/export.csv?source=simulation"`.

The dashboard includes its own live charts; a Power BI report (.pbix) is not included. No public Power BI embed or cloud deployment is configured. The existing Arduino targets a private local IP, so a cloud-hosted website would need a separate data forwarding solution to receive real readings without changing the sketch.

## API

- `POST /api/sensors`: Arduino sends JSON with `temperature`, `humidity`, `occupancy`, `lights`, `event` and the `X-API-Key` header. HTTP 201 means saved, 400 means invalid data, 401 means wrong key.
- `GET /api/sensors/latest`: most recent reading.
- `GET /api/sensors/history?limit=60`: recent readings, oldest first (maximum 500).
- `GET /api/sensors/export.csv`: CSV history.
- GET routes accept `source=device`, `source=simulation` or `source=all` (default).

This is a local classroom/demo application, not a production deployment. Read routes have no login; anyone who can reach the server can view readings.
