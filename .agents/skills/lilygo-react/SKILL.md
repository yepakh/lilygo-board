---
name: lilygo-react
description: Use for the LilyGo React frontend in frontend/, including firmware forms, browser interactions, Vite builds and browser tests.
---

# React

- Use focused function components and top-level Hooks. Keep rendering pure,
  update state immutably and use stable firmware IDs as keys. Derive selected
  items and field lists during render. Keep editable drafts distinct from saved data.
- Initialize fields from defaults overridden by last-applied values. Preserve
  intentional empty strings. A background refresh must not erase unsaved edits
  or put one firmware's values into another form.
- Handle user actions in event handlers. Reserve Effects for external
  synchronization, declare dependencies and cancel or ignore stale responses.
  Check HTTP status, prevent duplicate submissions and allow retry after errors.
- Use native controls, associated labels, keyboard navigation and accessible
  status/error messages. Check narrow screens and long names. Edit source files
  in `frontend/`. Vite generates `service/frontend-dist/`.

## Tests and builds

- Use the existing runner or prefer Vitest and React Testing Library for new
  suites. Unit test field extraction, default overrides and empty values.
- Component tests should stub the API. Select firmware, edit fields, switch
  selection during a slow response and retry a failed Apply. Check labels,
  visible state and submitted payloads. Use roles and labels as selectors.
- Use Playwright for critical end-to-end flows against the built UI and real
  local service with a temporary database. Upload a synthetic image and template
  in Manage, select and apply it, reload, then verify the device API returns
  the expected configuration and exact image bytes.
- In `frontend/`, use `npm ci` for a clean install with the lockfile. Run the
  relevant test scripts from `package.json` and `npm run build`.

## References

[React rules](https://react.dev/reference/rules) ·
[React Effects](https://react.dev/learn/you-might-not-need-an-effect) ·
[Testing Library](https://testing-library.com/docs/guiding-principles/) ·
[Playwright](https://playwright.dev/docs/best-practices)
