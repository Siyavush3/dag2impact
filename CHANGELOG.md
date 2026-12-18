# Changelog

All notable changes to this project are listed here. The format is based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
[Semantic Versioning](https://semver.org/).

## [0.1.0] - 2026-12-18

First release.

- Compares two states of a project: two folders (`--base DIR --head DIR`) or
  two revisions of a git repository (`--repo DIR --base REV --head REV`), read
  from git objects without checkout. `--head WORKTREE` includes uncommitted changes.
- Schema diff for ClickHouse, PostgreSQL and Greenplum: `CREATE TABLE` plus
  migrations (`ALTER TABLE` add, drop, modify, rename column, types, `NOT NULL`,
  defaults, `ORDER BY`, `RENAME`, `DROP TABLE`, `COMMENT`).
- Three levels for every change: breaking, warning, safe, with a reason.
  Type rules for integers, floats, decimals, strings, dates and `Enum`.
- SQL logic changes (after normalization), DAG schedule and task changes, tables
  that are no longer written.
- Blast radius: the dependency graph of the head (built-in dag2drawio core) is
  followed downstream from each change, with hops, roles and schedules.
- Broken links: dropped, renamed or no longer written tables that code still
  reads; dropped columns and removed `Enum` values that code still uses, with
  the file and the line.
- Reviewers from `owners.yml` and `CODEOWNERS`.
- Output: Markdown for a pull request comment, JSON for CI gates, an HTML report
  (light and dark) and a draw.io diagram colored by hop (`--impact-only`).
  English and Russian.
- `--fail-on breaking|warning|never` with exit code 3 for CI.
- Desktop app (Qt 6 / Qt 5.15): two folders or a git repository with branch and
  commit lists, summary cards, changes with a level filter, blast radius tree
  and graph, report, "Copy Markdown for the PR", "Open in draw.io", light and
  dark themes, English and Russian.
- Windows installer (x64 and x86) with an optional PATH entry and an Explorer
  folder menu item; `.deb` and `tar.gz` for Linux, an app bundle for macOS.

[0.1.0]: https://github.com/Siyavush3/dag2impact/releases/tag/v0.1.0
