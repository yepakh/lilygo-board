"""Base release contract exercised through the real HTTP service."""
import base64
from contextlib import closing
import hashlib
import json
from pathlib import Path
import sqlite3
import struct
import sys
import tempfile
import threading
import unittest
from urllib.error import HTTPError
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import server


def updater_image(payload=b'fixture'):
    # ESP32-S3 application header, one segment, checksum and appended hash.
    header = bytearray(24)
    header[0:2] = bytes([0xE9, 1])
    header[12:14] = struct.pack('<H', 9)
    header[23] = 1
    segment = struct.pack('<I', 0x3C000020) + b'L\x00\x00\x00'
    data = struct.pack('<I', 0xABCD5432) + b'LILYGO_BASE_FW_V1' + payload
    segment = struct.pack('<II', 0x3C000020, len(data)) + data
    image = bytes(header) + segment
    checksum = 0xEF
    for byte in data:
        checksum ^= byte
    image += bytes((-len(image) - 1) % 16) + bytes([checksum])
    return image + hashlib.sha256(image).digest()


class BaseFirmwareTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.db = Path(self.temp.name) / 'test.sqlite3'
        server.init_db(self.db)
        self.http = server.ThreadingHTTPServer(('127.0.0.1', 0), server.Handler)
        self.http.db_path = self.db
        self.thread = threading.Thread(target=self.http.serve_forever)
        self.thread.start()
        self.base = 'http://127.0.0.1:%d' % self.http.server_port

    def tearDown(self):
        self.http.shutdown()
        self.thread.join()
        self.http.server_close()
        self.temp.cleanup()

    def request(self, path, body=None, method=None):
        request = Request(self.base + path, method=method,
                          data=None if body is None else json.dumps(body).encode(),
                          headers={'Content-Type': 'application/json'})
        try:
            with urlopen(request, timeout=5) as response:
                return response.status, response.read()
        except HTTPError as error:
            return error.code, error.read()

    def upload(self, version, image):
        return self.request('/api/base/releases', {
            'version': version, 'image': base64.b64encode(image).decode('ascii')})

    def test_immutable_releases_and_independent_selection(self):
        image = updater_image()
        self.assertEqual(self.upload('1.0', image)[0], 201)
        self.assertEqual(self.upload('1.0', image)[0], 201)
        self.assertEqual(self.upload('1.0', updater_image(b'changed'))[0], 409)
        self.assertIsNone(json.loads(self.request('/api/base/status')[1])['selection'])
        self.assertEqual(self.request('/api/base/releases/1.0/firmware.bin'), (200, image))
        self.assertEqual(self.upload('0.9', updater_image(b'older'))[0], 201)
        self.assertEqual(self.upload('1.1', image)[0], 201)
        first = json.loads(self.request('/api/base/selection', {'version': '1.0'})[1])
        second = json.loads(self.request('/api/base/selection', {'version': '1.0'})[1])
        self.assertGreater(second['id'], first['id'])
        status = json.loads(self.request('/api/base/status')[1])['selection']
        self.assertEqual(status['sha256'], hashlib.sha256(image).hexdigest())
        self.assertEqual(status['size'], len(image))
        self.assertEqual(status['compatibility'], 'lilygo-base-v1')
        self.assertEqual(status['chip'], 'esp32s3')
        self.assertEqual(self.request('/api/base/selection', {'version': '1.1'})[0], 201)
        alias = json.loads(self.request('/api/base/status')[1])['selection']
        self.assertEqual(alias['version'], '1.1')
        self.assertEqual(alias['sha256'], status['sha256'])
        self.assertEqual(self.request('/api/base/selection', {'version': '0.9'})[0], 201)
        self.assertEqual(self.request('/api/base/selection', method='DELETE')[0], 200)
        self.assertIsNone(json.loads(self.request('/api/base/status')[1])['selection'])
        self.assertEqual(self.request('/api/deployment')[0], 404)

    def test_invalid_images_and_labels_leave_state_unchanged(self):
        valid = updater_image()
        self.assertEqual(self.upload('1', valid)[0], 201)
        for version, image in [('bad/path', valid), ('2', b'not an image'),
                               ('2', valid.replace(b'LILYGO_BASE_FW_V1', b'ordinary app')),
                               ('2', valid[:12] + b'\x00\x00' + valid[14:]),
                               ('2', valid[:-1]), ('2', valid[:-1] + bytes([valid[-1] ^ 1])),
                               ('2', bytes(3 * 1024 * 1024 + 1))]:
            with self.subTest(version=version, length=len(image)):
                self.assertEqual(self.upload(version, image)[0], 400)
        self.assertEqual(len(json.loads(self.request('/api/base/releases')[1])), 1)
        self.assertEqual(self.request('/api/base/selection', {'version': 'missing'})[0], 404)
        with closing(sqlite3.connect(self.db)) as db:
            self.assertEqual(db.execute('PRAGMA quick_check').fetchone()[0], 'ok')


if __name__ == '__main__':
    unittest.main()
