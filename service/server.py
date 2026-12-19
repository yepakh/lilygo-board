"""Local firmware library and deployment service. Run only on a trusted LAN."""
import argparse
import base64
import binascii
from contextlib import contextmanager, closing
import json
import mimetypes
import re
import sqlite3
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

MAX_IMAGE = 3 * 1024 * 1024
MAX_CONFIG = 2048
MAX_PREVIEW = 1024 * 1024
MAX_REQUEST = 6 * 1024 * 1024
VARIABLE = re.compile(r'\{\{\s*([A-Za-z_][A-Za-z0-9_]*)\s*\}\}')


def init_db(path):
    with closing(sqlite3.connect(path)) as db:
        db.executescript('''
            CREATE TABLE IF NOT EXISTS firmware (
                id INTEGER PRIMARY KEY, name TEXT NOT NULL, image BLOB NOT NULL, template TEXT NOT NULL
            );
            CREATE TABLE IF NOT EXISTS deployments (
                id INTEGER PRIMARY KEY AUTOINCREMENT, image BLOB NOT NULL, config TEXT NOT NULL
            );
            CREATE TABLE IF NOT EXISTS active (id INTEGER NOT NULL);
        ''')
        columns = {row[1] for row in db.execute('PRAGMA table_info(firmware)')}
        if 'preview' not in columns:
            db.execute('ALTER TABLE firmware ADD COLUMN preview BLOB')
        for name, definition in [('description', "TEXT NOT NULL DEFAULT ''"), ('default_values', "TEXT NOT NULL DEFAULT '{}'"), ('last_values', 'TEXT')]:
            if name not in columns:
                db.execute('ALTER TABLE firmware ADD COLUMN ' + name + ' ' + definition)
        # Older databases allowed duplicate names. Keep the newest name and
        # rename older entries without changing their IDs or image contents.
        occupied = {row[0] for row in db.execute('SELECT name FROM firmware')}
        duplicates = db.execute('SELECT name FROM firmware GROUP BY name HAVING count(*) > 1').fetchall()
        for (name,) in duplicates:
            rows = db.execute('SELECT id FROM firmware WHERE name=? ORDER BY id DESC', (name,)).fetchall()
            for (firmware_id,) in rows[1:]:
                suffix = ' (legacy %d)' % firmware_id
                candidate = name[:120-len(suffix)] + suffix
                counter = 2
                while candidate in occupied:
                    suffix = ' (legacy %d-%d)' % (firmware_id, counter)
                    candidate = name[:120-len(suffix)] + suffix
                    counter += 1
                db.execute('UPDATE firmware SET name=? WHERE id=?', (candidate, firmware_id))
                occupied.add(candidate)
        db.execute('CREATE UNIQUE INDEX IF NOT EXISTS firmware_unique_name ON firmware(name)')
        db.commit()


class Handler(BaseHTTPRequestHandler):
    @contextmanager
    def db(self):
        with closing(sqlite3.connect(self.server.db_path, timeout=10)) as connection:
            connection.row_factory = sqlite3.Row
            with connection:
                yield connection

    def reply(self, status, data, content_type='application/json; charset=utf-8'):
        if isinstance(data, (dict, list)):
            data = json.dumps(data).encode('utf-8')
        elif isinstance(data, str):
            data = data.encode('utf-8')
        self.send_response(status)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path in ('/', '/manage') or re.fullmatch(r'/assets/[A-Za-z0-9._-]+', self.path):
            dist = Path(__file__).parent / 'frontend-dist'
            page = dist / ('index.html' if self.path in ('/', '/manage') else self.path.lstrip('/'))
            if not page.is_file():
                return self.reply(503, 'Frontend not built. Run npm install and npm run build in frontend.', 'text/plain; charset=utf-8')
            content_type = mimetypes.guess_type(page.name)[0] or 'application/octet-stream'
            return self.reply(200, page.read_bytes(), content_type)

        with self.db() as db:
            if self.path == '/api/firmware':
                rows = db.execute('SELECT id, name, template, description, default_values, last_values, (preview IS NOT NULL) AS has_preview FROM firmware ORDER BY id DESC').fetchall()
                result = []
                for row in rows:
                    item = dict(row)
                    item['default_values'] = json.loads(item['default_values'])
                    item['last_values'] = json.loads(item['last_values']) if item['last_values'] is not None else None
                    result.append(item)
                return self.reply(200, result)
            match = re.fullmatch(r'/api/firmware/([0-9]+)/preview.png', self.path)
            if match:
                row = db.execute('SELECT preview FROM firmware WHERE id=?', (int(match.group(1)),)).fetchone()
                if row and row['preview']:
                    return self.reply(200, row['preview'], 'image/png')
                return self.reply(404, {'error': 'Preview not available'})
            if self.path == '/api/deployment':
                row = db.execute('SELECT d.id, d.config FROM deployments d JOIN active a ON a.id=d.id').fetchone()
                if row:
                    return self.reply(200, dict(row))
                return self.reply(404, {'error': 'No firmware has been applied'})
            match = re.fullmatch(r'/api/deployments/([0-9]+)/firmware.bin', self.path)
            if match:
                row = db.execute('SELECT image FROM deployments WHERE id=?', (int(match.group(1)),)).fetchone()
                if row:
                    return self.reply(200, row['image'], 'application/octet-stream')
        self.reply(404, {'error': 'Not found'})

    def do_DELETE(self):
        match = re.fullmatch(r'/api/firmware/([0-9]+)', self.path)
        if not match:
            return self.reply(404, {'error': 'Not found'})
        with self.db() as db:
            cursor = db.execute('DELETE FROM firmware WHERE id=?', (int(match.group(1)),))
            db.commit()
            return self.reply(200 if cursor.rowcount else 404, {'deleted': bool(cursor.rowcount)})

    def do_POST(self):
        try:
            length = int(self.headers.get('Content-Length', '0'))
            if length <= 0 or length > MAX_REQUEST:
                return self.reply(413, {'error': 'Request too large or empty'})
            data = json.loads(self.rfile.read(length).decode('utf-8'))
            if not isinstance(data, dict):
                raise ValueError('Expected an object')
            with self.db() as db:
                if self.path == '/api/firmware':
                    name, template, image = data.get('name'), data.get('template'), data.get('image')
                    if not isinstance(name, str) or not name.strip() or len(name) > 120:
                        raise ValueError('Enter a name of up to 120 characters')
                    if not isinstance(template, str) or len(template.encode('utf-8')) > MAX_CONFIG:
                        raise ValueError('Template must be at most 2048 UTF-8 bytes')
                    if image is None:
                        existing = db.execute('SELECT image FROM firmware WHERE name=?', (name.strip(),)).fetchone()
                        if existing is None:
                            raise ValueError('A firmware image is required for a new name')
                        image = base64.b64encode(existing['image']).decode('ascii')
                    if not isinstance(image, str) or len(image) > ((MAX_IMAGE + 2) // 3) * 4:
                        raise ValueError('Firmware must be at most 3 MiB')
                    image = base64.b64decode(image, validate=True)
                    if not image or len(image) > MAX_IMAGE:
                        raise ValueError('Firmware must be between 1 byte and 3 MiB')
                    preview = data.get('preview')
                    if preview is not None:
                        if not isinstance(preview, str) or len(preview) > ((MAX_PREVIEW + 2) // 3) * 4:
                            raise ValueError('Preview must be at most 1 MiB')
                        preview = base64.b64decode(preview, validate=True)
                        if len(preview) > MAX_PREVIEW or not preview.startswith(b'\x89PNG\r\n\x1a\n'):
                            raise ValueError('Preview must be a PNG of at most 1 MiB')
                    existing = db.execute('SELECT description,default_values,last_values FROM firmware WHERE name=?', (name.strip(),)).fetchone()
                    description = data.get('description', existing['description'] if existing else '')
                    defaults = data.get('default_values', json.loads(existing['default_values']) if existing else {})
                    if not isinstance(description, str) or len(description) > 500:
                        raise ValueError('Description must be at most 500 characters')
                    names = set(VARIABLE.findall(template))
                    if not isinstance(defaults, dict) or not set(defaults).issubset(names) or any(not isinstance(value, str) for value in defaults.values()):
                        raise ValueError('Defaults must contain only template variables with string values')
                    if len(json.dumps(defaults, ensure_ascii=False).encode('utf-8')) > MAX_CONFIG:
                        raise ValueError('Default values are too large')
                    last = json.loads(existing['last_values']) if existing and existing['last_values'] else None
                    if last is not None:
                        last = {key: value for key, value in last.items() if key in names}
                    db.execute('INSERT INTO firmware (name,image,template,preview,description,default_values,last_values) VALUES (?,?,?,?,?,?,?) ON CONFLICT(name) DO UPDATE SET image=excluded.image, template=excluded.template, preview=COALESCE(excluded.preview, firmware.preview), description=excluded.description, default_values=excluded.default_values, last_values=excluded.last_values', (name.strip(), image, template, preview, description, json.dumps(defaults, ensure_ascii=False), json.dumps(last, ensure_ascii=False) if last is not None else None))
                    firmware_id = db.execute('SELECT id FROM firmware WHERE name=?', (name.strip(),)).fetchone()['id']
                    db.commit()
                    return self.reply(201, {'id': firmware_id})
                if self.path == '/api/deployment':
                    firmware_id, values = data.get('firmware_id'), data.get('values')
                    if type(firmware_id) is not int or not isinstance(values, dict):
                        raise ValueError('Select firmware and enter its variables')
                    row = db.execute('SELECT image, template FROM firmware WHERE id=?', (firmware_id,)).fetchone()
                    if row is None:
                        return self.reply(404, {'error': 'Firmware not found'})
                    names = set(VARIABLE.findall(row['template']))
                    if set(values) != names or any(not isinstance(value, str) for value in values.values()):
                        raise ValueError('Provide a value for every template variable')
                    config = VARIABLE.sub(lambda match: values[match.group(1)], row['template'])
                    if '\x00' in config:
                        raise ValueError('Configuration cannot contain NUL characters')
                    if len(config.encode('utf-8')) > MAX_CONFIG:
                        raise ValueError('Rendered configuration exceeds 2048 UTF-8 bytes')
                    cursor = db.execute('INSERT INTO deployments (image,config) VALUES (?,?)', (row['image'], config))
                    db.execute('UPDATE firmware SET last_values=? WHERE id=?', (json.dumps(values, ensure_ascii=False), firmware_id))
                    db.execute('DELETE FROM active')
                    db.execute('INSERT INTO active (id) VALUES (?)', (cursor.lastrowid,))
                    db.commit()
                    return self.reply(201, {'id': cursor.lastrowid})
            self.reply(404, {'error': 'Not found'})
        except (ValueError, UnicodeError, binascii.Error, json.JSONDecodeError) as error:
            self.reply(400, {'error': str(error)})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, default=Path('firmware-data.sqlite3'), help='SQLite data file')
    parser.add_argument('--host', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=8080)
    args = parser.parse_args()
    init_db(args.data)
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    server.db_path = args.data
    print(f'Serving firmware on {args.host}:{args.port}', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == '__main__':
    main()
