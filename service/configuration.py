"""Validate and render plain-text or JSON firmware templates."""
import base64
import json
import re

VARIABLE = re.compile(r'\{\{\s*([A-Za-z_][A-Za-z0-9_]*)\s*\}\}')


def template_names(template: str, config_format: str) -> set:
    if config_format == 'text':
        return set(VARIABLE.findall(template))
    if config_format != 'json':
        raise ValueError('Configuration format must be text or json')
    try:
        parsed = json.loads(template)
    except (ValueError, RecursionError):
        raise ValueError('Invalid JSON configuration template') from None
    found = set()
    def visit(value):
        if isinstance(value, str):
            found.update(VARIABLE.findall(value))
        elif isinstance(value, list):
            for item in value:
                visit(item)
        elif isinstance(value, dict):
            for key, item in value.items():
                if VARIABLE.search(key):
                    raise ValueError('JSON template variables cannot appear in object keys')
                visit(item)
    try:
        visit(parsed)
    except RecursionError:
        raise ValueError('JSON configuration template is too deeply nested') from None
    return found


def render_config(template: str, config_format: str, values: dict) -> str:
    if set(values) != template_names(template, config_format) or any(not isinstance(value, str) or '\x00' in value for value in values.values()):
        raise ValueError('Provide a valid value for every template variable')
    def replace(value):
        if isinstance(value, str):
            return VARIABLE.sub(lambda match: values[match.group(1)], value)
        if isinstance(value, list):
            return [replace(item) for item in value]
        if isinstance(value, dict):
            return {key: replace(item) for key, item in value.items()}
        return value
    if config_format == 'json':
        return json.dumps(replace(json.loads(template)), ensure_ascii=False, separators=(',', ':'), allow_nan=False)
    return replace(template)


MAX_IMAGE = 3 * 1024 * 1024
MAX_PREVIEW = 1024 * 1024
MAX_CONFIG = 2048


def validate_firmware(data: dict, existing) -> dict:
    """Validate an upload and combine it with preserved existing metadata."""
    name, template = data.get('name'), data.get('template')
    if not isinstance(name, str) or not name.strip() or len(name) > 120:
        raise ValueError('Enter a name of up to 120 characters')
    if not isinstance(template, str) or len(template.encode('utf-8')) > MAX_CONFIG:
        raise ValueError('Template must be at most 2048 UTF-8 bytes')
    image = data.get('image')
    if image is None:
        if existing is None:
            raise ValueError('A firmware image is required for a new name')
        image = existing['image']
    else:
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
    description = data.get('description', existing['description'] if existing else '')
    defaults = data.get('default_values', json.loads(existing['default_values']) if existing else {})
    config_format = data.get('config_format', existing['config_format'] if existing else 'text')
    if not isinstance(description, str) or len(description) > 500:
        raise ValueError('Description must be at most 500 characters')
    names = template_names(template, config_format)
    if not isinstance(defaults, dict) or not set(defaults).issubset(names) or any(not isinstance(value, str) for value in defaults.values()):
        raise ValueError('Defaults must contain only template variables with string values')
    if len(json.dumps(defaults, ensure_ascii=False).encode('utf-8')) > MAX_CONFIG:
        raise ValueError('Default values are too large')
    last = json.loads(existing['last_values']) if existing and existing['last_values'] else None
    if last is not None:
        last = {key: value for key, value in last.items() if key in names}
    return {'name': name.strip(), 'template': template, 'image': image, 'preview': preview,
            'description': description, 'defaults': defaults, 'last': last, 'format': config_format}
