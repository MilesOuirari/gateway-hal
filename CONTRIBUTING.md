# Contributing to gateway-hal

Thanks for considering a contribution. This project follows a few conventions to keep the codebase predictable.

## Building

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Coding Style

- **C**: C11, K&R-derived layout, snake_case, ALL_CAPS for macros.
- **C++**: C++17, `lower_snake_case` for variables, `CamelCase` for types, `kCamelCase` for constants.
- **Indentation**: 4 spaces, no tabs.
- **Lines**: max 100 columns.
- **Headers**: `#pragma once` for C++, traditional include guards for C.
- **Includes**: project headers first (with `"..."`), then system headers (`<...>`), each group sorted.

The repo ships a `.clang-format` — run it before opening a PR:

```bash
find hal mapping-engine daemon examples tests \
    -name '*.cpp' -o -name '*.hpp' -o -name '*.h' -o -name '*.c' \
    | xargs clang-format -i
```

## Commit Messages

Conventional Commits. The first line is `type(scope): subject` in lower case, no period.

Types: `feat`, `fix`, `perf`, `refactor`, `test`, `docs`, `build`, `ci`, `chore`.

Examples:
```
feat(modbus): support function code 0x05 (write single coil)
fix(mqtt): release mosquitto handle on connect failure
perf(mapping): reduce JSON serialization allocations
```

## Pull Requests

1. Branch off `main`. Use `feature/<topic>`, `fix/<topic>`, etc.
2. Keep PRs focused — one logical change per PR.
3. Update `CHANGELOG.md` under "Unreleased".
4. Make sure CI is green:
   - x86 build + tests
   - ARM cross-compile
   - clang-tidy
   - clang-format check
   - ASan + UBSan tests

## Tests

Every new feature needs a test, and every fix needs a regression test. Use Catch2; mock hardware boundaries with the dependency-injection callbacks already present in `MappingEngine` and similar.

## Reporting Issues

For bugs, please include:
- Hardware target (host architecture, kernel version)
- Reproduction steps
- Expected vs actual behaviour
- Relevant log lines (`journalctl -u gateway-hal` or stdout)

For security issues see `docs/security.md` — use the private advisory channel rather than a public issue.
