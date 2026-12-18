# Contributing

Thank you for helping. Issues and pull requests are welcome in English or Russian.

## Report a problem

The best report has:

1. The command you ran.
2. A small project before and after the change (two folders, or the diff)
   that shows the problem. Remove secrets and internal names first.
3. What dag2impact reported and what you expected: the level, a missing
   downstream table, a false broken link.
4. The output of `dag2impact --version`.

## Build and test

It needs CMake 3.16+ and a C++17 compiler. The desktop app also needs Qt 6
(or Qt 5.15) with Widgets; pass `-DCMAKE_PREFIX_PATH=<Qt dir>` if CMake cannot
find it, or `-DDAG2IMPACT_BUILD_GUI=OFF` to build only the command line tool.
The tests of the git mode need `git` in `PATH`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Rules for code

- The core (`src/core`) and the command line tool use C++17 and the standard
  library only. Qt is used only in `src/gui`. Do not add other dependencies.
- New interface text goes through `L("...")`. Add the Russian translation to
  `src/gui/i18n.cpp`. Report texts are in `src/core/report.cpp` (both languages).
- Never execute user code and never connect to a database. The analysis must
  stay static. Git is used only with read-only commands.
- A new rule for a level needs a reason (`note`) and a line in
  `docs/ru/levels.md`.
- Add a test in `tests/test_main.cpp` for each change in the diff, the levels,
  the graph or the output.
- `third_party/dag2drawio` and `third_party/ddl2dq` are copies of the cores of
  those projects. Do not change them here: fix them upstream and copy the new
  version.
- Format code with `clang-format` (the style is in `.clang-format`).

## Where things are

| File | What it does |
|---|---|
| `src/core/snapshot.cpp` | Reads a state: a folder, or a git revision without checkout |
| `src/core/schema.cpp` | Schema of a state: `CREATE TABLE` plus `ALTER`, `DROP`, `RENAME` |
| `src/core/diff.cpp` | Schema diff and the levels of type changes |
| `src/core/impact.cpp` | SQL and DAG changes, the graph, blast radius, broken links, owners |
| `src/core/report.cpp` | Markdown, JSON and HTML reports, English and Russian texts |
| `src/core/drawio.cpp` | draw.io diagram colored by hop |
| `src/core/runner.cpp` | The whole run and the exit codes |
| `src/cli/main.cpp` | Command line tool |
| `src/gui/mainwindow.cpp` | App window, git revisions, background run, self-test |
| `src/gui/diagramview.cpp` | Graph preview (from dag2drawio, with zone colors) |
| `src/gui/theme.cpp` | Light and dark themes |
| `src/gui/i18n.cpp` | Russian translation of the interface |
| `packaging/windows/dag2impact.iss` | Inno Setup installer |
| `third_party/dag2drawio` | DAG and SQL analysis (dag2drawio core) |
| `third_party/ddl2dq` | DDL parser and pipeline roles (ddl2dq core) |

## Releases

1. Update the version in `CMakeLists.txt` and add a section to `CHANGELOG.md`.
2. Commit, then push a tag: `git tag v1.2.3 && git push origin v1.2.3`.
3. The `release` workflow builds all packages and creates the GitHub release.
