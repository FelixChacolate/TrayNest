# Contributing to TrayNest

TrayNest is a native C++ application for Windows. See the [build instructions](README.md#building) to compile it and run the regression suite.

- Keep testable logic in `TrayNestCore`.
- Keep blocking I/O and synchronous UI Automation out of low-level input hooks.
- Keep the release executable self-contained with the static MSVC runtime and Windows libraries.
- Include a short explanation of how you verified the change in your pull request.

Run GUI regression tests from an interactive Windows desktop.
