"""RoomSense: receive Arduino readings, save to SQLite and serve a dashboard."""
import csv
import io
import json
import os
import random
import sqlite3
import threading
import time
from contextlib import contextmanager
from datetime import datetime, timezone
from pathlib import Path
from flask import Flask, Response, jsonify, render_template, request

BASE = Path(__file__).resolve().parent
DB = BASE / 'readings.db'
app = Flask(__name__)

# Local configuration. Environment variables override settings.json.
settings_file = BASE / 'settings.json'
settings = json.loads(settings_file.read_text()) if settings_file.exists() else {}
API_KEY = os.environ.get('ROOMSENSE_API_KEY', settings.get('api_key_444', ''))
SIMULATE = os.environ.get('ROOMSENSE_SIMULATE', '1' if settings.get('simulate') else '0') == '1'
MAX_OCCUPANCY = 10

@contextmanager
def connect():
    db = sqlite3.connect(DB, timeout=10)
    db.row_factory = sqlite3.Row
    try:
        with db:
            yield db
    finally:
        db.close()


def initialize():
    """Create the database or upgrade the old RoomSense schema."""
    with connect() as db:
        db.execute('BEGIN IMMEDIATE')
        db.execute('''CREATE TABLE IF NOT EXISTS readings (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            timestamp TEXT NOT NULL,
            temperature REAL,
            humidity REAL,
            occupancy INTEGER NOT NULL,
            lights INTEGER,
            source TEXT NOT NULL,
            event TEXT
        )''')
        columns = {row['name']: row for row in db.execute('PRAGMA table_info(readings)')}
        if 'event' not in columns:
            db.execute('ALTER TABLE readings ADD COLUMN event TEXT')
        # Older versions required all sensors, even when not connected.
        if any(columns[name]['notnull'] for name in ('temperature', 'humidity', 'lights')):
            db.execute('''CREATE TABLE readings_migrated (
                id INTEGER PRIMARY KEY AUTOINCREMENT, timestamp TEXT NOT NULL,
                temperature REAL, humidity REAL, occupancy INTEGER NOT NULL,
                lights INTEGER, source TEXT NOT NULL, event TEXT
            )''')
            db.execute('''INSERT INTO readings_migrated
                (id, timestamp, temperature, humidity, occupancy, lights, source, event)
                SELECT id, timestamp, temperature, humidity, occupancy, lights, source, event
                FROM readings''')
            db.execute('DROP TABLE readings')
            db.execute('ALTER TABLE readings_migrated RENAME TO readings')
        db.execute('CREATE INDEX IF NOT EXISTS readings_source_id ON readings(source, id)')


def sensor_value(value, name, minimum, maximum):
    if value is None:
        return None
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f'{name} must be a number or null')
    if not minimum <= value <= maximum:
        raise ValueError(f'{name} outside permitted range')
    return float(value)


def save_reading(payload, source):
    if not isinstance(payload, dict):
        raise ValueError('Expected JSON object')
    if not all(name in payload for name in ('temperature', 'humidity', 'occupancy', 'lights')):
        raise ValueError('Required fields: temperature, humidity, occupancy, lights')
    temperature = sensor_value(payload['temperature'], 'Temperature', -40, 85)
    humidity = sensor_value(payload['humidity'], 'Humidity', 0, 100)
    occupancy = payload['occupancy']
    lights = payload['lights']
    event = payload.get('event')
    if type(occupancy) is not int or not 0 <= occupancy <= 2147483647:
        raise ValueError('Occupancy must be a non-negative integer within range')
    if lights is not None and type(lights) is not bool:
        raise ValueError('lights must be true, false or null')
    if event is not None and event not in ('startup', 'entry', 'exit', 'update', 'simulation'):
        raise ValueError('Invalid event')
    timestamp = datetime.now(timezone.utc).isoformat(timespec='seconds')
    with connect() as db:
        cursor = db.execute('''INSERT INTO readings
            (timestamp, temperature, humidity, occupancy, lights, source, event)
            VALUES (?, ?, ?, ?, ?, ?, ?)''',
            (timestamp, temperature, humidity, occupancy, lights, source, event))
        row_id = cursor.lastrowid
    return dict(id=row_id, timestamp=timestamp, temperature=temperature,
                humidity=humidity, occupancy=occupancy, lights=lights, source=source, event=event)


def row_to_dict(row):
    result = dict(row)
    if result['lights'] is not None:
        result['lights'] = bool(result['lights'])
    return result


def source_filter():
    """Optional filter, so older API callers can still request all readings."""
    source = request.args.get('source', 'all')
    if source == 'all':
        return '', ()
    if source in ('device', 'simulation'):
        return ' WHERE source = ?', (source,)
    raise ValueError('source must be all, device or simulation')


@app.get('/')
def home():
    return render_template('index.html', capacity=MAX_OCCUPANCY, simulate=SIMULATE)


@app.get('/api/sensors/latest')
def latest():
    try:
        where, params = source_filter()
    except ValueError as exc:
        return jsonify(error=str(exc)), 400
    with connect() as db:
        row = db.execute('SELECT * FROM readings' + where + ' ORDER BY id DESC LIMIT 1', params).fetchone()
    if row is None:
        return jsonify(error='No readings yet'), 404
    return jsonify(row_to_dict(row))


@app.get('/api/sensors/history')
def history():
    try:
        limit = min(max(int(request.args.get('limit', 60)), 1), 500)
        where, params = source_filter()
    except ValueError as exc:
        return jsonify(error=str(exc)), 400
    with connect() as db:
        rows = db.execute('SELECT * FROM readings' + where + ' ORDER BY id DESC LIMIT ?', (*params, limit)).fetchall()
    return jsonify([row_to_dict(row) for row in reversed(rows)])


@app.get('/api/sensors/export.csv')
def export_csv():
    try:
        where, params = source_filter()
    except ValueError as exc:
        return jsonify(error=str(exc)), 400
    with connect() as db:
        rows = db.execute('SELECT * FROM readings' + where + ' ORDER BY id', params).fetchall()
    out = io.StringIO()
    writer = csv.writer(out)
    writer.writerow(['id', 'timestamp_utc', 'temperature', 'humidity', 'occupancy', 'lights', 'source', 'event'])
    for r in rows:
        dt = datetime.fromisoformat(r['timestamp'].replace('Z', '+00:00'))
        if dt.tzinfo is None:
            dt = dt.replace(tzinfo=timezone.utc)
        writer.writerow([r['id'], dt.astimezone(timezone.utc).strftime('%Y-%m-%d %H:%M:%S'),
                         r['temperature'], r['humidity'], r['occupancy'], r['lights'], r['source'], r['event']])
    return Response(out.getvalue(), mimetype='text/csv', headers={
        'Cache-Control': 'no-store', 'Content-Disposition': 'attachment; filename=powerbi_data.csv'})


@app.post('/api/sensors')
def ingest():
    if not API_KEY:
        return jsonify(error='Server API key not configured'), 503
    if request.headers.get('X-API-Key') != API_KEY:
        return jsonify(error='Invalid API key'), 401
    try:
        reading = save_reading(request.get_json(silent=True), 'device')
    except ValueError as exc:
        return jsonify(error=str(exc)), 400
    return jsonify(reading), 201


def simulator():
    """Optional test data. Never enabled by default."""
    while True:
        save_reading({'temperature': round(random.uniform(20, 25), 1),
                      'humidity': round(random.uniform(40, 60), 1),
                      'occupancy': random.randint(0, 12), 'lights': None,
                      'event': 'simulation'}, 'simulation')
        time.sleep(3)


initialize()

if __name__ == '__main__':
    if SIMULATE:
        threading.Thread(target=simulator, daemon=True).start()
    print('RoomSense running on port 5000. Simulation:', SIMULATE)
    app.run(
    host='0.0.0.0',
    port=int(os.environ.get('PORT', 5000)),
    debug=False
    )