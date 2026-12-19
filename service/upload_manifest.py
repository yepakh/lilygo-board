import argparse
import base64
import json
from pathlib import Path
from urllib.request import Request, urlopen

parser = argparse.ArgumentParser(description='Upload a firmware manifest to the manager')
parser.add_argument('manifest', type=Path)
parser.add_argument('--server', default='http://localhost:8081')
args = parser.parse_args()
manifest = json.loads(args.manifest.read_text(encoding='utf-8-sig'))
base = args.manifest.resolve().parent

def encoded(relative):
    return base64.b64encode((base / relative).read_bytes()).decode('ascii')

payload = {'name': manifest['name'], 'description': manifest.get('description', ''), 'config_format': manifest.get('config_format', 'text'), 'default_values': manifest.get('default_values', {}), 'image': encoded(manifest['binary']), 'template': (base / manifest['config_template']).read_text(encoding='utf-8-sig'), 'preview': encoded(manifest['preview']) if manifest.get('preview') else None}
request = Request(args.server.rstrip('/') + '/api/firmware', data=json.dumps(payload).encode('utf-8'), headers={'Content-Type':'application/json'}, method='POST')
with urlopen(request, timeout=30) as response:
    print(response.read().decode('utf-8'))
