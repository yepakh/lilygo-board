import json
from contextlib import closing
from pathlib import Path
import sqlite3
import sys
import tempfile
import threading
import unittest
from urllib.error import HTTPError
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import diagnostics
import server


def event(seq=0, **changes):
    return {'session': 'a' * 32, 'seq': seq, 'app': 'dashboard',
            'type': 'app_ready', 'elapsed_ms': 123, 'outcome': 'ok',
            'code': 'none', 'base_version': '1.2.3', 'app_version': '1.0',
            'wall_time': None, 'lost': 0, 'reset': 'unknown', 'wake': 'none', **changes}


class DiagnosticsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.path = Path(self.temp.name) / 'data.sqlite3'
        server.init_db(self.path)
        self.db = sqlite3.connect(self.path)
        self.db.row_factory = sqlite3.Row

    def tearDown(self):
        self.db.close()
        self.temp.cleanup()

    def ingest(self, board, events):
        with self.db:
            return diagnostics.ingest(self.db, {'board': board, 'events': events})

    def test_validation_is_atomic_and_rejects_unknown_fields(self):
        for bad in (event(1, password='secret'), event(1, type='arbitrary'),
                    event(1, elapsed_ms=True), event(1, wall_time=0)):
            with self.assertRaises(ValueError):
                self.ingest('AABBCCDDEEFF', [event(), bad])
            self.assertEqual(self.db.execute('SELECT count(*) FROM diagnostic_events').fetchone()[0], 0)

    def test_retries_isolation_conflicts_and_clear(self):
        self.ingest('AABBCCDDEEFF', [event()])
        self.ingest('AABBCCDDEEFF', [event()])
        self.ingest('112233445566', [event()])
        with self.assertRaises(ValueError):
            self.ingest('AABBCCDDEEFF', [event(elapsed_ms=999)])
        self.assertEqual(len(diagnostics.boards(self.db)), 2)
        with self.db:
            diagnostics.clear(self.db, 'AABBCCDDEEFF')
        self.assertEqual([x['board'] for x in diagnostics.boards(self.db)], ['112233445566'])
        self.ingest('AABBCCDDEEFF', [event()])
        self.assertEqual(len(diagnostics.boards(self.db)), 1)

    def test_http_ingestion_filters_and_clear(self):
        http = server.ThreadingHTTPServer(('127.0.0.1', 0), server.Handler)
        http.db_path = self.path
        thread = threading.Thread(target=http.serve_forever)
        thread.start()
        base = 'http://127.0.0.1:%s' % http.server_port
        def request(path, data=None, method=None):
            req = Request(base + path, data=None if data is None else json.dumps(data).encode(), method=method)
            try:
                with urlopen(req, timeout=5) as response:
                    return response.status, json.load(response)
            except HTTPError as error:
                return error.code, json.load(error)
        try:
            batch = {'board': 'AABBCCDDEEFF', 'events': [event(), event(1, type='wifi_end')]}
            self.assertEqual(request('/api/diagnostics/events', batch)[0], 200)
            self.assertEqual(request('/api/diagnostics/events', batch)[1]['inserted'], 0)
            self.assertEqual(request('/api/diagnostics/events', {**batch, 'token': 'secret'})[0], 400)
            status, result = request('/api/diagnostics/boards/AABBCCDDEEFF?type=wifi_end')
            self.assertEqual(status, 200)
            self.assertEqual([e['type'] for e in result['events']], ['wifi_end'])
            self.assertEqual(request('/api/diagnostics/boards/AABBCCDDEEFF', method='DELETE')[0], 200)
            self.assertEqual(request('/api/diagnostics/boards')[1], [])
        finally:
            http.shutdown()
            thread.join()
            http.server_close()

    def test_migration_preserves_existing_deployment(self):
        legacy = Path(self.temp.name) / 'legacy.sqlite3'
        with closing(sqlite3.connect(legacy)) as db:
            db.executescript("""CREATE TABLE firmware(id INTEGER PRIMARY KEY, name TEXT, image BLOB, template TEXT);
                CREATE TABLE deployments(id INTEGER PRIMARY KEY AUTOINCREMENT, image BLOB, config TEXT);
                CREATE TABLE active(id INTEGER NOT NULL);
                INSERT INTO firmware VALUES(1, 'sample', X'0102', 'test');
                INSERT INTO deployments VALUES(1, X'0102', 'config');
                INSERT INTO active VALUES(1);""")
        server.init_db(legacy)
        server.init_db(legacy)
        with closing(sqlite3.connect(legacy)) as db:
            self.assertEqual(db.execute('SELECT image, config FROM deployments').fetchone(), (b'\x01\x02', 'config'))
            self.assertEqual(db.execute('SELECT id FROM active').fetchone(), (1,))

    def test_retention_and_duration_samples(self):
        for start in range(0, 10010, 10):
            self.ingest('AABBCCDDEEFF', [event(i) for i in range(start, start + 10)])
        self.assertEqual(self.db.execute('SELECT count(*) FROM diagnostic_events').fetchone()[0], 10000)
        self.ingest('AABBCCDDEEFF', [event(0)])
        self.assertEqual(self.db.execute('SELECT count(*) FROM diagnostic_events').fetchone()[0], 10000)
        self.ingest('112233445566', [event(0, type='download_start', app='updater', elapsed_ms=50),
                                    event(1, type='download_end', app='updater', elapsed_ms=90)])
        result = diagnostics.timeline(self.db, '112233445566')
        self.assertEqual(result['summary']['download_ms'], {'count': 1, 'average': 40})
        self.assertIsNone(result['summary']['startup_ms']['average'])
        self.ingest('112233445566', [event(2, type='rollback', outcome='error', code='verification')])
        self.assertEqual(diagnostics.timeline(self.db, '112233445566')['recent_errors'][0]['type'], 'rollback')

    def test_application_rollback_does_not_consume_base_trial(self):
        self.ingest('AABBCCDDEEFF', [
            event(0, app='updater', type='trial_start', elapsed_ms=10),
            event(1, app='updater', type='rollback', outcome='error', elapsed_ms=20),
            event(2, app='updater', type='confirm', elapsed_ms=35)])
        self.assertEqual(diagnostics.timeline(self.db, 'AABBCCDDEEFF')['summary']['trial_ms'],
                         {'count': 1, 'average': 25})


if __name__ == '__main__':
    unittest.main()
