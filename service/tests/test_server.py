import base64
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import server


class ServiceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.db = Path(self.temp.name) / 'firmware.sqlite3'
        self.start_server()

    def start_server(self):
        server.init_db(self.db)
        self.http = server.ThreadingHTTPServer(('127.0.0.1', 0), server.Handler)
        self.http.db_path = self.db
        self.thread = threading.Thread(target=self.http.serve_forever)
        self.thread.start()
        self.base = 'http://127.0.0.1:%s' % self.http.server_port

    def stop_server(self):
        self.http.shutdown()
        self.thread.join()
        self.http.server_close()

    def tearDown(self):
        self.stop_server()
        self.temp.cleanup()

    def request(self, path, body=None, method=None):
        if path == '/api/deployment' and body is not None and 'revision' not in body:
            rows = json.loads(self.request('/api/firmware')[1])
            match = next((row for row in rows if row['id'] == body.get('firmware_id')), None)
            body = {**body, 'revision': match['revision'] if match else ''}
        req = Request(self.base + path, data=None if body is None else json.dumps(body).encode(), method=method, headers={'Content-Type': 'application/json'})
        try:
            with urlopen(req, timeout=5) as response:
                return response.status, response.read()
        except HTTPError as error:
            return error.code, error.read()

    def save(self, name='Dashboard', **kwargs):
        payload = {'name': name, 'template': 'stop={{stop}}', 'image': base64.b64encode(b'firmware-v1').decode(), 'description': 'Departures', 'default_values': {'stop': '1'}}
        payload.update(kwargs)
        status, result = self.request('/api/firmware', payload)
        self.assertEqual(status, 201, result)
        return json.loads(result)['id']

    def list_firmware(self):
        return json.loads(self.request('/api/firmware')[1])

    def test_selected_binary_upload_preserves_applied_config_and_history(self):
        selected = self.save()
        self.assertEqual(self.request('/api/deployment', {
            'firmware_id': selected, 'values': {'stop': '42'}})[0], 201)
        original = json.loads(self.request('/api/deployment')[1])
        self.assertGreater(original['image_uploaded_at'], 0)
        self.save(image=None, template='new={{stop}}', description='Edited')
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), original)
        self.save(name='Other', image=base64.b64encode(b'other').decode())
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), original)
        self.save(image=base64.b64encode(b'v2').decode(), template='new={{stop}}')
        updated = json.loads(self.request('/api/deployment')[1])
        self.assertNotEqual(updated['id'], original['id'])
        self.assertGreater(updated['image_uploaded_at'], original['image_uploaded_at'])
        self.assertEqual(updated['config'], 'stop=42')
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % original['id']), (200, b'firmware-v1'))
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % updated['id']), (200, b'v2'))
        self.stop_server()
        self.start_server()
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), updated)
        self.save(image=base64.b64encode(b'v3').decode())
        self.assertGreater(json.loads(self.request('/api/deployment')[1])['image_uploaded_at'],
                           updated['image_uploaded_at'])

    def test_upload_clock_survives_clock_rollback_deletion_and_restart(self):
        with patch('repository.time.time_ns', return_value=2_000_000_000):
            ident = self.save()
            first = self.list_firmware()[0]
            self.assertEqual(first['image_uploaded_at'], 2000)
            self.assertEqual(self.request('/api/firmware/%d' % ident,
                                          {'revision': first['revision']}, method='DELETE')[0], 200)
        self.stop_server()
        self.start_server()
        with patch('repository.time.time_ns', return_value=1_000_000_000):
            self.save(name='Other')
            self.assertEqual(self.list_firmware()[0]['image_uploaded_at'], 2001)
            self.save(name='Other', image=None, description='Metadata')
            self.assertEqual(self.list_firmware()[0]['image_uploaded_at'], 2001)
            self.save(name='Other')
            self.assertEqual(self.list_firmware()[0]['image_uploaded_at'], 2002)

    def test_reapply_configuration_and_select_older_image_create_new_snapshots(self):
        older = self.save(name='Older')
        newer = self.save(name='Newer', image=base64.b64encode(b'newer').decode())
        self.assertEqual(self.request('/api/deployment', {
            'firmware_id': newer, 'values': {'stop': '1'}})[0], 201)
        first = json.loads(self.request('/api/deployment')[1])
        self.assertEqual(self.request('/api/deployment', {
            'firmware_id': newer, 'values': {'stop': '2'}})[0], 201)
        second = json.loads(self.request('/api/deployment')[1])
        self.assertNotEqual(first['id'], second['id'])
        self.assertEqual(first['image_uploaded_at'], second['image_uploaded_at'])
        self.assertEqual(second['config'], 'stop=2')
        self.assertEqual(self.request('/api/deployment', {
            'firmware_id': older, 'values': {'stop': '3'}})[0], 201)
        third = json.loads(self.request('/api/deployment')[1])
        self.assertLess(third['image_uploaded_at'], second['image_uploaded_at'])
        self.assertNotEqual(third['id'], second['id'])

    def test_deleted_selected_entry_cannot_be_replaced_by_reused_id_or_name(self):
        ident = self.save()
        self.assertEqual(self.request('/api/deployment', {
            'firmware_id': ident, 'values': {'stop': '42'}})[0], 201)
        active = json.loads(self.request('/api/deployment')[1])
        revision = self.list_firmware()[0]['revision']
        self.assertEqual(self.request('/api/firmware/%d' % ident,
                                      {'revision': revision}, method='DELETE')[0], 200)
        self.assertEqual(self.save(image=base64.b64encode(b'new').decode()), ident)
        self.save(image=base64.b64encode(b'newer').decode())
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), active)
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % active['id']),
                         (200, b'firmware-v1'))

    def test_invalid_upload_does_not_change_active_or_upload_clock(self):
        ident = self.save()
        self.assertEqual(self.request('/api/deployment', {
            'firmware_id': ident, 'values': {'stop': '42'}})[0], 201)
        active = json.loads(self.request('/api/deployment')[1])
        before = self.list_firmware()
        status, _ = self.request('/api/firmware', {
            'name': 'Dashboard', 'template': '{{stop}}', 'image': 'invalid!'})
        self.assertEqual(status, 400)
        self.assertEqual(self.list_firmware(), before)
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), active)

    def test_active_deployment_name_is_a_persistent_snapshot(self):
        status, body = self.request('/api/deployment/status')
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body), {'id': None, 'firmware_name': None, 'firmware_name_source': None})
        ident = self.save()
        status, result = self.request('/api/deployment', {'firmware_id': ident, 'values': {'stop': '1'}})
        self.assertEqual(status, 201)
        deployment_id = json.loads(result)['id']
        expected = {'id': deployment_id, 'firmware_name': 'Dashboard', 'firmware_name_source': 'confirmed'}
        self.assertEqual(json.loads(self.request('/api/deployment/status')[1]), expected)
        self.save(image=base64.b64encode(b'replacement').decode())
        replacement = json.loads(self.request('/api/deployment')[1])
        self.assertNotEqual(replacement['id'], deployment_id)
        expected['id'] = replacement['id']
        revision = self.list_firmware()[0]['revision']
        self.assertEqual(self.request('/api/firmware/%d' % ident, {'revision': revision}, method='DELETE')[0], 200)
        self.stop_server()
        self.start_server()
        self.assertEqual(json.loads(self.request('/api/deployment/status')[1]), expected)
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % deployment_id),
                         (200, b'firmware-v1'))

    def test_apply_persists_per_firmware_and_immutable_deployment(self):
        one = self.save()
        two = self.save(name='Other', default_values={'stop': '2'})
        status, result = self.request('/api/deployment', {'firmware_id': one, 'values': {'stop': '4'}})
        self.assertEqual(status, 201)
        deployment = json.loads(result)['id']
        status, result = self.request('/api/deployment', {'firmware_id': two, 'values': {'stop': '5'}})
        self.assertEqual(status, 201)
        second_id = json.loads(result)['id']
        self.assertEqual(json.loads(self.request('/api/deployment/status')[1]),
                         {'id': second_id, 'firmware_name': 'Other', 'firmware_name_source': 'confirmed'})
        self.save(image=base64.b64encode(b'firmware-v2').decode(), default_values={'stop': '3'})
        self.stop_server()
        self.start_server()
        items = {item['name']: item for item in self.list_firmware()}
        self.assertEqual(items['Dashboard']['default_values'], {'stop': '3'})
        self.assertEqual(items['Dashboard']['last_values'], {'stop': '4'})
        self.assertEqual(items['Other']['last_values'], {'stop': '5'})
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % deployment), (200, b'firmware-v1'))
        revision = next(x for x in self.list_firmware() if x['id'] == one)['revision']
        self.assertEqual(self.request('/api/firmware/%d' % one, {'revision': revision}, method='DELETE')[0], 200)
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % deployment), (200, b'firmware-v1'))

    def test_invalid_deployment_does_not_replace_active_or_last(self):
        ident = self.save()
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'values': {'stop': 'ok'}})[0], 201)
        active = json.loads(self.request('/api/deployment')[1])
        for values in ({}, {'stop': 'x' * 2050}, {'stop': '\0'}, {'stop': 3}):
            with self.subTest(values=values):
                self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'values': values})[0], 400)
                self.assertEqual(json.loads(self.request('/api/deployment')[1]), active)
                self.assertEqual(self.list_firmware()[0]['last_values'], {'stop': 'ok'})

    def test_manifest_upload_registers_binary_template_preview_and_defaults(self):
        folder = Path(self.temp.name)
        (folder / 'app.bin').write_bytes(b'app-image')
        (folder / 'config.txt').write_text('stop={{stop}}', encoding='utf-8')
        preview = b'\x89PNG\r\n\x1a\npreview'
        (folder / 'preview.png').write_bytes(preview)
        manifest = folder / 'firmware.json'
        manifest.write_text(json.dumps({'name': 'Manifest', 'description': 'Example', 'binary': 'app.bin', 'config_template': 'config.txt', 'preview': 'preview.png', 'default_values': {'stop': '7'}}), encoding='utf-8')
        result = subprocess.run([sys.executable, str(Path(server.__file__).parent / 'upload_manifest.py'), str(manifest), '--server', self.base], capture_output=True, text=True, check=True)
        ident = json.loads(result.stdout)['id']
        item = self.list_firmware()[0]
        self.assertEqual((item['name'], item['description'], item['default_values']), ('Manifest', 'Example', {'stop': '7'}))
        self.assertEqual(self.request('/api/firmware/%d/preview.png' % ident), (200, preview))
        deployment = json.loads(self.request('/api/deployment', {'firmware_id': ident, 'values': {'stop': '7'}})[1])['id']
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % deployment), (200, b'app-image'))

    def test_multibyte_limits_and_repeated_placeholders(self):
        image = base64.b64encode(b'image').decode()
        for size, expected in ((1024, 201), (1024, 400)):
            suffix = '' if expected == 201 else 'x'
            template = 'é' * size + suffix
            with self.subTest(template_bytes=len(template.encode('utf8'))):
                self.assertEqual(self.request('/api/firmware', {'name': 'limit', 'template': template, 'image': image})[0], expected)
        ident = self.save(name='repeat', template='{{value}}{{value}}', default_values={'value': ''})
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'values': {'value': 'é' * 512}})[0], 201)
        prior = json.loads(self.request('/api/deployment')[1])
        self.assertEqual(len(prior['config'].encode('utf8')), 2048)
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'values': {'value': 'é' * 512 + 'x'}})[0], 400)
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), prior)
        single = self.save(name='single', template='{{value}}', default_values={'value': ''})
        self.assertEqual(self.request('/api/deployment', {'firmware_id': single, 'values': {'value': 'é' * 1024}})[0], 201)
        accepted = json.loads(self.request('/api/deployment')[1])
        self.assertEqual(len(accepted['config'].encode('utf8')), 2048)
        self.assertEqual(self.request('/api/deployment', {'firmware_id': single, 'values': {'value': 'é' * 1024 + 'x'}})[0], 400)
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), accepted)

    def test_stale_selection_cannot_deploy_replacement_or_reused_id(self):
        first = self.save(name='A')
        stale = next(x for x in self.list_firmware() if x['id'] == first)['revision']
        self.assertEqual(self.request('/api/deployment', {'firmware_id': first, 'revision': stale, 'values': {'stop': '1'}})[0], 201)
        active = json.loads(self.request('/api/deployment')[1])
        self.request('/api/firmware/%d' % first, {'revision': stale}, method='DELETE')
        second = self.save(name='B', image=base64.b64encode(b'other').decode())
        self.assertEqual(self.request('/api/deployment', {'firmware_id': first, 'revision': stale, 'values': {'stop': '1'}})[0], 409)
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), active)
        self.assertNotEqual(next(x for x in self.list_firmware() if x['id'] == second)['revision'], stale)

    def test_stale_delete_cannot_remove_reused_id(self):
        first = self.save(name='A')
        revision_a = next(x for x in self.list_firmware() if x['id'] == first)['revision']
        self.assertEqual(self.request('/api/firmware/%d' % first, {'revision': revision_a}, method='DELETE')[0], 200)
        second = self.save(name='B', image=base64.b64encode(b'other').decode())
        self.assertEqual(first, second)
        self.assertEqual(self.request('/api/firmware/%d' % first, {'revision': revision_a}, method='DELETE')[0], 409)
        self.assertEqual(self.request('/api/firmware/%d' % first, method='DELETE')[0], 409)
        self.assertEqual([x['name'] for x in self.list_firmware()], ['B'])
        revision_b = self.list_firmware()[0]['revision']
        status, result = self.request('/api/deployment', {'firmware_id': second, 'revision': revision_b, 'values': {'stop': '1'}})
        self.assertEqual(status, 201)
        deployment = json.loads(result)['id']
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % deployment), (200, b'other'))
        self.assertEqual(self.request('/api/firmware/%d' % second, {'revision': revision_b}, method='DELETE')[0], 200)
        self.assertEqual(self.request('/api/deployments/%d/firmware.bin' % deployment), (200, b'other'))

    def test_delete_rejects_replaced_firmware_revision(self):
        ident = self.save()
        original = self.list_firmware()[0]['revision']
        self.save(image=base64.b64encode(b'new-image').decode())
        self.assertEqual(self.request('/api/firmware/%d' % ident, {'revision': original}, method='DELETE')[0], 409)
        self.assertEqual(len(self.list_firmware()), 1)

    def test_revision_rejects_stale_replacement_and_missing_revision(self):
        ident = self.save()
        original = self.list_firmware()[0]['revision']
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'revision': original, 'values': {'stop': '1'}})[0], 201)
        active = json.loads(self.request('/api/deployment')[1])
        self.save(image=base64.b64encode(b'changed').decode())
        replacement = json.loads(self.request('/api/deployment')[1])
        self.assertNotEqual(active['id'], replacement['id'])
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'revision': original, 'values': {'stop': '1'}})[0], 409)
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'revision': None, 'values': {'stop': '1'}})[0], 409)
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), replacement)

    def test_json_template_renders_strings_and_rejects_bad_json(self):
        template = (Path(server.__file__).resolve().parents[1] / 'apps/Dashboard/config-template.txt').read_text(encoding='utf-8-sig')
        values = {'latitude': '51.05', 'longitude': '13.74', 'stop_1_id': '1', 'stop_1_platform': 'A"1\\x', 'stop_2_id': '2', 'stop_2_platform': '4'}
        ident = self.save(name='json', template=template, config_format='json', default_values=values)
        revision = next(x for x in self.list_firmware() if x['id'] == ident)['revision']
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'revision': revision, 'values': values})[0], 201)
        active = json.loads(self.request('/api/deployment')[1])
        self.assertEqual(json.loads(active['config'])['stop_1_platform'], 'A"1\\x')
        invalid = {**values, 'stop_1_platform': 'é'*1024}
        self.assertEqual(self.request('/api/deployment', {'firmware_id': ident, 'revision': revision, 'values': invalid})[0], 400)
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), active)
        self.assertEqual(next(x for x in self.list_firmware() if x['id'] == ident)['last_values'], values)
        bad = {'name':'bad-json','template':'{"x":','config_format':'json','image':base64.b64encode(b'x').decode()}
        self.assertEqual(self.request('/api/firmware', bad)[0], 400)

    def test_json_rendered_utf8_limit_preserves_active_on_failure(self):
        ident = self.save(name='json-limit', template='{"v":"{{v}}"}', config_format='json', default_values={'v': ''})
        revision = next(x for x in self.list_firmware() if x['id'] == ident)['revision']
        data = {'firmware_id': ident, 'revision': revision, 'values': {'v': 'é' * 1020}}
        self.assertEqual(self.request('/api/deployment', data)[0], 201)
        active = json.loads(self.request('/api/deployment')[1])
        self.assertEqual(len(active['config'].encode('utf-8')), 2048)
        data['values']['v'] += 'x'
        self.assertEqual(self.request('/api/deployment', data)[0], 400)
        self.assertEqual(json.loads(self.request('/api/deployment')[1]), active)
        self.assertEqual(next(x for x in self.list_firmware() if x['id'] == ident)['last_values'], {'v': 'é' * 1020})

    def test_preview_and_replacement_preserve_binary(self):
        png = b'\x89PNG\r\n\x1a\nexample'
        ident = self.save(preview=base64.b64encode(png).decode())
        self.assertEqual(self.request('/api/firmware/%d/preview.png' % ident), (200, png))
        self.assertEqual(self.save(image=None, description='Updated'), ident)
        self.assertEqual(self.request('/api/firmware/%d/preview.png' % ident), (200, png))
        self.assertEqual(len(self.list_firmware()), 1)
        self.assertEqual(self.list_firmware()[0]['description'], 'Updated')
        self.assertEqual(self.request('/api/firmware', {'name': 'bad', 'template': '', 'image': 'invalid!'})[0], 400)
        self.assertEqual(self.request('/api/firmware', {'name': 'bad', 'template': '', 'image': base64.b64encode(b'x').decode(), 'default_values': {'unknown': 'x'}})[0], 400)


class MigrationTests(unittest.TestCase):
    def test_existing_confirmed_snapshot_links_once_with_unknown_timestamp(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'old.sqlite3'
            with closing(sqlite3.connect(path)) as db:
                db.executescript("""
                    CREATE TABLE firmware (id INTEGER PRIMARY KEY, name TEXT NOT NULL,
                        image BLOB NOT NULL, template TEXT NOT NULL);
                    CREATE TABLE deployments (id INTEGER PRIMARY KEY AUTOINCREMENT,
                        image BLOB NOT NULL, config TEXT NOT NULL,
                        firmware_name TEXT, firmware_name_source TEXT);
                    CREATE TABLE active (id INTEGER NOT NULL);
                """)
                db.execute('INSERT INTO firmware VALUES (1, ?, ?, ?)', ('Dashboard', b'old', ''))
                db.execute('INSERT INTO deployments VALUES (1, ?, ?, ?, ?)',
                           (b'old', 'saved=config', 'Dashboard', 'confirmed'))
                db.execute('INSERT INTO deployments VALUES (2, ?, ?, ?, ?)',
                           (b'old', 'other=config', 'Dashboard', 'inferred'))
                db.execute('INSERT INTO active VALUES (1)')
                db.commit()
            server.init_db(path)
            server.init_db(path)
            with closing(sqlite3.connect(path)) as db:
                key, stamp = db.execute('SELECT entry_key, image_uploaded_at FROM firmware').fetchone()
                snapshots = db.execute(
                    'SELECT entry_key, image_uploaded_at, config FROM deployments ORDER BY id').fetchall()
                self.assertTrue(key)
                self.assertEqual(stamp, 0)
                self.assertEqual(snapshots, [(key, 0, 'saved=config'), (None, 0, 'other=config')])

    def test_legacy_active_name_requires_a_unique_image_match(self):
        for names, expected in ((['Dashboard'], 'Dashboard'),
                                (['Dashboard', 'Other'], None), ([], None)):
            with self.subTest(names=names), tempfile.TemporaryDirectory() as folder:
                path = Path(folder) / 'old.sqlite3'
                with closing(sqlite3.connect(path)) as db:
                    db.executescript("""
                        CREATE TABLE firmware (id INTEGER PRIMARY KEY, name TEXT NOT NULL,
                            image BLOB NOT NULL, template TEXT NOT NULL);
                        CREATE TABLE deployments (id INTEGER PRIMARY KEY AUTOINCREMENT,
                            image BLOB NOT NULL, config TEXT NOT NULL);
                        CREATE TABLE active (id INTEGER NOT NULL);
                    """)
                    db.executemany('INSERT INTO firmware (name,image,template) VALUES (?,?,?)',
                                   [(name, b'old', '') for name in names])
                    db.execute('INSERT INTO deployments (image,config) VALUES (?,?)', (b'old', ''))
                    db.execute('INSERT INTO active (id) VALUES (1)')
                    db.commit()
                server.init_db(path)
                server.init_db(path)
                with closing(sqlite3.connect(path)) as db:
                    row = db.execute('SELECT firmware_name, firmware_name_source FROM deployments WHERE id=1').fetchone()
                self.assertEqual(row, (expected, 'inferred' if expected else None))

    def test_names_without_provenance_are_migrated_as_inferred(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'old.sqlite3'
            with closing(sqlite3.connect(path)) as db:
                db.execute('CREATE TABLE deployments (id INTEGER PRIMARY KEY AUTOINCREMENT, image BLOB NOT NULL, config TEXT NOT NULL, firmware_name TEXT)')
                db.execute('INSERT INTO deployments (image,config,firmware_name) VALUES (?,?,?)',
                           (b'old', '', 'Possible'))
                db.commit()
            server.init_db(path)
            server.init_db(path)
            with closing(sqlite3.connect(path)) as db:
                row = db.execute('SELECT firmware_name, firmware_name_source FROM deployments').fetchone()
            self.assertEqual(row, ('Possible', 'inferred'))

    def test_legacy_deleted_original_cannot_confirm_remaining_alias(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'old.sqlite3'
            with closing(sqlite3.connect(path)) as db:
                db.executescript("""
                    CREATE TABLE firmware (id INTEGER PRIMARY KEY, name TEXT NOT NULL,
                        image BLOB NOT NULL, template TEXT NOT NULL);
                    CREATE TABLE deployments (id INTEGER PRIMARY KEY AUTOINCREMENT,
                        image BLOB NOT NULL, config TEXT NOT NULL);
                    CREATE TABLE active (id INTEGER NOT NULL);
                """)
                db.execute('INSERT INTO firmware VALUES (2, ?, ?, ?)', ('Alias', b'same', ''))
                db.execute('INSERT INTO deployments (image,config) VALUES (?,?)', (b'same', ''))
                db.execute('INSERT INTO active VALUES (1)')
                db.commit()
            server.init_db(path)
            server.init_db(path)
            with closing(sqlite3.connect(path)) as db:
                self.assertEqual(db.execute('SELECT firmware_name, firmware_name_source FROM deployments').fetchone(),
                                 ('Alias', 'inferred'))

    def test_duplicate_names_migrate_without_losing_firmware(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'old.sqlite3'
            with closing(sqlite3.connect(path)) as db:
                db.execute('CREATE TABLE firmware (id INTEGER PRIMARY KEY, name TEXT NOT NULL, image BLOB NOT NULL, template TEXT NOT NULL)')
                db.executemany('INSERT INTO firmware VALUES (?, ?, ?, ?)', [(1, 'Dashboard', b'first', ''), (2, 'Dashboard', b'second', ''), (3, 'Dashboard (legacy 1)', b'third', '')])
                db.commit()
            server.init_db(path)
            server.init_db(path)
            with closing(sqlite3.connect(path)) as db:
                rows = db.execute('SELECT id, name, image FROM firmware ORDER BY id').fetchall()
            self.assertEqual(len(rows), 3)
            self.assertEqual([row[2] for row in rows], [b'first', b'second', b'third'])
            self.assertEqual(len({row[1] for row in rows}), 3)
            self.assertEqual(rows[1][1], 'Dashboard')
            with closing(sqlite3.connect(path)) as db:
                revisions = db.execute('SELECT revision FROM firmware').fetchall()
            self.assertTrue(all(row[0] for row in revisions))
            self.assertEqual(len({row[0] for row in revisions}), 3)

    def test_existing_dashboard_json_template_migrates_to_json_mode(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'old.sqlite3'
            with closing(sqlite3.connect(path)) as db:
                db.execute('CREATE TABLE firmware (id INTEGER PRIMARY KEY, name TEXT NOT NULL, image BLOB NOT NULL, template TEXT NOT NULL)')
                db.execute('INSERT INTO firmware VALUES (1, ?, ?, ?)', ('Dashboard', b'bytes', '{"app":"dashboard","stop_1_platform":"{{platform}}"}'))
                db.commit()
            server.init_db(path)
            with closing(sqlite3.connect(path)) as db:
                self.assertEqual(db.execute('SELECT config_format FROM firmware').fetchone()[0], 'json')

    def test_old_firmware_table_gains_new_columns_without_losing_data(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'old.sqlite3'
            with closing(sqlite3.connect(path)) as db:
                db.execute('CREATE TABLE firmware (id INTEGER PRIMARY KEY, name TEXT NOT NULL, image BLOB NOT NULL, template TEXT NOT NULL)')
                db.execute('INSERT INTO firmware VALUES (1, ?, ?, ?)', ('legacy', b'bytes', ''))
                db.commit()
            server.init_db(path)
            server.init_db(path)
            with closing(sqlite3.connect(path)) as db:
                row = db.execute('SELECT name, image, description, default_values, last_values, preview FROM firmware').fetchone()
                self.assertEqual(row, ('legacy', b'bytes', '', '{}', None, None))


if __name__ == '__main__':
    unittest.main()
