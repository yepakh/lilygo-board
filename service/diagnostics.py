"""Bounded, allowlisted board diagnostics. All writes use the caller's transaction."""
import json
import re
import time

BOARD = re.compile(r'[0-9A-F]{12}\Z')
SESSION = re.compile(r'[0-9a-f]{32}\Z')
VERSION = re.compile(r'[A-Za-z0-9][A-Za-z0-9._+\-]{0,46}\Z')
APPS = {'updater', 'dashboard', 'bus_scheduler', 'other'}
TYPES = {
    'boot', 'updater_select', 'download_start', 'download_end',
    'verify_start', 'verify_end', 'trial_start', 'confirm', 'rollback',
    'handoff', 'app_start', 'app_ready', 'display_start', 'display_end',
    'wifi_start', 'wifi_end', 'clock_start', 'clock_end', 'stage',
    'transit_start', 'transit_end', 'weather_start', 'weather_end',
    'clock_manager_end', 'clock_rtc', 'clock_ntp_end',
}
OUTCOMES = {'none', 'ok', 'error'}
CODES = {'none', 'timeout', 'network', 'storage', 'invalid', 'verification',
         'http', 'unavailable', 'other'}
FIELDS = {'session', 'seq', 'app', 'type', 'elapsed_ms', 'outcome', 'code',
          'base_version', 'app_version', 'wall_time', 'lost', 'reset', 'wake'}
RESETS = {'unknown', 'power_on', 'software', 'deep_sleep', 'brownout', 'watchdog', 'panic'}
WAKES = {'none', 'button', 'timer', 'other'}
RETENTION = 10_000
MAX_BATCH = 12


def init(db):
    db.execute("""CREATE TABLE IF NOT EXISTS diagnostic_events (
        id INTEGER PRIMARY KEY AUTOINCREMENT, board TEXT NOT NULL,
        session TEXT NOT NULL, seq INTEGER NOT NULL, received INTEGER NOT NULL,
        payload TEXT NOT NULL, UNIQUE(board, session, seq))""")
    db.execute("CREATE INDEX IF NOT EXISTS diagnostic_board_id ON diagnostic_events(board, id)")
    # A high-water mark prevents old retries from reappearing after retention.
    # Board senders deliver each session in sequence order.
    db.execute("""CREATE TABLE IF NOT EXISTS diagnostic_sessions (
        board TEXT NOT NULL, session TEXT NOT NULL, high_seq INTEGER NOT NULL,
        PRIMARY KEY(board, session))""")


def board_id(value):
    if not isinstance(value, str) or not BOARD.fullmatch(value):
        raise ValueError('Invalid board identity')
    return value


def integer(value, low, high):
    return type(value) is int and low <= value <= high


def validate(event):
    if not isinstance(event, dict) or set(event) != FIELDS:
        raise ValueError('Invalid diagnostic fields')
    if (not isinstance(event['session'], str) or not SESSION.fullmatch(event['session'])
            or not integer(event['seq'], 0, 0xffffffff)
            or not integer(event['elapsed_ms'], 0, 0xffffffff)
            or not integer(event['lost'], 0, 0xffffffff)):
        raise ValueError('Invalid diagnostic identity or timing')
    for field, allowed in [('app', APPS), ('type', TYPES), ('outcome', OUTCOMES), ('code', CODES),
                           ('reset', RESETS), ('wake', WAKES)]:
        if not isinstance(event[field], str) or event[field] not in allowed:
            raise ValueError('Invalid diagnostic category')
    for field in ('base_version', 'app_version'):
        value = event[field]
        if value is not None and (not isinstance(value, str) or not VERSION.fullmatch(value)):
            raise ValueError('Invalid diagnostic version')
    if event['wall_time'] is not None and not integer(event['wall_time'], 1700000000, 4102444800):
        raise ValueError('Invalid diagnostic wall time')
    return json.dumps(event, sort_keys=True, separators=(',', ':'))


def ingest(db, body):
    if not isinstance(body, dict) or set(body) != {'board', 'events'}:
        raise ValueError('Invalid diagnostic batch')
    board = board_id(body['board'])
    events = body['events']
    if not isinstance(events, list) or not 1 <= len(events) <= MAX_BATCH:
        raise ValueError('Invalid diagnostic batch size')
    encoded = [(event, validate(event)) for event in events]
    db.execute('BEGIN IMMEDIATE')
    inserted = 0
    for event, payload in encoded:
        session, seq = event['session'], event['seq']
        previous = db.execute(
            'SELECT payload FROM diagnostic_events WHERE board=? AND session=? AND seq=?',
            (board, session, seq)).fetchone()
        if previous:
            if previous[0] != payload:
                raise ValueError('Conflicting diagnostic identity')
            continue
        high = db.execute('SELECT high_seq FROM diagnostic_sessions WHERE board=? AND session=?',
                          (board, session)).fetchone()
        if high and seq <= high[0]:
            continue
        db.execute('INSERT INTO diagnostic_events(board, session, seq, received, payload) VALUES(?,?,?,?,?)',
                   (board, session, seq, int(time.time() * 1000), payload))
        db.execute("""INSERT INTO diagnostic_sessions VALUES(?,?,?)
                      ON CONFLICT(board,session) DO UPDATE SET high_seq=excluded.high_seq""",
                   (board, session, seq))
        inserted += 1
    db.execute("""DELETE FROM diagnostic_events WHERE board=? AND id NOT IN
                  (SELECT id FROM diagnostic_events WHERE board=? ORDER BY id DESC LIMIT ?)""",
               (board, board, RETENTION))
    return {'accepted': len(events), 'inserted': inserted}


def boards(db):
    return [dict(row) for row in db.execute(
        """SELECT board, MAX(received) AS latest_received, COUNT(*) AS count
           FROM diagnostic_events GROUP BY board ORDER BY latest_received DESC""")]


def clear(db, board):
    board_id(board)
    db.execute('DELETE FROM diagnostic_events WHERE board=?', (board,))
    # Keep sequence watermarks so an in-flight retry cannot restore cleared events.


def display_event(event):
    # Daily uses legacy Stage records in NVS and on the wire so an older
    # updater can safely send them after a reset. Decode only that app version.
    if event['app'] != 'other' or event['app_version'] not in ('daily-1.2', 'daily-1.3', 'daily-1.4'):
        return event
    if event['type'] != 'stage':
        return event
    if event['app_version'] == 'daily-1.4' and (event['outcome'], event['code']) == ('none', 'verification'):
        return {**event, 'type': 'weather_start', 'code': 'none'}
    if event['app_version'] in ('daily-1.3', 'daily-1.4') and event['outcome'] == 'none':
        starts = {
            'none': ('manager', 'parallel'), 'storage': ('rtc', 'parallel'), 'timeout': ('ntp', 'parallel'),
            'other': ('manager', 'sequential'), 'network': ('rtc', 'sequential'), 'http': ('ntp', 'sequential'),
        }
        source = starts.get(event['code'])
        if source:
            return {**event, 'type': 'transit_start', 'code': 'none',
                    'clock_source': source[0], 'fetch_mode': source[1]}
    markers = {
        ('none', 'none'): ('transit_start', 'none'),
        ('none', 'other'): ('weather_start', 'none'),
        ('ok', 'network'): ('transit_end', 'none'),
        ('error', 'network'): ('transit_end', 'network'),
        ('ok', 'http'): ('weather_end', 'none'),
        ('error', 'http'): ('weather_end', 'network'),
        ('ok', 'invalid'): ('clock_manager_end', 'none'),
        ('error', 'invalid'): ('clock_manager_end', 'unavailable'),
        ('ok', 'storage'): ('clock_rtc', 'none'),
        ('ok', 'timeout'): ('clock_ntp_end', 'none'),
        ('error', 'timeout'): ('clock_ntp_end', 'timeout'),
    }
    decoded = markers.get((event['outcome'], event['code']))
    if not decoded:
        return event
    return {**event, 'type': decoded[0], 'code': decoded[1]}


def summary(rows):
    rows = [display_event(event) for event in rows]
    durations = {name: [] for name in ('startup_ms', 'download_ms', 'verification_ms', 'trial_ms',
                                       'transit_ms', 'weather_ms')}
    counts = dict.fromkeys(('wifi_success', 'wifi_failure', 'clock_success', 'clock_failure',
                            'errors', 'rollbacks'), 0)
    starts = {}
    daily_modes = {}
    sources = dict.fromkeys(('manager', 'rtc', 'ntp', 'unavailable'), 0)
    pairs = {'download_end': ('download_start', 'download_ms'),
             'verify_end': ('verify_start', 'verification_ms'),
             'confirm': ('trial_start', 'trial_ms'),
             'transit_end': ('transit_start', 'transit_ms'),
             'weather_end': ('weather_start', 'weather_ms')}
    for event in rows:
        kind, elapsed = event['type'], event['elapsed_ms']
        key = (event['session'], event['app'])
        # Daily 1.2 shares boundaries. Daily 1.3 records independent starts.
        # All timestamps remain milliseconds since boot.
        daily = event['app'] == 'other' and event['app_version'] == 'daily-1.2'
        if daily and event['outcome'] == 'ok' and kind in ('clock_manager_end', 'clock_rtc', 'clock_ntp_end'):
            starts[key + ('transit_start',)] = elapsed
        if daily and kind == 'transit_end':
            starts[key + ('weather_start',)] = elapsed
        if kind == 'transit_start' and event.get('fetch_mode'):
            daily_modes[key] = event['fetch_mode']
            if event['fetch_mode'] == 'parallel':
                starts[key + ('weather_start',)] = elapsed
            sources[event['clock_source']] += 1
        if kind == 'transit_end' and daily_modes.get(key) == 'sequential':
            starts[key + ('weather_start',)] = elapsed
        if kind == 'app_ready' and event['outcome'] == 'ok':
            durations['startup_ms'].append(elapsed)
        if kind in ('download_start', 'verify_start', 'trial_start', 'transit_start', 'weather_start'):
            starts[key + (kind,)] = elapsed
        if kind in pairs:
            start_kind, metric = pairs[kind]
            start = starts.pop(key + (start_kind,), None)
            if start is not None and elapsed >= start:
                durations[metric].append(elapsed - start)
        if kind in ('wifi_end', 'clock_end') and event['outcome'] in ('ok', 'error'):
            counts[kind.split('_')[0] + ('_success' if event['outcome'] == 'ok' else '_failure')] += 1
        if kind == 'clock_manager_end' and event['outcome'] == 'ok':
            sources['manager'] += 1
        elif kind == 'clock_rtc' and event['outcome'] == 'ok':
            sources['rtc'] += 1
        elif kind == 'clock_ntp_end':
            if event['outcome'] == 'ok':
                sources['ntp'] += 1
            elif event['outcome'] == 'error':
                sources['unavailable'] += 1
        counts['errors'] += event['outcome'] == 'error'
        counts['rollbacks'] += kind == 'rollback'
    return {**counts, 'clock_sources': sources, 'lost': max((event['lost'] for event in rows), default=0),
            **{key: {'count': len(values),
                               'average': round(sum(values) / len(values)) if values else None}
                         for key, values in durations.items()}}


def timeline(db, board, kind=None, app=None, before=None, limit=100):
    board_id(board)
    if kind is not None and kind not in TYPES or app is not None and app not in APPS:
        raise ValueError('Invalid diagnostic filter')
    if not integer(limit, 1, 200) or before is not None and not integer(before, 1, 2**63 - 1):
        raise ValueError('Invalid diagnostic pagination')
    all_rows = db.execute('SELECT payload, received, id FROM diagnostic_events WHERE board=? ORDER BY id',
                          (board,)).fetchall()
    events = [display_event(json.loads(row[0])) for row in all_rows]
    recent_errors = [{'id': row[2], 'received': row[1], **event}
                     for row, event in zip(reversed(all_rows), reversed(events))
                     if event['outcome'] == 'error']
    clauses, params = ['board=?'], [board]
    if before is not None:
        clauses.append('id<?')
        params.append(before)
    # Filter before pagination, including events older than the current page.
    rows = db.execute('SELECT id, received, payload FROM diagnostic_events WHERE ' +
                      ' AND '.join(clauses) + ' ORDER BY id DESC', params)
    selected = []
    for ident, received, payload in rows:
        event = display_event(json.loads(payload))
        if (kind is None or event['type'] == kind) and (app is None or event['app'] == app):
            selected.append({'id': ident, 'received': received, **event})
            if len(selected) > limit:
                break
    more = len(selected) > limit
    selected = selected[:limit]
    return {'events': selected, 'next_before': selected[-1]['id'] if more else None,
            'recent_errors': recent_errors[:10],
            'summary': summary(events),
            'range': {'first': min((r[1] for r in all_rows), default=None),
                      'last': max((r[1] for r in all_rows), default=None),
                      'count': len(all_rows)}}
