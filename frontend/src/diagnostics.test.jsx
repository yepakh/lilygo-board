// @vitest-environment jsdom
import React from "react";
import { afterEach, expect, it, vi } from "vitest";
import { cleanup, render, screen, waitFor } from "@testing-library/react";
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
