import React, { useEffect, useState } from "react";

export function BaseFirmwareUpload({ api, readFile }) {
  const [message, setMessage] = useState("");
  const [busy, setBusy] = useState(false);
  async function upload(event) {
    event.preventDefault();
    const form = event.currentTarget;
    const data = new FormData(form);
    const file = form.elements["base-binary"].files[0];
    setBusy(true);
    setMessage("");
    try {
      if (!file?.size || file.size > 3 * 1024 * 1024) throw new Error("Choose an updater binary up to 3 MiB.");
      await api("/api/base/releases", {
        version: String(data.get("base-version")).trim(), image: await readFile(file),
      });
      form.reset();
      setMessage("Base firmware uploaded.");
    } catch (error) {
      setMessage(error.message);
    } finally {
      setBusy(false);
    }
  }
  return (
    <section className="card">
      <div className="section-head"><div><span className="step">BASE FIRMWARE</span>
        <h2>Upload base release</h2><p>Versions are immutable once uploaded.</p></div></div>
      <form onSubmit={upload}>
        <label htmlFor="base-version">Base firmware version</label>
        <input id="base-version" name="base-version" required maxLength="47"
          pattern={"[A-Za-z0-9][A-Za-z0-9._+\\-]{0,46}"} placeholder="e.g. 1.2.0" />
        <label htmlFor="base-binary">Base firmware binary</label>
        <input id="base-binary" name="base-binary" type="file" accept=".bin,application/octet-stream" required />
        <p className="help">FirmwareUpdater image for ESP32-S3, up to 3 MiB.</p>
        <div className="actions"><button className="primary" disabled={busy}>Upload base firmware</button></div>
      </form>
      {message && <p role="status">{message}</p>}
    </section>
  );
}

export function BaseFirmwareSelection({ api }) {
  const [releases, setReleases] = useState([]);
  const [selection, setSelection] = useState(null);
  const [selected, setSelected] = useState("");
  const [message, setMessage] = useState("");
  const [busy, setBusy] = useState(false);
  const [loading, setLoading] = useState(true);
  useEffect(() => {
    let active = true;
    Promise.all([api("/api/base/releases"), api("/api/base/status")])
      .then(([versions, status]) => {
        if (!active) return;
        setReleases(versions);
        setSelection(status.selection);
        setSelected(status.selection?.version || versions[0]?.version || "");
      })
      .catch(error => { if (active) setMessage(error.message); })
      .finally(() => { if (active) setLoading(false); });
    return () => { active = false; };
  }, [api]);
  async function apply(clear) {
    setBusy(true);
    setMessage("");
    try {
      if (clear) {
        await api("/api/base/selection", undefined, "DELETE");
        setSelection(null);
      } else {
        const result = await api("/api/base/selection", { version: selected });
        setSelection({ id: result.id, version: selected });
      }
    } catch (error) {
      setMessage(error.message);
    } finally {
      setBusy(false);
    }
  }
  return (
    <section className="card base-selection">
      <div className="section-head"><div><span className="step">BASE FIRMWARE</span>
        <h2>Base firmware release</h2><p>Apply independently of the application deployment.</p></div></div>
      <div className="active-deployment" aria-live="polite">
        <strong>{selection ? `Selected base release: ${selection.version}` : "No base release selected."}</strong>
        <small>The running version is shown on the board.</small>
      </div>
      <label htmlFor="base-release">Base firmware release</label>
      <select id="base-release" value={selected} onChange={event => setSelected(event.target.value)} disabled={!releases.length}>
        {!releases.length && <option value="">{loading ? "Loading…" : "No releases available"}</option>}
        {releases.map(release => <option key={release.version} value={release.version}>{release.version}</option>)}
      </select>
      <div className="actions">
        <button className="primary" type="button" disabled={busy || !selected} onClick={() => apply(false)}>Apply base firmware</button>
        <button className="secondary" type="button" disabled={busy || !selection} onClick={() => apply(true)}>Clear selection</button>
      </div>
      {message && <p role="status">{message}</p>}
    </section>
  );
}
