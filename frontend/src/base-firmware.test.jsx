// @vitest-environment jsdom
import React from "react";
import { afterEach, describe, expect, it, vi } from "vitest";
import { cleanup, fireEvent, render, screen, waitFor } from "@testing-library/react";
import userEvent from "@testing-library/user-event";
import { BaseFirmwareSelection, BaseFirmwareUpload } from "./base-firmware.jsx";

afterEach(cleanup);

describe("base firmware", () => {
  it("applies and clears an independent selection, including reapplication", async () => {
    let selection = null;
    const api = vi.fn(async (path, data, method) => {
      if (path === "/api/base/releases") return [{ version: "2" }, { version: "1" }];
      if (path === "/api/base/status") return { selection };
      if (path === "/api/base/selection" && method === "DELETE") { selection = null; return {}; }
      if (path === "/api/base/selection") { selection = { version: data.version }; return { id: 1 }; }
      throw new Error("Unexpected request");
    });
    const user = userEvent.setup();
    render(<BaseFirmwareSelection api={api} />);
    await screen.findByRole("option", { name: "1" });
    await user.selectOptions(screen.getByLabelText("Base firmware release"), "1");
    await user.click(screen.getByRole("button", { name: "Apply base firmware" }));
    await screen.findByText("Selected base release: 1");
    await user.click(screen.getByRole("button", { name: "Apply base firmware" }));
    await waitFor(() => expect(api.mock.calls.filter(([p]) => p === "/api/base/selection")).toHaveLength(2));
    await user.click(screen.getByRole("button", { name: "Clear selection" }));
    await screen.findByText("No base release selected.");
  });

  it("uploads a manually labeled binary without selecting it", async () => {
    const api = vi.fn(async () => ({ version: "1.2" }));
    const user = userEvent.setup();
    render(<BaseFirmwareUpload api={api} readFile={async () => "encoded"} />);
    await user.type(screen.getByLabelText("Base firmware version"), "1.2");
    await user.upload(screen.getByLabelText("Base firmware binary"), new File(["bytes"], "base.bin"));
    expect(screen.getByLabelText("Base firmware binary").files.length).toBe(1);
    expect(screen.getByLabelText("Base firmware version").checkValidity()).toBe(true);
    fireEvent.submit(screen.getByLabelText("Base firmware binary").form);
    await screen.findByText("Base firmware uploaded.");
    expect(api).toHaveBeenCalledWith("/api/base/releases", { version: "1.2", image: "encoded" });
  });
});
