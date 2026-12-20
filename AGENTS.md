# LilyGo development rules

For requests to create or resume a dashboard, follow the [dashboard factory workflow](docs/dashboard-factory.md) from requirements through physical-board approval.

Read only the project skills for the code being changed or reviewed. Combine
skills for cross-language work. A Dashboard-only change needs just Arduino.

- Sketches and native renderer — [Arduino C++](.agents/skills/lilygo-arduino/SKILL.md)
- Web frontend — [React](.agents/skills/lilygo-react/SKILL.md)
- Service and simulator scripts — [Python](.agents/skills/lilygo-python/SKILL.md)

Check available files and build targets in the current checkout first.

## Before finishing

- Add or update automated tests for every behavior change. For a bug, reproduce
  it with a failing regression test first, then verify the fix. For a refactor,
  run the existing tests and add characterization tests where coverage is missing.
- Choose the lowest level that can detect the failure. Add a higher-level test
  when the risk lies in how components interact. A successful build alone does
  not establish behavior. Documentation-only changes need no runtime tests.
- Run the affected tests and builds. Report commands, results, skipped checks,
  and remaining hardware risks. If a runner is missing, add the smallest suitable
  harness with the first behavior change and document its repeatable command.
- Keep changes focused. Follow nearby naming and formatting. Split dense handlers
  into readable steps. Explain hardware constraints and non-obvious invariants.
- Keep credentials, private headers, databases, generated bundles and binaries
  out of commits. Use synthetic fixtures. Never log configuration values or
  include secrets in errors, screenshots or test output.
- Use unit tests for isolated logic, integration tests for real boundaries and
  end-to-end tests for critical workflows. Verify test discovery runs the
  intended cases. Control clocks and external responses. Wait for observable
  outcomes instead of fixed sleeps.
- Do not flash hardware or change a live deployment without explicit authorization.

## When changing the deployment contract

- Trace affected producers and consumers. Update examples, API documentation
  and tests together. Preserve clients and stored data or supply a tested migration.
- Templates and rendered configuration each have a 2048 UTF-8 byte limit.
  Application images are limited to 3 MiB decoded with the current OTA layout.
- Each deployment ID must retain its original image and matching configuration
  after library edits, deletion or a later deployment. Rejected requests must
  leave state intact.
- Keep the unauthenticated service on a trusted LAN. Run tests on loopback
  with disposable data. Never target a real deployment.
