"""Firmware persistence and deployment transactions."""
import json
import uuid

from configuration import MAX_CONFIG, render_config, validate_firmware


class StaleFirmwareError(Exception):
    """The selected firmware changed after it was loaded."""


def save_firmware(db, data: dict) -> int:
    name = data.get('name')
    existing = None
    if isinstance(name, str):
        existing = db.execute(
            'SELECT image, description, default_values, last_values, config_format '
            'FROM firmware WHERE name=?', (name.strip(),)
        ).fetchone()
    firmware = validate_firmware(data, existing)
    db.execute(
        """INSERT INTO firmware
           (name, image, template, preview, description, default_values, last_values, revision, config_format)
           VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
           ON CONFLICT(name) DO UPDATE SET
             image=excluded.image, template=excluded.template,
             preview=COALESCE(excluded.preview, firmware.preview),
             description=excluded.description, default_values=excluded.default_values,
             last_values=excluded.last_values, revision=excluded.revision,
             config_format=excluded.config_format""",
        (firmware['name'], firmware['image'], firmware['template'], firmware['preview'],
         firmware['description'], json.dumps(firmware['defaults'], ensure_ascii=False),
         json.dumps(firmware['last'], ensure_ascii=False) if firmware['last'] is not None else None,
         uuid.uuid4().hex, firmware['format'])
    )
    return db.execute('SELECT id FROM firmware WHERE name=?', (firmware['name'],)).fetchone()['id']



def create_deployment(db, data: dict) -> int:
    db.execute('BEGIN IMMEDIATE')
    firmware_id, values = data.get('firmware_id'), data.get('values')
    if type(firmware_id) is not int or not isinstance(values, dict):
        raise ValueError('Select firmware and enter its variables')
    row = db.execute('SELECT name, image, template, revision, config_format FROM firmware WHERE id=?', (firmware_id,)).fetchone()
    if row is None or not isinstance(data.get('revision'), str) or data['revision'] != row['revision']:
        raise StaleFirmwareError('Firmware changed or was removed; refresh and try again')
    config = render_config(row['template'], row['config_format'], values)
    if '\x00' in config:
        raise ValueError('Configuration cannot contain NUL characters')
    if len(config.encode('utf-8')) > MAX_CONFIG:
        raise ValueError('Rendered configuration exceeds 2048 UTF-8 bytes')
    cursor = db.execute('INSERT INTO deployments (image,config,firmware_name,firmware_name_source) VALUES (?,?,?,?)',
                        (row['image'], config, row['name'], 'confirmed'))
    db.execute('UPDATE firmware SET last_values=? WHERE id=?', (json.dumps(values, ensure_ascii=False), firmware_id))
    db.execute('DELETE FROM active')
    db.execute('INSERT INTO active (id) VALUES (?)', (cursor.lastrowid,))
    return cursor.lastrowid
