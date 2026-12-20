import React, { useEffect, useRef, useState } from "react";
import { createRoot } from "react-dom/client";
import "./style.css";
import { BaseFirmwareSelection, BaseFirmwareUpload } from "./base-firmware.jsx";
import { DiagnosticsPage } from "./diagnostics.jsx";

async function api(path, data, method) {
  const response = await fetch(path, {
    method: method || (data === undefined ? "GET" : "POST"),
    headers: { "Content-Type": "application/json" },
    body: data === undefined ? undefined : JSON.stringify(data),
  });
  const result = await response.json();
  if (!response.ok) throw new Error(result.error || "Request failed");
  return result;
}
const names = (template) => [
  ...new Set(
    [...template.matchAll(/\{\{\s*([A-Za-z_][A-Za-z0-9_]*)\s*\}\}/g)].map(
      (match) => match[1],
    ),
  ),
];
const label = (name) =>
  name
    .replace(/_/g, " ")
    .replace(/\bid\b/gi, "ID")
    .replace(/^./, (c) => c.toUpperCase());
const readFile = (file) =>
  new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(reader.result.split(",")[1]);
    reader.onerror = () => reject(new Error("Could not read the file."));
    reader.readAsDataURL(file);
  });

function FirmwareManagement({
  items,
  selected,
  loading,
  choose,
  setEditing,
  setFormKey,
  setMessage,
  item,
  remove,
  busy,
  editing,
  formKey,
  save,
  reset,
}) {
  return (
    <div className="management">
      <section className="card manage-list">
        <div className="section-head">
          <div>
            <span className="step">LIBRARY</span>
            <h2>Saved firmware</h2>
          </div>
          <span className="count">{items.length}</span>
        </div>
        {loading ? (
          <p className="muted">Loading…</p>
        ) : items.length ? (
          <>
            <label htmlFor="library">Select firmware</label>
            <select
              id="library"
              value={selected}
              onChange={(event) => choose(event.target.value)}
            >
              {items.map((x) => (
                <option key={x.id} value={x.id}>
                  {x.name}
                </option>
              ))}
            </select>
            <div className="actions">
              <button
                className="secondary"
                type="button"
                onClick={() => {
                  setEditing(item);
                  setFormKey((k) => k + 1);
                  setMessage("");
                }}
              >
                Edit
              </button>
              <button
                className="text-button"
                type="button"
                onClick={remove}
                disabled={busy}
              >
                Delete
              </button>
            </div>
          </>
        ) : (
          <p className="muted">
            Your library is empty. Add your first firmware below.
          </p>
        )}
      </section>
      <section className="card">
        <div className="section-head">
          <div>
            <span className="step">{editing ? "UPDATE" : "NEW FIRMWARE"}</span>
            <h2>{editing ? "Edit firmware" : "Add to library"}</h2>
          </div>
        </div>
        <form key={formKey} onSubmit={save}>
          <label htmlFor="name">Name</label>
          <input
            id="name"
            name="name"
            required
            maxLength="120"
            defaultValue={editing?.name || ""}
            readOnly={!!editing}
            placeholder="e.g. Dashboard"
          />
          <label htmlFor="description">
            Description <span className="optional">Optional</span>
          </label>
          <textarea
            id="description"
            name="description"
            maxLength="500"
            defaultValue={editing?.description || ""}
            placeholder="What does this firmware show?"
          />
          <label htmlFor="binary">Firmware binary</label>
          <input
            id="binary"
            name="binary"
            type="file"
            accept=".bin,application/octet-stream"
          />
          <p className="help">
            {editing
              ? "Leave empty to keep the current binary."
              : "Select an application .bin file, up to 3 MiB."}
          </p>
          <label htmlFor="preview-file">
            Screen preview <span className="optional">Optional</span>
          </label>
          <input
            id="preview-file"
            name="preview"
            type="file"
            accept="image/png"
          />
          <p className="help">PNG image, up to 1 MiB.</p>
          <label htmlFor="config-format">Template format</label>
          <select
            id="config-format"
            name="config_format"
            defaultValue={editing?.config_format || "text"}
          >
            <option value="text">Plain text</option>
            <option value="json">JSON</option>
          </select>
          <label htmlFor="template">Configuration template</label>
          <textarea
            id="template"
            name="template"
            defaultValue={editing?.template || ""}
            placeholder={"Use {{variable_name}} for settings."}
          />
          <p className="help">
            Variables become fields when firmware is selected.
          </p>
          <label htmlFor="defaults">Default settings (JSON)</label>
          <textarea
            id="defaults"
            name="defaults"
            defaultValue={JSON.stringify(
              editing?.default_values || {},
              null,
              2,
            )}
          />
          <p className="help">
            Use template variable names as keys and text values as defaults.
          </p>
          <div className="actions">
            <button className="primary" disabled={busy}>
              Save firmware <span>↗</span>
            </button>
            {editing && (
              <button className="secondary" type="button" onClick={reset}>
                Cancel
              </button>
            )}
          </div>
        </form>
      </section>
    </div>
  );
}

function updateActive(setActive, result) {
  setActive((current) => {
    if (current.state === "ready" && current.id != null) {
      if (result.id == null || result.id < current.id) return current;
      if (result.id === current.id && current.firmware_name_source === "confirmed") return current;
    }
    return { ...result, state: "ready" };
  });
}

async function fetchActive(setActive, isCurrent) {
  try {
    const result = await api("/api/deployment/status");
    if (isCurrent()) updateActive(setActive, result);
  } catch {
    if (isCurrent()) setActive((current) =>
      current.state === "ready" ? current : { state: "error" },
    );
  }
}

function ActiveDeployment({ active, retry }) {
  let detail = "Loading…";
  if (active.state === "error") detail = "Could not load active deployment.";
  if (active.state === "ready") {
    if (active.id == null) detail = "No firmware applied.";
    else if (!active.firmware_name) detail = "Unknown firmware";
    else if (active.firmware_name_source !== "confirmed") detail = "Possible match: " + active.firmware_name;
    else detail = active.firmware_name;
  }
  return (
    <section className="active-deployment" aria-label="Active firmware" aria-live="polite">
      <span className="active-label">Active firmware</span>
      <strong>{detail}</strong>
      {active.state === "error" && (
        <button className="reset-link" type="button" onClick={retry}>Retry status</button>
      )}
      {active.state === "ready" && active.id != null && (
        <small>Deployment #{active.id} · Selected for the board. Installation is not confirmed.</small>
      )}
    </section>
  );
}

function FirmwareSelection({ items, selected, loading, choose, item, active, retry }) {
  return (
    <section className="card">
      <div className="section-head">
        <div>
          <span className="step">01 / SELECT</span>
          <h2>Choose your firmware</h2>
          <p>Pick a display from your library.</p>
        </div>
        <span className="section-icon" aria-hidden="true">
          ▤
        </span>
      </div>
      <ActiveDeployment active={active} retry={retry} />
      <label htmlFor="firmware">Firmware</label>
      <select
        id="firmware"
        value={selected}
        onChange={(event) => choose(event.target.value)}
        disabled={!items.length}
      >
        {!items.length && (
          <option value="">
            {loading ? "Loading…" : "No firmware available"}
          </option>
        )}
        {items.map((x) => (
          <option key={x.id} value={x.id}>
            {x.name}
          </option>
        ))}
      </select>
      {item?.description && (
        <p className="firmware-description">{item.description}</p>
      )}
      {item?.has_preview ? (
        <div className="preview-wrap">
          <div className="preview-caption">
            <span>DISPLAY PREVIEW</span>
            <span>960 × 540</span>
          </div>
          <img
            src={"/api/firmware/" + item.id + "/preview.png"}
            alt={"Preview of " + item.name}
          />
        </div>
      ) : (
        <div className="empty-preview">
          {item
            ? "No preview available for this firmware."
            : "Add firmware to see its preview here."}
        </div>
      )}
    </section>
  );
}

function FirmwareConfiguration({
  item,
  values,
  setValues,
  setMessage,
  apply,
  busy,
}) {
  return (
    <section className="card settings">
      <div className="section-head">
        <div>
          <span className="step">02 / CONFIGURE</span>
          <h2>Make it personal</h2>
          <p>Set the details for your display.</p>
        </div>
        <span className="section-icon" aria-hidden="true">
          ✳
        </span>
      </div>
      {item ? (
        <form onSubmit={apply}>
          {names(item.template).length ? (
            <div className="field-grid">
              {names(item.template).map((name) => (
                <div key={name}>
                  <label htmlFor={"field-" + name}>{label(name)}</label>
                  <input
                    id={"field-" + name}
                    value={values[name] || ""}
                    onChange={(event) =>
                      setValues({ ...values, [name]: event.target.value })
                    }
                    autoComplete="off"
                  />
                </div>
              ))}
            </div>
          ) : (
            <p className="muted">
              This firmware has no configuration settings.
            </p>
          )}
          {names(item.template).length > 0 && (
            <button
              className="reset-link"
              type="button"
              onClick={() => {
                setValues({ ...item.default_values });
                setMessage("Defaults restored. Apply firmware to save them.");
              }}
            >
              Reset to defaults
            </button>
          )}
          <div className="apply-row">
            <p>Ready to update your display?</p>
            <button className="primary" disabled={busy}>
              Apply firmware <span>→</span>
            </button>
          </div>
        </form>
      ) : (
        <p className="muted">Select firmware to see its settings.</p>
      )}
    </section>
  );
}

export function App() {
  const [items, setItems] = useState([]),
    [selected, setSelected] = useState(""),
    [values, setValues] = useState({});
  const [active, setActive] = useState({ state: "loading" });
  const mounted = useRef(false);
  const [message, setMessage] = useState(""),
    [busy, setBusy] = useState(false),
    [loading, setLoading] = useState(true);
  const [editing, setEditing] = useState(null),
    [formKey, setFormKey] = useState(0);
  const manage = window.location.pathname === "/manage";
  const item = items.find((entry) => String(entry.id) === selected);
  async function refresh(preferred) {
    const result = await api("/api/firmware");
    setItems(result);
    setSelected((current) =>
      result.some((x) => String(x.id) === String(preferred ?? current))
        ? String(preferred ?? current)
        : String(result[0]?.id ?? ""),
    );
  }
  useEffect(() => {
    refresh()
      .catch((error) => setMessage(error.message))
      .finally(() => setLoading(false));
  }, []);
  useEffect(() => {
    if (manage) return;
    let cancelled = false;
    mounted.current = true;
    fetchActive(setActive, () => !cancelled);
    return () => {
      cancelled = true;
      mounted.current = false;
    };
  }, [manage]);
  function retry() {
    setActive((current) => current.state === "error" ? { state: "loading" } : current);
    fetchActive(setActive, () => mounted.current);
  }
  const initializedSelection = useRef(null);
  useEffect(() => {
    if (initializedSelection.current === selected) return;
    const selectedItem = items.find((entry) => String(entry.id) === selected);
    if (selected && !selectedItem) return;
    initializedSelection.current = selected;
    setValues(
      selectedItem
        ? {
            ...selectedItem.default_values,
            ...(selectedItem.last_values || {}),
          }
        : {},
    );
  }, [selected, items]);
  function choose(id) {
    setSelected(String(id));
    setMessage("");
  }
  async function apply(event) {
    event.preventDefault();
    setBusy(true);
    setMessage("");
    try {
      const applied = Object.fromEntries(
        names(item.template).map((name) => [name, values[name] || ""]),
      );
      const deployment = await api("/api/deployment", {
        firmware_id: item.id,
        revision: item.revision,
        values: applied,
      });
      updateActive(setActive, {
        id: deployment.id, firmware_name: item.name, firmware_name_source: "confirmed",
      });
      fetchActive(setActive, () => mounted.current);
      setItems((current) =>
        current.map((entry) =>
          entry.id === item.id ? { ...entry, last_values: applied } : entry,
        ),
      );
      setMessage(item.name + " is ready for the board.");
    } catch (error) {
      setMessage(item.name + ": " + error.message);
    } finally {
      setBusy(false);
    }
  }
  function reset() {
    setEditing(null);
    setFormKey((key) => key + 1);
  }
  async function save(event) {
    event.preventDefault();
    const form = event.currentTarget;
    const data = new FormData(form);
    const binary = data.get("binary"),
      preview = data.get("preview");
    const name = String(data.get("name")).trim();
    try {
      if (!editing && !binary.size)
        throw new Error("Choose a firmware binary.");
      if (binary.size > 3 * 1024 * 1024 || preview.size > 1024 * 1024)
        throw new Error("The selected file is too large.");
      if (
        !editing &&
        items.some((x) => x.name === name) &&
        !window.confirm("Replace firmware named " + name + "?")
      )
        return;
      const defaults = JSON.parse(String(data.get("defaults") || "{}"));
      setBusy(true);
      const result = await api("/api/firmware", {
        name,
        description: String(data.get("description")),
        default_values: defaults,
        config_format: String(data.get("config_format")),
        template: String(data.get("template")),
        image: binary.size ? await readFile(binary) : null,
        preview: preview.size ? await readFile(preview) : null,
      });
      await refresh(result.id);
      reset();
      setMessage("Firmware saved.");
    } catch (error) {
      setMessage(error.message);
    } finally {
      setBusy(false);
    }
  }
  async function remove() {
    if (!item || !window.confirm("Delete " + item.name + "?")) return;
    setBusy(true);
    try {
      await api(
        "/api/firmware/" + item.id,
        { revision: item.revision },
        "DELETE",
      );
      await refresh();
      reset();
      setMessage("Firmware deleted.");
    } catch (error) {
      setMessage(error.message);
    } finally {
      setBusy(false);
    }
  }
  return (
    <div className="shell">
      <header className="top">
        <a className="brand" href="/">
          <span className="brand-mark">L</span>
          <span>
            LilyGo <b>Studio</b>
          </span>
        </a>
        {manage && (
          <a className="top-link" href="/">
            ← Back to dashboard
          </a>
        )}
      </header>
      <main>
        <div className="eyebrow">
          <span className="dot" />{" "}
          {manage ? "YOUR LIBRARY" : "YOUR E-PAPER DISPLAY"}
        </div>
        {manage && (
          <div className="intro">
            <div>
              <h1>{manage ? "Firmware library" : "Make it yours."}</h1>
              <p>
                {manage
                  ? "Add, update, and organize the firmware available for your board."
                  : "Choose what you want to see on your board, and make it your own."}
              </p>
            </div>
            <div className="intro-icon" aria-hidden="true">
              ✳
            </div>
          </div>
        )}
        {message && (
          <div className="notice" role="status">
            {message}
          </div>
        )}
        {manage ? (
          <><FirmwareManagement
            {...{
              items,
              selected,
              loading,
              choose,
              setEditing,
              setFormKey,
              setMessage,
              item,
              remove,
              busy,
              editing,
              formKey,
              save,
              reset,
            }}
          /><div className="base-management"><BaseFirmwareUpload api={api} readFile={readFile} /></div></>
        ) : (
          <div className="selection">
            <FirmwareSelection
              {...{ items, selected, loading, choose, item, active, retry }}
            />
            <FirmwareConfiguration
              {...{ item, values, setValues, setMessage, apply, busy }}
            />
            <BaseFirmwareSelection api={api} />
          </div>
        )}
      </main>
      <footer>
        <span>Made for your little corner of the world.</span>
        {!manage && (
          <a className="top-link" href="/manage">
            Manage firmware ↗
          </a>
        )}
        {!manage && <a className="top-link" href="/diagnostics">Diagnostics ↗</a>}
        <span> LILYGO STUDIO · LOCAL</span>
      </footer>
    </div>
  );
}

const root = document.getElementById("root");
if (root) createRoot(root).render(window.location.pathname === "/diagnostics" ? <DiagnosticsPage /> : <App />);
