"""Firmware persistence and deployment transactions."""
import json
import time
import uuid

from configuration import MAX_CONFIG, render_config, validate_firmware


class StaleFirmwareError(Exception):
    """The selected firmware changed after it was loaded."""


def save_firmware(db, data: dict) -> int:
    db.execute('BEGIN IMMEDIATE')
    name = data.get('name')
    existing = None
    if isinstance(name, str):
        existing = db.execute(
            'SELECT id, image, description, default_values, last_values, config_format, '
            'entry_key, image_uploaded_at '
            'FROM firmware WHERE name=?', (name.strip(),)
        ).fetchone()
    firmware = validate_firmware(data, existing)
    entry_key = existing['entry_key'] if existing else uuid.uuid4().hex
    uploaded_at = existing['image_uploaded_at'] if existing else 0
    if data.get('image') is not None:
        # The persisted high-water mark survives clock changes and deletions.
        previous = db.execute('SELECT last_timestamp FROM upload_clock WHERE singleton=1').fetchone()[0]
        uploaded_at = max(time.time_ns() // 1_000_000, previous + 1)
        db.execute('UPDATE upload_clock SET last_timestamp=? WHERE singleton=1', (uploaded_at,))
    db.execute(
        """INSERT INTO firmware
           (name, image, template, preview, description, default_values, last_values, revision, config_format, entry_key, image_uploaded_at)
           VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
           ON CONFLICT(name) DO UPDATE SET
             image=excluded.image, template=excluded.template,
             preview=COALESCE(excluded.preview, firmware.preview),
             description=excluded.description, default_values=excluded.default_values,
             last_values=excluded.last_values, revision=excluded.revision,
             config_format=excluded.config_format, image_uploaded_at=excluded.image_uploaded_at""",
        (firmware['name'], firmware['image'], firmware['template'], firmware['preview'],
         firmware['description'], json.dumps(firmware['defaults'], ensure_ascii=False),
         json.dumps(firmware['last'], ensure_ascii=False) if firmware['last'] is not None else None,
         uuid.uuid4().hex, firmware['format'], entry_key, uploaded_at)
    )
    if existing and data.get('image') is not None:
        active = db.execute(
            'SELECT d.config FROM deployments d JOIN active a ON a.id=d.id WHERE d.entry_key=?',
            (entry_key,)
        ).fetchone()
        if active:
            _activate(db, firmware['image'], active['config'], firmware['name'],
                      entry_key, uploaded_at)
    return db.execute('SELECT id FROM firmware WHERE name=?', (firmware['name'],)).fetchone()['id']


def _activate(db, image: bytes, config: str, name: str, entry_key: str,
              uploaded_at: int) -> int:
    """Create an immutable snapshot and switch the active pointer atomically."""
    cursor = db.execute(
        'INSERT INTO deployments (image,config,firmware_name,firmware_name_source,entry_key,image_uploaded_at) '
        'VALUES (?,?,?,?,?,?)',
        (image, config, name, 'confirmed', entry_key, uploaded_at)
    )
    db.execute('DELETE FROM active')
    db.execute('INSERT INTO active (id) VALUES (?)', (cursor.lastrowid,))
    return cursor.lastrowid



def create_deployment(db, data: dict) -> int:
    db.execute('BEGIN IMMEDIATE')
    firmware_id, values = data.get('firmware_id'), data.get('values')
    if type(firmware_id) is not int or not isinstance(values, dict):
        raise ValueError('Select firmware and enter its variables')
    row = db.execute('SELECT name, image, template, revision, config_format, entry_key, image_uploaded_at FROM firmware WHERE id=?', (firmware_id,)).fetchone()
    if row is None or not isinstance(data.get('revision'), str) or data['revision'] != row['revision']:
        raise StaleFirmwareError('Firmware changed or was removed; refresh and try again')
    config = render_config(row['template'], row['config_format'], values)
    if '\x00' in config:
        raise ValueError('Configuration cannot contain NUL characters')
    if len(config.encode('utf-8')) > MAX_CONFIG:
        raise ValueError('Rendered configuration exceeds 2048 UTF-8 bytes')
    deployment_id = _activate(db, row['image'], config, row['name'], row['entry_key'], row['image_uploaded_at'])
    db.execute('UPDATE firmware SET last_values=? WHERE id=?', (json.dumps(values, ensure_ascii=False), firmware_id))
    return deployment_id
