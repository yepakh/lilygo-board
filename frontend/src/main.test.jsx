// @vitest-environment jsdom
import React from "react";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { act, cleanup, render, screen, waitFor } from "@testing-library/react";
import userEvent from "@testing-library/user-event";
import { App } from "./main.jsx";

vi.mock("./base-firmware.jsx", () => ({
  BaseFirmwareSelection: () => null,
  BaseFirmwareUpload: () => null,
}));

const entries = [
  {
    id: 1,
    revision: "revision-1",
    name: "Dashboard",
    description: "Live departures",
    template: "stop={{stop}}",
    default_values: { stop: "default" },
    last_values: { stop: "previous" },
    has_preview: 1,
  },
  {
    id: 2,
    revision: "revision-2",
    name: "Other",
    description: "Another display",
    template: "city={{city}}",
    default_values: { city: "Dresden" },
    last_values: null,
    has_preview: 0,
  },
];

beforeEach(() => {
  window.history.pushState({}, "", "/");
  vi.stubGlobal(
    "fetch",
    vi.fn(async (url, options) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (url === "/api/deployment/status")
        return { ok: true, json: async () => ({ id: 5, firmware_name: "Other", firmware_name_source: "confirmed" }) };
      if (url === "/api/deployment" && options.method === "POST")
        return { ok: true, json: async () => ({ id: 7 }) };
      throw new Error("Unexpected request: " + url);
    }),
  );
});
afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe("firmware selection", () => {
  it("shows the active deployment independently of the selected firmware", async () => {
    const user = userEvent.setup();
    render(<App />);
    const active = await screen.findByRole("region", { name: "Active firmware" });
    await waitFor(() => expect(active.textContent).toContain("Other"));
    await screen.findByDisplayValue("previous");
    await user.selectOptions(screen.getByLabelText("Firmware"), "2");
    await user.selectOptions(screen.getByLabelText("Firmware"), "1");
    expect(active.textContent).toContain("Other");
  });

  it.each([
    [{ id: null, firmware_name: null }, "No firmware applied."],
    [{ id: 4, firmware_name: null }, "Unknown firmware"],
  ])("shows the appropriate state for %s", async (status, expected) => {
    fetch.mockImplementation(async (url) =>
      ({ ok: true, json: async () => url === "/api/firmware" ? structuredClone(entries) : status }),
    );
    render(<App />);
    const active = await screen.findByRole("region", { name: "Active firmware" });
    await waitFor(() => expect(active.textContent).toContain(expected));
  });

  it("labels a legacy image match as a possible match", async () => {
    fetch.mockImplementation(async (url) => ({
      ok: true,
      json: async () => url === "/api/firmware" ? structuredClone(entries) :
        { id: 4, firmware_name: "Alias", firmware_name_source: "inferred" },
    }));
    render(<App />);
    await screen.findByText("Possible match: Alias");
  });

  it("retries status loading without losing the current draft", async () => {
    let attempts = 0;
    fetch.mockImplementation(async (url) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (url === "/api/deployment/status" && ++attempts > 1)
        return { ok: true, json: async () => ({ id: 8, firmware_name: "Other", firmware_name_source: "confirmed" }) };
      return { ok: false, json: async () => ({ error: "Unavailable" }) };
    });
    const user = userEvent.setup();
    render(<App />);
    await screen.findByText("Could not load active deployment.");
    await screen.findByDisplayValue("previous");
    await user.clear(screen.getByLabelText("Stop"));
    await user.type(screen.getByLabelText("Stop"), "Draft");
    await user.click(screen.getByRole("button", { name: /Retry/ }));
    const active = screen.getByRole("region", { name: "Active firmware" });
    await waitFor(() => expect(active.textContent).toContain("Other"));
    expect(screen.getByLabelText("Stop").value).toBe("Draft");
  });

  it.each([
    [8, "before", "Other"],
    [8, "after", "Other"],
    [5, "after", "Dashboard"],
  ])("keeps the greatest deployment ID when status %s arrives %s apply", async (id, order, expected) => {
    let finishStatus, finishApply;
    const status = new Promise((resolve) => { finishStatus = resolve; });
    const apply = new Promise((resolve) => { finishApply = resolve; });
    fetch.mockImplementation(async (url) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (url === "/api/deployment/status") return status;
      if (url === "/api/deployment") return apply;
      throw new Error("Unexpected request");
    });
    const user = userEvent.setup();
    render(<App />);
    await screen.findByDisplayValue("previous");
    await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
    await user.selectOptions(screen.getByLabelText("Firmware"), "2");
    await user.clear(screen.getByLabelText("City"));
    await user.type(screen.getByLabelText("City"), "Draft");
    const statusResponse = { ok: true, json: async () => ({
      id, firmware_name: "Other", firmware_name_source: "confirmed",
    }) };
    const applyResponse = { ok: true, json: async () => ({ id: 7 }) };
    await act(async () => {
      if (order === "before") { finishStatus(statusResponse); finishApply(applyResponse); }
      else { finishApply(applyResponse); finishStatus(statusResponse); }
    });
    const active = screen.getByRole("region", { name: "Active firmware" });
    await waitFor(() => expect(active.textContent).toContain(expected));
    expect(screen.getByLabelText("City").value).toBe("Draft");
  });

  it("shows a status error without treating it as no firmware", async () => {
    fetch.mockImplementation(async (url) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      return { ok: false, json: async () => ({ error: "Unavailable" }) };
    });
    render(<App />);
    await screen.findByText("Could not load active deployment.");
  });

  it("keeps the confirmed deployment when a refresh fails", async () => {
    let reads = 0;
    fetch.mockImplementation(async (url) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (url === "/api/deployment")
        return { ok: true, json: async () => ({ id: 7 }) };
      if (url === "/api/deployment/status" && ++reads === 1)
        return { ok: true, json: async () => ({ id: 5, firmware_name: "Other", firmware_name_source: "confirmed" }) };
      return { ok: false, json: async () => ({ error: "Unavailable" }) };
    });
    const user = userEvent.setup();
    render(<App />);
    await screen.findByText("Other", { selector: "strong" });
    await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
    await screen.findByText("Dashboard", { selector: "strong" });
    await waitFor(() => expect(reads).toBe(2));
    expect(screen.getByRole("region", { name: "Active firmware" }).textContent).toContain("Dashboard");
    expect(screen.queryByRole("button", { name: /Retry status/ })).toBeNull();
  });

  it("keeps a successful apply when the initial status arrives late", async () => {
    let finishStatus;
    fetch.mockImplementation(async (url) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (url === "/api/deployment/status")
        return new Promise((resolve) => { finishStatus = resolve; });
      if (url === "/api/deployment")
        return { ok: true, json: async () => ({ id: 7 }) };
      throw new Error("Unexpected request");
    });
    const user = userEvent.setup();
    render(<App />);
    await screen.findByDisplayValue("previous");
    await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
    const active = screen.getByRole("region", { name: "Active firmware" });
    await waitFor(() => expect(active.textContent).toContain("Dashboard"));
    await act(async () => finishStatus({
      ok: true, json: async () => ({ id: 5, firmware_name: "Other", firmware_name_source: "confirmed" }),
    }));
    expect(active.textContent).toContain("Dashboard");
    expect(active.textContent).not.toContain("Other");
  });

  it("restores last values, switches defaults, resets, and applies the chosen values", async () => {
    const user = userEvent.setup();
    render(<App />);
    expect(await screen.findByDisplayValue("previous")).toBeTruthy();
    expect(screen.getByText("Live departures")).toBeTruthy();
    expect(
      screen.getByAltText("Preview of Dashboard").getAttribute("src"),
    ).toBe("/api/firmware/1/preview.png");
    await user.click(screen.getByRole("button", { name: "Reset to defaults" }));
    expect(screen.getByLabelText("Stop").value).toBe("default");
    await user.selectOptions(screen.getByLabelText("Firmware"), "2");
    expect(screen.getByLabelText("City").value).toBe("Dresden");
    expect(
      screen.getByText("No preview available for this firmware."),
    ).toBeTruthy();
    await user.clear(screen.getByLabelText("City"));
    await user.type(screen.getByLabelText("City"), "Leipzig");
    await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
    await screen.findByText("Other is ready for the board.");
    const call = fetch.mock.calls.find(([url]) => url === "/api/deployment");
    expect(JSON.parse(call[1].body)).toEqual({
      firmware_id: 2,
      revision: "revision-2",
      values: { city: "Leipzig" },
    });
    await user.selectOptions(screen.getByLabelText("Firmware"), "1");
    expect(screen.getByLabelText("Stop").value).toBe("previous");
    await user.selectOptions(screen.getByLabelText("Firmware"), "2");
    expect(screen.getByLabelText("City").value).toBe("Leipzig");
  });

  it("keeps edits on another firmware while an apply completes", async () => {
    let complete;
    fetch.mockImplementation(async (url) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (url === "/api/deployment/status")
        return { ok: true, json: async () => ({ id: 5, firmware_name: "Other", firmware_name_source: "confirmed" }) };
      return new Promise((resolve) => { complete = resolve; });
    });
    const user = userEvent.setup();
    render(<App />);
    await screen.findByDisplayValue("previous");
    await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
    await user.selectOptions(screen.getByLabelText("Firmware"), "2");
    await user.clear(screen.getByLabelText("City"));
    await user.type(screen.getByLabelText("City"), "Unfinished");
    complete({ ok: true, json: async () => ({ id: 9 }) });
    await waitFor(() =>
      expect(screen.getByLabelText("City").value).toBe("Unfinished"),
    );
    await waitFor(() =>
      expect(
        screen.getByRole("button", { name: /Apply firmware/ }).disabled,
      ).toBe(false),
    );
    expect(screen.getByLabelText("City").value).toBe("Unfinished");
  });

  it.each([true, false])(
    "identifies the submitted firmware after selection changes, success=%s",
    async (success) => {
      let complete;
      fetch.mockImplementation(async (url) => {
        if (url === "/api/firmware")
          return { ok: true, json: async () => structuredClone(entries) };
        if (url === "/api/deployment/status")
          return { ok: true, json: async () => ({ id: 5, firmware_name: "Other", firmware_name_source: "confirmed" }) };
        return new Promise((resolve) => { complete = resolve; });
      });
      const user = userEvent.setup();
      render(<App />);
      await screen.findByDisplayValue("previous");
      await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
      await user.selectOptions(screen.getByLabelText("Firmware"), "2");
      await user.clear(screen.getByLabelText("City"));
      await user.type(screen.getByLabelText("City"), "Unfinished");
      complete({
        ok: success,
        json: async () => (success ? { id: 9 } : { error: "Unavailable" }),
      });
      await waitFor(() =>
        expect(screen.getByRole("status").textContent).toContain("Dashboard"),
      );
      expect(screen.getByLabelText("City").value).toBe("Unfinished");
      const active = screen.getByRole("region", { name: "Active firmware" });
      await waitFor(() => expect(active.textContent).toContain(success ? "Dashboard" : "Other"));
      if (!success)
        expect(screen.getByRole("status").textContent).toContain("Unavailable");
    },
  );

  it("submits intentionally empty settings", async () => {
    const user = userEvent.setup();
    render(<App />);
    await screen.findByDisplayValue("previous");
    await user.clear(screen.getByLabelText("Stop"));
    await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
    await waitFor(() =>
      expect(fetch.mock.calls.some(([url]) => url === "/api/deployment")).toBe(
        true,
      ),
    );
    const call = fetch.mock.calls.find(([url]) => url === "/api/deployment");
    expect(JSON.parse(call[1].body).values).toEqual({ stop: "" });
  });

  it("shows a service error without claiming an update succeeded", async () => {
    fetch.mockImplementation(async (url) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (url === "/api/deployment/status")
        return { ok: true, json: async () => ({ id: 5, firmware_name: "Other", firmware_name_source: "confirmed" }) };
      return { ok: false, json: async () => ({ error: "Unavailable" }) };
    });
    const user = userEvent.setup();
    render(<App />);
    await screen.findByDisplayValue("previous");
    await user.click(screen.getByRole("button", { name: /Apply firmware/ }));
    await waitFor(() =>
      expect(screen.getByRole("status").textContent).toBe(
        "Dashboard: Unavailable",
      ),
    );
  });
});

describe("firmware management", () => {
  it("sends the selected revision and displays stale-delete errors", async () => {
    window.history.pushState({}, "", "/manage");
    vi.spyOn(window, "confirm").mockReturnValue(true);
    fetch.mockImplementation(async (url, options) => {
      if (url === "/api/firmware")
        return { ok: true, json: async () => structuredClone(entries) };
      if (options.method === "DELETE")
        return {
          ok: false,
          json: async () => ({
            error: "Firmware changed or was removed; refresh and try again",
          }),
        };
      throw new Error("Unexpected request");
    });
    const user = userEvent.setup();
    render(<App />);
    await screen.findByRole("option", { name: "Dashboard" });
    await user.click(screen.getByRole("button", { name: "Delete" }));
    await screen.findByText(/Firmware changed or was removed/);
    const call = fetch.mock.calls.find(([url]) => url === "/api/firmware/1");
    expect(call[1].method).toBe("DELETE");
    expect(JSON.parse(call[1].body)).toEqual({ revision: "revision-1" });
    expect(screen.getByRole("option", { name: "Dashboard" })).toBeTruthy();
    vi.restoreAllMocks();
  });
  it("loads existing details for editing without requiring another binary", async () => {
    window.history.pushState({}, "", "/manage");
    const user = userEvent.setup();
    render(<App />);
    await screen.findByRole("option", { name: "Dashboard" });
    await user.click(screen.getByRole("button", { name: "Edit" }));
    expect(screen.getByLabelText("Name").value).toBe("Dashboard");
    expect(screen.getByLabelText(/Description/).value).toBe("Live departures");
    expect(
      JSON.parse(screen.getByLabelText("Default settings (JSON)").value),
    ).toEqual({ stop: "default" });
    expect(
      screen.getByText("Leave empty to keep the current binary."),
    ).toBeTruthy();
  });
});
