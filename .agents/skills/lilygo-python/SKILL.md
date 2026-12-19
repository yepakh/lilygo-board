---
name: lilygo-python
description: Use for LilyGo Python code in service/ or simulator/, including HTTP, SQLite, manifests, Tk and build scripts. Running the simulator alone does not require this skill.
---

# Python

- Follow PEP 8 and the documented minimum Python version. Type public boundaries
  and nontrivial return values. Keep HTTP and Tk callbacks thin. Separate input
  validation, template rendering, persistence and device-independent logic.
- Check request size before reading, validate types before conversion and reject
  malformed data with specific client errors. Catch expected exceptions narrowly.
  Keep internal paths, tracebacks and payloads out of HTTP responses.
- Use parameterized SQL, explicit transaction boundaries and deterministic
  resource cleanup. A SQLite connection context handles transactions but does
  not close the connection. Validate complete sample data before replacing files.

## Tests and builds

- Prefer `unittest` for new suites. Place service tests in `service/tests/`.
  Unit test repeated placeholders and multibyte input at 2048 and 2049 UTF-8 bytes.
- Validate on the server even when the UI checks input. Commit related writes
  together. Test the real HTTP handler with temporary SQLite storage on loopback
  and an ephemeral port. Cover manifest upload, rollback on invalid input,
  persistence after restart and fetching deployment A after applying B.
- Test Tk edits with temporary files. Verify invalid samples leave the previous
  file intact. With Tk and a display, run
  `python -m unittest discover -s simulator -p "test_*.py"` from the repository
  root. Run `python simulator/build.py` if native rendering changed.

## References

[PEP 8](https://peps.python.org/pep-0008/) ·
[unittest](https://docs.python.org/3/library/unittest.html)
