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

    def test_daily_timings_and_clock_sources_preserve_legacy_events(self):
        kinds = [
            ('stage', 5, 'ok'), ('clock_start', 10, 'none'),
            ('clock_manager_end', 30, 'error'), ('clock_rtc', 31, 'ok'),
            ('clock_end', 32, 'ok'), ('transit_start', 40, 'none'),
            ('transit_end', 140, 'error'), ('weather_start', 150, 'none'),
            ('weather_end', 350, 'ok'),
        ]
        self.ingest('AABBCCDDEEFF', [event(i, type=kind, elapsed_ms=elapsed, outcome=outcome)
                                      for i, (kind, elapsed, outcome) in enumerate(kinds)])
        summary = diagnostics.timeline(self.db, 'AABBCCDDEEFF')['summary']
        self.assertEqual(summary['transit_ms'], {'count': 1, 'average': 100})
        self.assertEqual(summary['weather_ms'], {'count': 1, 'average': 200})
        self.assertEqual(summary['clock_sources'], {'manager': 0, 'rtc': 1, 'ntp': 0, 'unavailable': 0})
        self.assertEqual(summary['clock_success'], 1)

    def test_source_timings_do_not_pair_across_sessions_or_apps(self):
        self.ingest('AABBCCDDEEFF', [
            event(0, type='transit_start', elapsed_ms=10),
            event(1, type='transit_end', elapsed_ms=20, app='other'),
            event(0, type='weather_end', elapsed_ms=30, session='b' * 32),
        ])
        summary = diagnostics.timeline(self.db, 'AABBCCDDEEFF')['summary']
        self.assertEqual(summary['transit_ms']['count'], 0)
        self.assertEqual(summary['weather_ms']['count'], 0)

    def test_daily_stage_markers_decode_only_for_the_matching_version(self):
        markers = [
            ('none', 'none', 'transit_start'), ('ok', 'network', 'transit_end'),
            ('none', 'other', 'weather_start'), ('error', 'http', 'weather_end'),
            ('error', 'invalid', 'clock_manager_end'), ('ok', 'storage', 'clock_rtc'),
            ('error', 'timeout', 'clock_ntp_end'),
            ('ok', 'other', 'stage'), ('error', 'unavailable', 'stage'),
            ('error', 'storage', 'stage'),
        ]
        records = [event(i, app='other', app_version='daily-1.2', type='stage',
                         outcome=outcome, code=code)
                   for i, (outcome, code, _) in enumerate(markers)]
        self.ingest('AABBCCDDEEFF', records)
        # Retries still compare the original stored payload.
        self.ingest('AABBCCDDEEFF', records)
        result = diagnostics.timeline(self.db, 'AABBCCDDEEFF', limit=20)
        self.assertEqual([e['type'] for e in reversed(result['events'])], [m[2] for m in markers])
        self.assertEqual(diagnostics.timeline(self.db, 'AABBCCDDEEFF', kind='weather_end')['events'][0]['code'], 'network')
        old = event(app='other', app_version='daily-1.1', type='stage', outcome='ok', code='network')
        self.assertEqual(diagnostics.display_event(old), old)

    def test_daily_forecast_only_has_no_transit_timing(self):
        rows = [event(i, app='other', app_version='daily-1.4', type='stage',
                      elapsed_ms=elapsed, outcome=outcome, code=code)
                for i, (elapsed, outcome, code) in enumerate([
                    (100, 'none', 'verification'), (350, 'ok', 'http')])]
        self.ingest('AABBCCDDEEFF', rows)
        summary = diagnostics.timeline(self.db, 'AABBCCDDEEFF')['summary']
        self.assertEqual(summary['weather_ms'], {'count': 1, 'average': 250})
        self.assertEqual(summary['transit_ms']['count'], 0)
        self.assertEqual(diagnostics.display_event({**rows[0], 'app_version': 'daily-1.3'})['type'], 'stage')

    def test_daily_forecast_records_clock_source_without_transit(self):
        for code, source in [('invalid', 'manager'), ('storage', 'rtc'), ('timeout', 'ntp')]:
            with self.subTest(source=source):
                rows = [event(i, app='other', app_version='daily-1.4', type='stage',
                              elapsed_ms=elapsed, outcome=outcome, code=detail)
                        for i, (elapsed, outcome, detail) in enumerate([
                            (50, 'ok', code), (100, 'none', 'verification'), (350, 'ok', 'http')])]
                result = diagnostics.summary(rows)
                self.assertEqual(result['clock_sources'][source], 1)
                self.assertEqual(result['transit_ms']['count'], 0)
                self.assertEqual(result['weather_ms'], {'count': 1, 'average': 250})

    def test_daily_14_main_keeps_parallel_and_sequential_source_timings(self):
        for code in ('none', 'storage', 'timeout', 'other', 'network', 'http'):
            with self.subTest(code=code):
                rows = [event(i, app='other', app_version='daily-1.4', type='stage',
                              elapsed_ms=elapsed, outcome=outcome, code=detail)
                        for i, (elapsed, outcome, detail) in enumerate([
                            (100, 'none', code), (200, 'ok', 'network'), (350, 'ok', 'http')])]
                result = diagnostics.summary(rows)
                self.assertEqual(result['transit_ms'], {'count': 1, 'average': 100})
                self.assertEqual(result['weather_ms'], {'count': 1, 'average': 250 if code in ('none', 'storage', 'timeout') else 150})

    def test_daily_shared_boundaries_measure_each_source(self):
        rows = [event(i, app='other', app_version='daily-1.2', type='stage',
                      elapsed_ms=elapsed, outcome=outcome, code=code)
                for i, (elapsed, outcome, code) in enumerate([
                    (100, 'ok', 'storage'), (200, 'error', 'network'), (450, 'ok', 'http')])]
        self.ingest('AABBCCDDEEFF', rows)
        result = diagnostics.timeline(self.db, 'AABBCCDDEEFF')['summary']
        self.assertEqual(result['clock_sources']['rtc'], 1)
        self.assertEqual(result['transit_ms'], {'count': 1, 'average': 100})
        self.assertEqual(result['weather_ms'], {'count': 1, 'average': 250})
        failed = event(0, session='b' * 32, app='other', app_version='daily-1.2',
                       type='stage', elapsed_ms=600, outcome='error', code='timeout')
        self.ingest('AABBCCDDEEFF', [failed])
        result = diagnostics.timeline(self.db, 'AABBCCDDEEFF')['summary']
        self.assertEqual(result['clock_sources']['unavailable'], 1)
        self.assertEqual(result['transit_ms']['count'], 1)

    def test_daily_parallel_boundaries_measure_each_source(self):
        markers = [
            (110, 'none', 'storage'),
            (180, 'ok', 'http'), (350, 'error', 'network'),
        ]
        rows = [event(i, app='other', app_version='daily-1.3', type='stage',
                      elapsed_ms=elapsed, outcome=outcome, code=code)
                for i, (elapsed, outcome, code) in enumerate(markers)]
        self.ingest('AABBCCDDEEFF', rows)
        result = diagnostics.timeline(self.db, 'AABBCCDDEEFF')['summary']
        self.assertEqual(result['clock_sources']['rtc'], 1)
        self.assertEqual(result['transit_ms'], {'count': 1, 'average': 240})
        self.assertEqual(result['weather_ms'], {'count': 1, 'average': 70})

    def test_daily_parallel_clock_and_display_pairs_remain_native(self):
        for code, source, mode in [('none', 'manager', 'parallel'), ('storage', 'rtc', 'parallel'),
                                   ('timeout', 'ntp', 'parallel'), ('other', 'manager', 'sequential'),
                                   ('network', 'rtc', 'sequential'), ('http', 'ntp', 'sequential')]:
            with self.subTest(source=source, mode=mode):
                rows = [event(i, app='other', app_version='daily-1.3', type=kind,
                              elapsed_ms=elapsed, outcome=result, code=detail)
                        for i, (kind, elapsed, result, detail) in enumerate([
                            ('clock_start', 10, 'none', 'none'), ('clock_end', 40, 'ok', 'none'),
                            ('display_start', 100, 'none', 'none'), ('display_end', 200, 'ok', 'none'),
                            ('stage', 50, 'none', code), ('stage', 250, 'error', 'network'),
                            ('stage', 500, 'ok', 'http'),
                        ])]
                result = diagnostics.summary(rows)
                self.assertEqual(result['clock_sources'][source], 1)
                self.assertEqual(result['clock_success'], 1)
                self.assertEqual(result['transit_ms']['average'], 200)
                self.assertEqual(result['weather_ms']['average'], 450 if mode == 'parallel' else 250)
                self.assertEqual([diagnostics.display_event(row)['type'] for row in rows[:4]],
                                 ['clock_start', 'clock_end', 'display_start', 'display_end'])
                decoded = diagnostics.display_event(rows[4])
                self.assertEqual(decoded['clock_source'], source)
                self.assertEqual(decoded['fetch_mode'], mode)
                self.assertEqual(decoded['code'], 'none')
                # The legacy FIFO may have removed all native timing pairs.
                retained = diagnostics.summary(rows[4:])
                self.assertEqual(retained['clock_sources'][source], 1)
                self.assertEqual(retained['transit_ms'], result['transit_ms'])
                self.assertEqual(retained['weather_ms'], result['weather_ms'])

    def test_daily_parallel_unavailable_clock_survives_without_native_pair(self):
        row = event(app='other', app_version='daily-1.3', type='stage',
                    outcome='error', code='timeout', elapsed_ms=100)
        result = diagnostics.summary([row])
        self.assertEqual(result['clock_sources']['unavailable'], 1)
        self.assertEqual(result['transit_ms']['count'], 0)
        self.assertEqual(result['weather_ms']['count'], 0)


if __name__ == '__main__':
    unittest.main()
