import React, { useEffect, useRef, useState } from "react";

const types = ["boot", "updater_select", "download_start", "download_end", "verify_start",
  "verify_end", "trial_start", "confirm", "rollback", "handoff", "app_start", "app_ready",
  "display_start", "display_end", "wifi_start", "wifi_end", "clock_start", "clock_end", "stage",
  "transit_start", "transit_end", "weather_start", "weather_end", "clock_manager_end", "clock_rtc", "clock_ntp_end"];
const apps = ["updater", "dashboard", "bus_scheduler", "other"];
const label = (value) => value.replaceAll("_", " ");
const date = (value) => value == null ? "Unknown" : new Date(value).toLocaleString();
const duration = (metric) => metric?.average == null ? "Unknown" :
  metric.average + " ms · " + metric.count + " samples";

async function request(path, method = "GET") {
  const response = await fetch(path, { method });
  if (!response.ok) throw new Error("Could not load diagnostics.");
  return response.json();
}

export function DiagnosticsPage() {
  const [boards, setBoards] = useState([]);
  const [board, setBoard] = useState("");
  const [type, setType] = useState("");
  const [app, setApp] = useState("");
  const [revision, setRevision] = useState(0);
  const [data, setData] = useState(null);
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  const [older, setOlder] = useState(null);
  const generation = useRef(0);

  useEffect(() => {
    let active = true;
    request("/api/diagnostics/boards").then((items) => {
      if (!active) return;
      setBoards(items);
      setBoard((current) => items.some((item) => item.board === current) ? current : items[0]?.board || "");
    }).catch((e) => { if (active) setError(e.message); });
    return () => { active = false; };
  }, [revision]);

  useEffect(() => {
    let active = true;
    ++generation.current;
    setData(null);
    setOlder(null);
    setError("");
    setBusy(false);
    if (!board) return () => { active = false; ++generation.current; };
    const query = new URLSearchParams();
    if (type) query.set("type", type);
    if (app) query.set("app", app);
    request("/api/diagnostics/boards/" + board + "?" + query).then((result) => {
      if (active) { setData(result); setOlder(result.next_before); }
    }).catch((e) => { if (active) setError(e.message); });
    return () => { active = false; ++generation.current; };
  }, [board, type, app, revision]);

  async function loadOlder() {
    if (!older || busy) return;
    const requestGeneration = generation.current;
    setBusy(true);
    const query = new URLSearchParams({ before: String(older) });
    if (type) query.set("type", type);
    if (app) query.set("app", app);
    try {
      const result = await request("/api/diagnostics/boards/" + board + "?" + query);
      if (requestGeneration !== generation.current) return;
      setData((current) => current && ({ ...current, events: [...current.events, ...result.events] }));
      setOlder(result.next_before);
    } catch (e) { if (requestGeneration === generation.current) setError(e.message); }
    finally { if (requestGeneration === generation.current) setBusy(false); }
  }
  async function clear() {
    if (!board || !window.confirm("Clear diagnostic history for " + board + "?")) return;
    setBusy(true);
    try {
      await request("/api/diagnostics/boards/" + board, "DELETE");
      setBoard(""); setData(null); setRevision((n) => n + 1);
    } catch (e) { setError(e.message); }
    finally { setBusy(false); }
  }
  const summary = data?.summary;
  return <div className="shell">
    <header className="top">
      <a className="brand" href="/"><span className="brand-mark">L</span><span>LilyGo <b>Studio</b></span></a>
      <a className="top-link" href="/">← Back to dashboard</a>
    </header>
    <main className="diagnostics">
      <div className="eyebrow"><span className="dot"/> BOARD HISTORY</div>
      <div className="intro"><div><h1>Diagnostics</h1>
        <p>Inspect received board events and startup timings.</p></div></div>
      <section className="card">
        <label htmlFor="board">Board</label>
        <select id="board" value={board} onChange={(e) => setBoard(e.target.value)} disabled={!boards.length || busy}>
          {!boards.length && <option value="">No boards received</option>}
          {boards.map((item) => <option key={item.board} value={item.board}>{item.board}</option>)}
        </select>
        <div className="actions">
          <button className="secondary" onClick={() => setRevision((n) => n + 1)} disabled={busy}>Refresh</button>
          <button className="text-button" onClick={clear} disabled={!board || busy}>Clear board history</button>
        </div>
        {error && <p role="alert">{error}</p>}
        {!board && <p>No diagnostic events have been received.</p>}
        {board && boards.find((item) => item.board === board) &&
          <p>Last received {date(boards.find((item) => item.board === board).latest_received)}. Online status is unknown.</p>}
      </section>
      {summary && <section className="card">
        <h2>Retained history</h2>
        <p>{data.range.count} events · {date(data.range.first)} – {date(data.range.last)}</p>
        <dl className="diagnostic-stats">
          {["startup_ms", "download_ms", "verification_ms", "trial_ms", "transit_ms", "weather_ms"].filter((key) => summary[key]).map((key) =>
            <div key={key}><dt>{label(key.replace("_ms", ""))}</dt><dd>{duration(summary[key])}</dd></div>)}
          <div><dt>Wi-Fi</dt><dd>{summary.wifi_success} successes · {summary.wifi_failure} failures</dd></div>
          <div><dt>Clock sync</dt><dd>{summary.clock_success} successes · {summary.clock_failure} failures</dd></div>
          {summary.clock_sources && <div><dt>Clock sources</dt><dd>
            {summary.clock_sources.manager} manager · {summary.clock_sources.rtc} RTC · {summary.clock_sources.ntp} NTP · {summary.clock_sources.unavailable} unavailable
          </dd></div>}
          <div><dt>Errors</dt><dd>{summary.errors}</dd></div>
          <div><dt>Rollbacks</dt><dd>{summary.rollbacks}</dd></div>
          <div><dt>Reported queue losses</dt><dd>{summary.lost}</dd></div>
        </dl>
      </section>}
      {data && <section className="card">
        <h2>Recent errors</h2>
        {!data.recent_errors?.length ? <p>No errors in retained history.</p> :
          <ul className="diagnostic-events">{data.recent_errors.map((event) =>
            <li key={event.id}><strong>{label(event.type)}</strong> · {label(event.app)} · {event.code}
              <small>Received {date(event.received)}</small></li>)}</ul>}
      </section>}
      {board && <section className="card">
        <h2>Event timeline</h2>
        <div className="field-grid">
          <div><label htmlFor="event-type">Event type</label>
            <select id="event-type" value={type} onChange={(e) => setType(e.target.value)}>
              <option value="">All events</option>{types.map((t) => <option key={t} value={t}>{label(t)}</option>)}
            </select></div>
          <div><label htmlFor="event-app">Application</label>
            <select id="event-app" value={app} onChange={(e) => setApp(e.target.value)}>
              <option value="">All applications</option>{apps.map((a) => <option key={a} value={a}>{label(a)}</option>)}
            </select></div>
        </div>
        {!data && <p>Loading events…</p>}
        {data && !data.events.length && <p>No matching events.</p>}
        <ul className="diagnostic-events">{data?.events.map((event) =>
          <li key={event.id}><strong>{label(event.type)}</strong> · {label(event.app)} · {event.outcome}
            <small>{event.elapsed_ms == null ? "Elapsed unknown" : event.elapsed_ms + " ms since boot"} ·
              session {event.session.slice(0, 8)} · received {date(event.received)}</small>
            <small>Base {event.base_version || "unknown"} · App {event.app_version || "unknown"}
              {event.code !== "none" && " · " + event.code}
              {event.type === "boot" && " · " + event.reset + ", wake " + event.wake}</small>
          </li>)}</ul>
        {older && <button className="secondary" disabled={busy} onClick={loadOlder}>Load older events</button>}
      </section>}
    </main>
  </div>;
}
