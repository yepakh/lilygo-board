import json
from pathlib import Path
import sys
import threading
import unittest
from unittest.mock import patch
from urllib.request import urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import server


class TimeEndpointTests(unittest.TestCase):
    def test_time_is_utc_seconds_without_database_or_cache(self):
        http = server.ThreadingHTTPServer(('127.0.0.1', 0), server.Handler)
        # Deliberately omit db_path. The time endpoint must not open the database.
        thread = threading.Thread(target=http.serve_forever)
        thread.start()
        try:
            with patch('time.time', return_value=1767225600.75):
                with urlopen('http://127.0.0.1:%s/api/time' % http.server_port, timeout=5) as response:
                    self.assertEqual(response.status, 200)
                    self.assertEqual(response.headers['Cache-Control'], 'no-store')
                    self.assertEqual(json.load(response), {'unix_seconds': 1767225600})
        finally:
            http.shutdown()
            thread.join()
            http.server_close()


if __name__ == '__main__':
    unittest.main()
