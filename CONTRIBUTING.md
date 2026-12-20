# Contributing to Sakura Engine

Thank you for contributing. Sakura Engine values reliable architecture, maintainable code, real tests, and honest documentation.

## Before you start

Read [AGENTS.md](AGENTS.md), [ARCHITECTURE.md](ARCHITECTURE.md), and [ROADMAP.md](ROADMAP.md). Choose a scoped task from the current phase rather than attempting an entire subsystem at once.

## Development workflow

1. Create a focused change on the assigned working branch.
2. Keep public API ownership, threading, and error behavior documented.
3. Add tests for new behavior and regression tests for fixes.
4. Build with tests enabled and run the relevant CTest tests.
5. Run a sanitizer build when supported.
6. Update documentation and known limitations if behavior changes.
7. Review the diff for unrelated changes, binaries, secrets, and dependency changes.

## Code style

- Use C++20 and clear names.
- Prefer explicit ownership and non-copyable resources where appropriate.
- Keep backend-specific types out of platform-independent public interfaces.
- Use RAII and avoid manual resource management.
- Handle invalid input and I/O failures with clear errors.
- Format code consistently and avoid unnecessary broad reformatting.

## Tests and reporting

Never report an unexecuted test as passing. Record skipped platform tests and their reason. Include integration coverage when a subsystem interacts with other modules.

## Dependencies

Pin dependency versions, review their licenses, and update [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) when adding or changing a dependency. Avoid unnecessary dependencies and preserve offline-build support.

## Pull requests

Describe the scope, implementation, tests run, skipped tests, and remaining limitations. Use meaningful commit messages and request review before merging. Do not push to an unrelated or third-party repository.
