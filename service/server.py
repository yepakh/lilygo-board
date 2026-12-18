"""Serve one ESP32 application image on a trusted local network."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != '/firmware.bin':
            self.send_error(404)
            return
        try:
            with self.server.image.open('rb') as image:
                size = image.seek(0, 2)
                image.seek(0)
                if not size:
                    self.send_error(503, 'Firmware image is empty')
                    return
                self.send_response(200)
                self.send_header('Content-Type', 'application/octet-stream')
                self.send_header('Content-Length', str(size))
                self.end_headers()
                while chunk := image.read(65536):
                    self.wfile.write(chunk)
        except FileNotFoundError:
            self.send_error(503, 'Firmware image not found')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--image', type=Path, required=True, help='ESP32 application .bin')
    parser.add_argument('--host', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=8080)
    args = parser.parse_args()
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    server.image = args.image
    print(f'Serving {args.image} on {args.host}:{args.port}', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == '__main__':
    main()
