# Agent and contributor guide

## Repository boundaries

Work only in this repository and its designated build/tool-cache directories. Do not inspect unrelated folders or private files. Work on the current assigned branch; do not switch branches or push to an unrelated repository.

## Engineering rules

- Inspect existing code before changing it. Preserve working functionality and improve it deliberately.
- Keep the project buildable after each coherent change.
- Use C++20, CMake, clear module boundaries, and owned resources.
- Use established libraries for meaningful capabilities; pin versions and record licenses.
- Never substitute mocks, placeholders, or misleading UI for a real subsystem.
- Add or update automated tests for every implemented behavior. Run them and report exact results.
- Do not claim a feature works without implementation and test evidence.
- Document architecture decisions, known limitations, and platform-dependent skips.
- Review memory safety, performance, portability, thread safety, and maintainability.
- Never commit secrets, credentials, generated binaries, or large datasets.

## Workflow

1. Read `README.md`, `ARCHITECTURE.md`, `ROADMAP.md`, and the relevant subsystem guide.
2. Make the smallest coherent change that advances the current phase.
3. Build and run relevant tests, including sanitizers when practical.
4. Review `git diff` and `git status` for accidental files or secrets.
5. Update documentation and roadmap status only to match verified reality.
6. Commit meaningful changes on the current branch when requested; push only that branch.

## Autonomy and communication

Work autonomously. Ask only when an essential decision cannot be made safely. Give regular progress reports that distinguish implemented, tested, skipped, and planned work.
