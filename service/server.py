"""Local firmware library and deployment service. Run only on a trusted LAN."""
import argparse
import binascii
from contextlib import contextmanager, closing
import json
import mimetypes
import re
import sqlite3
import time
import uuid
from urllib.parse import parse_qs, urlsplit

import diagnostics

from repository import StaleFirmwareError, create_deployment, save_firmware
from base_firmware import (ReleaseConflict, init_base_tables, release_list, select_release,
                           selection_status, upload_release)
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

MAX_REQUEST = 6 * 1024 * 1024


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
        db.execute('BEGIN IMMEDIATE')
        deployment_columns = {row[1] for row in db.execute('PRAGMA table_info(deployments)')}
        migrate_names = 'firmware_name' not in deployment_columns
        if migrate_names:
            db.execute('ALTER TABLE deployments ADD COLUMN firmware_name TEXT')
        migrate_source = 'firmware_name_source' not in deployment_columns
        if migrate_source:
            db.execute('ALTER TABLE deployments ADD COLUMN firmware_name_source TEXT')
        columns = {row[1] for row in db.execute('PRAGMA table_info(firmware)')}
        if 'preview' not in columns:
            db.execute('ALTER TABLE firmware ADD COLUMN preview BLOB')
        for name, definition in [('description', "TEXT NOT NULL DEFAULT ''"), ('default_values', "TEXT NOT NULL DEFAULT '{}'"), ('last_values', 'TEXT'), ('revision', 'TEXT'), ('config_format', "TEXT NOT NULL DEFAULT 'text'")]:
            if name not in columns:
                db.execute('ALTER TABLE firmware ADD COLUMN ' + name + ' ' + definition)
        # The previously shipped Dashboard template was JSON, although older
        # records had no format field. Preserve text mode for other templates.
        if 'config_format' not in columns:
            for firmware_id, template in db.execute('SELECT id, template FROM firmware').fetchall():
                try:
                    parsed = json.loads(template)
                except (ValueError, RecursionError):
                    continue
                if isinstance(parsed, dict) and parsed.get('app') == 'dashboard':
                    db.execute('UPDATE firmware SET config_format=? WHERE id=?', ('json', firmware_id))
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
        for (firmware_id,) in db.execute('SELECT id FROM firmware WHERE revision IS NULL OR revision = ?', ('',)).fetchall():
            db.execute('UPDATE firmware SET revision=? WHERE id=?', (uuid.uuid4().hex, firmware_id))
        if migrate_names:
            # An old deployment can only be named when its image matches one
            # library entry. Keep ambiguous or deleted images unnamed.
            db.execute('''UPDATE deployments
                          SET firmware_name=(SELECT name FROM firmware WHERE image=deployments.image)
                          WHERE id IN (SELECT id FROM active)
                            AND (SELECT count(*) FROM firmware WHERE image=deployments.image)=1''')
        if migrate_source:
            # Existing names may have been inferred from an image match.
            db.execute("UPDATE deployments SET firmware_name_source='inferred' WHERE firmware_name IS NOT NULL")
        if 'entry_key' not in columns:
            db.execute('ALTER TABLE firmware ADD COLUMN entry_key TEXT')
        if 'image_uploaded_at' not in columns:
            db.execute('ALTER TABLE firmware ADD COLUMN image_uploaded_at INTEGER NOT NULL DEFAULT 0')
        for (firmware_id,) in db.execute(
                "SELECT id FROM firmware WHERE entry_key IS NULL OR entry_key=''").fetchall():
            db.execute('UPDATE firmware SET entry_key=? WHERE id=?', (uuid.uuid4().hex, firmware_id))
        db.execute('CREATE UNIQUE INDEX IF NOT EXISTS firmware_unique_entry_key ON firmware(entry_key)')
        if 'image_uploaded_at' not in deployment_columns:
            db.execute('ALTER TABLE deployments ADD COLUMN image_uploaded_at INTEGER NOT NULL DEFAULT 0')
        if 'entry_key' not in deployment_columns:
            db.execute('ALTER TABLE deployments ADD COLUMN entry_key TEXT')
            # Link only confirmed names with matching images. Never infer identity
            # again on subsequent restarts, including after deletion or ID reuse.
            db.execute("""UPDATE deployments
                          SET entry_key=(SELECT entry_key FROM firmware
                                         WHERE name=deployments.firmware_name AND image=deployments.image)
                          WHERE firmware_name_source='confirmed'""")
        db.execute('CREATE TABLE IF NOT EXISTS upload_clock '
                   '(singleton INTEGER PRIMARY KEY CHECK(singleton=1), last_timestamp INTEGER NOT NULL)')
        db.execute('INSERT OR IGNORE INTO upload_clock VALUES (1, 0)')
        db.execute("""UPDATE upload_clock SET last_timestamp=MAX(last_timestamp,
                      COALESCE((SELECT MAX(image_uploaded_at) FROM firmware), 0),
                      COALESCE((SELECT MAX(image_uploaded_at) FROM deployments), 0))
                      WHERE singleton=1""")
        db.execute('CREATE UNIQUE INDEX IF NOT EXISTS firmware_unique_name ON firmware(name)')
        init_base_tables(db)
        diagnostics.init(db)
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
        url = urlsplit(self.path)
        if url.path == '/api/time':
            return self.reply(200, {'unix_seconds': int(time.time())})
        if url.path == '/api/diagnostics/boards':
            with self.db() as db:
                return self.reply(200, diagnostics.boards(db))
        match = re.fullmatch(r'/api/diagnostics/boards/([0-9A-F]{12})', url.path)
        if match:
            try:
                query = parse_qs(url.query, strict_parsing=True)
                if set(query) - {'type', 'app', 'before', 'limit'} or any(len(v) != 1 for v in query.values()):
                    raise ValueError('Invalid diagnostic filter')
                def value(key, default=None):
                    return query.get(key, [default])[0]
                before = int(value('before')) if 'before' in query else None
                limit = int(value('limit', '100'))
                with self.db() as db:
                    return self.reply(200, diagnostics.timeline(
                        db, match.group(1), value('type'), value('app'), before, limit))
            except ValueError:
                return self.reply(400, {'error': 'Invalid diagnostic filter'})
        if self.path in ('/', '/manage', '/diagnostics') or re.fullmatch(r'/assets/[A-Za-z0-9._-]+', self.path):
            dist = Path(__file__).parent / 'frontend-dist'
            page = dist / ('index.html' if self.path in ('/', '/manage', '/diagnostics') else self.path.lstrip('/'))
            if not page.is_file():
                return self.reply(503, 'Frontend not built. Run npm install and npm run build in frontend.', 'text/plain; charset=utf-8')
            content_type = mimetypes.guess_type(page.name)[0] or 'application/octet-stream'
            return self.reply(200, page.read_bytes(), content_type)

        with self.db() as db:
            if self.path == '/api/base/releases':
                return self.reply(200, release_list(db))
            if self.path == '/api/base/status':
                return self.reply(200, {'selection': selection_status(db)})
            if self.path == '/api/base/selection':
                selection = selection_status(db)
                return self.reply(200, selection) if selection else self.reply(404, {'error': 'No base firmware selected'})
            match = re.fullmatch(r'/api/base/releases/([A-Za-z0-9][A-Za-z0-9._+\-]{0,46})/firmware\.bin', self.path)
            if match:
                row = db.execute('SELECT image FROM base_releases WHERE version=?', (match.group(1),)).fetchone()
                return (self.reply(200, row['image'], 'application/octet-stream') if row else
                        self.reply(404, {'error': 'Base firmware not found'}))
            if self.path == '/api/firmware':
                rows = db.execute('SELECT id, name, template, description, default_values, last_values, revision, config_format, image_uploaded_at, (preview IS NOT NULL) AS has_preview FROM firmware ORDER BY id DESC').fetchall()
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
            if self.path == '/api/deployment/status':
                row = db.execute('SELECT d.id, d.firmware_name, d.firmware_name_source FROM deployments d JOIN active a ON a.id=d.id').fetchone()
                return self.reply(200, dict(row) if row else {
                    'id': None, 'firmware_name': None, 'firmware_name_source': None})
            if self.path == '/api/deployment':
                row = db.execute('SELECT d.id, d.config, d.image_uploaded_at FROM deployments d JOIN active a ON a.id=d.id').fetchone()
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
        match = re.fullmatch(r'/api/diagnostics/boards/([0-9A-F]{12})', self.path)
        if match:
            with self.db() as db:
                diagnostics.clear(db, match.group(1))
            return self.reply(200, {'cleared': True})
        if self.path == '/api/base/selection':
            with self.db() as db:
                db.execute('DELETE FROM base_active WHERE singleton=1')
            return self.reply(200, {'selection': None})
        match = re.fullmatch(r'/api/firmware/([0-9]+)', self.path)
        if not match:
            return self.reply(404, {'error': 'Not found'})
        try:
            length = int(self.headers.get('Content-Length', '0'))
            if length <= 0:
                return self.reply(409, {'error': 'Firmware changed or was removed; refresh and try again'})
            if length > 1024:
                return self.reply(413, {'error': 'Request too large'})
            body = json.loads(self.rfile.read(length).decode('utf-8'))
            revision = body.get('revision') if isinstance(body, dict) else None
            if not isinstance(revision, str) or not revision or len(revision) > 128:
                return self.reply(409, {'error': 'Firmware changed or was removed; refresh and try again'})
            with self.db() as db:
                cursor = db.execute('DELETE FROM firmware WHERE id=? AND revision=?', (int(match.group(1)), revision))
                db.commit()
                if not cursor.rowcount:
                    return self.reply(409, {'error': 'Firmware changed or was removed; refresh and try again'})
                return self.reply(200, {'deleted': True})
        except (ValueError, UnicodeError):
            return self.reply(400, {'error': 'Invalid delete request'})

    def do_POST(self):
        try:
            length = int(self.headers.get('Content-Length', '0'))
            if length <= 0 or length > MAX_REQUEST:
                return self.reply(413, {'error': 'Request too large or empty'})
            if self.path == '/api/diagnostics/events' and length > 16384:
                return self.reply(413, {'error': 'Diagnostic batch too large'})
            data = json.loads(self.rfile.read(length).decode('utf-8'))
            if not isinstance(data, dict):
                raise ValueError('Expected an object')
            with self.db() as db:
                if self.path == '/api/diagnostics/events':
                    result = diagnostics.ingest(db, data)
                    db.commit()
                    return self.reply(200, result)
                if self.path == '/api/base/releases':
                    version = upload_release(db, data)
                    db.commit()
                    return self.reply(201, {'version': version})
                if self.path == '/api/base/selection':
                    selection_id = select_release(db, data)
                    db.commit()
                    if selection_id is None:
                        return self.reply(404, {'error': 'Base firmware not found'})
                    return self.reply(201, {'id': selection_id})
                if self.path == '/api/firmware':
                    firmware_id = save_firmware(db, data)
                    db.commit()
                    return self.reply(201, {'id': firmware_id})
                if self.path == '/api/deployment':
                    deployment_id = create_deployment(db, data)
                    db.commit()
                    return self.reply(201, {'id': deployment_id})
            self.reply(404, {'error': 'Not found'})
        except (StaleFirmwareError, ReleaseConflict) as error:
            self.reply(409, {'error': str(error)})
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
