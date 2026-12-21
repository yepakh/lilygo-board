// @vitest-environment jsdom
import React from "react";
import { afterEach, expect, it, vi } from "vitest";
import { act, cleanup, render, screen, waitFor } from "@testing-library/react";
import userEvent from "@testing-library/user-event";
import { DiagnosticsPage } from "./diagnostics.jsx";

const response = (data) => ({ ok: true, json: async () => data });
const emptyMetric = { count: 0, average: null };
const summary = { startup_ms: { count: 2, average: 120 }, download_ms: emptyMetric,
  verification_ms: emptyMetric, trial_ms: emptyMetric, wifi_success: 3, wifi_failure: 1,
  clock_success: 2, clock_failure: 0, errors: 1, rollbacks: 0, lost: 4 };

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

it("shows an empty board list", async () => {
  vi.stubGlobal("fetch", vi.fn(async () => response([])));
  render(<DiagnosticsPage />);
  await screen.findByText("No boards received");
  expect(screen.getByRole("button", { name: "Clear board history" }).disabled).toBe(true);
});

it("shows timings, unknown samples and filters the selected board", async () => {
  const fetcher = vi.fn(async (path) => {
    if (path === "/api/diagnostics/boards") return response([{ board: "AABBCCDDEEFF", latest_received: 1700000000000 }]);
    return response({ summary, range: { count: 1, first: 1700000000000, last: 1700000000000 },
      next_before: null, events: [{ id: 1, type: "app_ready", app: "dashboard", outcome: "ok",
        elapsed_ms: 120, session: "a".repeat(32), received: 1700000000000, code: "none" }] });
  });
  vi.stubGlobal("fetch", fetcher);
  render(<DiagnosticsPage />);
  await screen.findByText("120 ms · 2 samples");
  expect(screen.getAllByText("Unknown")).toHaveLength(3);
  expect(screen.getByText("3 successes · 1 failures")).toBeTruthy();
  expect(screen.getByText(/Online status is unknown/)).toBeTruthy();
  await userEvent.setup().selectOptions(screen.getByLabelText("Event type"), "wifi_end");
  await waitFor(() => expect(fetcher.mock.calls.some(([path]) => path.includes("type=wifi_end"))).toBe(true));
});

it("shows separate daily timings and clock sources", async () => {
  const dailySummary = { ...summary, transit_ms: { count: 2, average: 180 },
    weather_ms: { count: 1, average: 240 }, clock_sources: { manager: 2, rtc: 1, ntp: 0, unavailable: 1 } };
  vi.stubGlobal("fetch", vi.fn(async (path) => path === "/api/diagnostics/boards"
    ? response([{ board: "AABBCCDDEEFF", latest_received: 1700000000000 }])
    : response({ summary: dailySummary, range: { count: 1 }, events: [], next_before: null })));
  render(<DiagnosticsPage />);
  await screen.findByText("180 ms · 2 samples");
  expect(screen.getByText("240 ms · 1 samples")).toBeTruthy();
  expect(screen.getByText("2 manager · 1 RTC · 0 NTP · 1 unavailable")).toBeTruthy();
  expect(screen.getByRole("option", { name: "weather end" })).toBeTruthy();
});

it("ignores an older page after the filter changes", async () => {
  let resolveOld;
  const pending = new Promise((resolve) => { resolveOld = resolve; });
  const row = (id, type) => ({ id, type, app: "dashboard", outcome: "ok", elapsed_ms: 10,
    session: "a".repeat(32), received: 1700000000000, code: "none" });
  const result = (events, next_before) => response({ summary,
    range: { count: 2, first: 1700000000000, last: 1700000000000 }, events, next_before });
  const fetcher = vi.fn(async (path) => {
    if (path === "/api/diagnostics/boards") return response([{ board: "AABBCCDDEEFF", latest_received: 1700000000000 }]);
    if (path.includes("before=100")) return pending;
    if (path.includes("before=50")) return result([row(4, "wifi_end")], null);
    if (path.includes("type=wifi_end")) return result([row(2, "wifi_end")], 50);
    return result([row(1, "app_ready")], 100);
  });
  vi.stubGlobal("fetch", fetcher);
  const user = userEvent.setup();
  render(<DiagnosticsPage />);
  await screen.findByText("app ready", { selector: "strong" });
  await user.click(screen.getByRole("button", { name: "Load older events" }));
  await user.selectOptions(screen.getByLabelText("Event type"), "wifi_end");
  await screen.findByText("wifi end", { selector: "strong" });
  await act(async () => { resolveOld(result([row(3, "rollback")], 1)); });
  expect(screen.queryByText("rollback", { selector: "strong" })).toBeNull();
  await user.click(screen.getByRole("button", { name: "Load older events" }));
  await waitFor(() => expect(fetcher.mock.calls.some(([path]) =>
    path.includes("before=50") && path.includes("type=wifi_end"))).toBe(true));
});
