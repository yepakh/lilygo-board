"""Immutable base firmware releases and independent selection."""
import base64
import binascii
import hashlib
import re
import struct

MAX_IMAGE = 3 * 1024 * 1024
COMPATIBILITY = 'lilygo-base-v1'
CHIP = 'esp32s3'
MARKER = b'LILYGO_BASE_FW_V1'
VERSION = re.compile(r'[A-Za-z0-9][A-Za-z0-9._+\-]{0,46}\Z')


class ReleaseConflict(ValueError):
    """The version already identifies different bytes."""


def validate_image(image: bytes) -> None:
    """Check the unsigned ESP32-S3 image and its updater marker."""
    if not 24 <= len(image) <= MAX_IMAGE or image[0] != 0xE9:
        raise ValueError('Expected an ESP32-S3 updater image up to 3 MiB')
    count = image[1]
    if not 1 <= count <= 16 or struct.unpack_from('<H', image, 12)[0] != 9:
        raise ValueError('Expected an ESP32-S3 updater image')
    if image[23] not in (0, 1):
        raise ValueError('Invalid image hash flag')
    offset, checksum, marked = 24, 0xEF, False
    for index in range(count):
        if offset + 8 > len(image):
            raise ValueError('Incomplete image segment')
        _, size = struct.unpack_from('<II', image, offset)
        offset += 8
        if not size or offset + size > len(image):
            raise ValueError('Incomplete image segment')
        segment = image[offset:offset + size]
        if index == 0 and not segment.startswith(struct.pack('<I', 0xABCD5432)):
            raise ValueError('Missing ESP application descriptor')
        marked |= MARKER in segment
        for byte in segment:
            checksum ^= byte
        offset += size
    checksum_at = ((offset + 16) // 16) * 16 - 1
    if checksum_at >= len(image) or image[checksum_at] != checksum:
        raise ValueError('Invalid image checksum')
    end = checksum_at + 1
    if image[23]:
        if image[end:end + 32] != hashlib.sha256(image[:end]).digest():
            raise ValueError('Invalid image digest')
        end += 32
    if end != len(image) or not marked:
        raise ValueError('Expected a base firmware updater image')


def init_base_tables(db) -> None:
    db.execute('''CREATE TABLE IF NOT EXISTS base_releases (
        version TEXT PRIMARY KEY, image BLOB NOT NULL, sha256 TEXT NOT NULL,
        size INTEGER NOT NULL, compatibility TEXT NOT NULL, chip TEXT NOT NULL)''')
    db.execute('''CREATE TABLE IF NOT EXISTS base_selections (
        id INTEGER PRIMARY KEY AUTOINCREMENT, version TEXT NOT NULL)''')
    db.execute('''CREATE TABLE IF NOT EXISTS base_active (
        singleton INTEGER PRIMARY KEY CHECK(singleton=1), id INTEGER NOT NULL)''')


def version_label(value) -> str:
    if not isinstance(value, str) or not VERSION.fullmatch(value):
        raise ValueError('Version must be 1–47 letters, digits, dots, +, - or _')
    return value


def upload_release(db, data: dict) -> str:
    version = version_label(data.get('version'))
    encoded = data.get('image')
    if not isinstance(encoded, str):
        raise ValueError('Choose an updater binary')
    try:
        image = base64.b64decode(encoded, validate=True)
    except (ValueError, binascii.Error) as error:
        raise ValueError('Invalid base64 image') from error
    validate_image(image)
    digest = hashlib.sha256(image).hexdigest()
    db.execute('BEGIN IMMEDIATE')
    existing = db.execute('SELECT image FROM base_releases WHERE version=?', (version,)).fetchone()
    if existing:
        if existing['image'] != image:
            raise ReleaseConflict('Version already exists with different content')
    else:
        db.execute('INSERT INTO base_releases VALUES (?,?,?,?,?,?)',
                   (version, image, digest, len(image), COMPATIBILITY, CHIP))
    return version


def select_release(db, data: dict):
    version = version_label(data.get('version'))
    db.execute('BEGIN IMMEDIATE')
    if not db.execute('SELECT 1 FROM base_releases WHERE version=?', (version,)).fetchone():
        return None
    cursor = db.execute('INSERT INTO base_selections (version) VALUES (?)', (version,))
    db.execute('INSERT OR REPLACE INTO base_active VALUES (1,?)', (cursor.lastrowid,))
    return cursor.lastrowid


def release_list(db) -> list:
    return [dict(row) for row in db.execute('''SELECT version, size, sha256, compatibility, chip
        FROM base_releases ORDER BY version''')]


def selection_status(db):
    row = db.execute('''SELECT s.id, r.version, r.size, r.sha256, r.compatibility, r.chip
        FROM base_active a JOIN base_selections s ON a.id=s.id
        JOIN base_releases r ON s.version=r.version WHERE a.singleton=1''').fetchone()
    return dict(row) if row else None
