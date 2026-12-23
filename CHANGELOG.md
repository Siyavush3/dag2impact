# Changelog

All notable changes to this project are listed here. The format is based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
[Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added

- The path of an error from the MR: the changed files, the tables and DAGs
  they change, everything below them and the final marts, in columns from left
  to right. Nodes that will fail at run time (they still read a dropped table,
  column or value) are marked, and broken links are drawn as dashed red edges.
- The app opens on this graph ("Error path"): a click on a card keeps only its
  path, the panel on the right lists the way from the MR and the marts below.
  "Only problems" hides safe changes; a double-click on a change opens its path.
- The HTML report draws the same graph; a click on a card highlights its path.
- The Markdown comment lists the paths from the MR to every final mart and
  adds the graph as a Mermaid diagram, which GitHub and GitLab draw.

## [0.1.0] - 2026-12-19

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
- Column logic. For every `INSERT ... SELECT`, `CREATE TABLE ... AS` and view
  the expression of each column and the set of rows are compared, CTEs and
  subqueries put in. New warnings: `column_logic_changed` (a formula changed,
  a column is no longer or now filled), `rows_changed` (`WHERE`, `JOIN`,
  `GROUP BY`, `HAVING`, `DISTINCT`, `LIMIT`) and `param_changed` (a DAG
  parameter or constant that the SQL uses).
- Recalculation: the column lineage of the head is followed downstream from
  each changed column, row set or parameter. Section "Will recalculate" in
  Markdown and HTML, `recalc` in JSON, final marts that need a backfill.
- `--history`: every first-parent commit of a branch against its parent, with
  `--max-commits N` and `--base REV` to start after a revision. Writes
  `history.md`, `history.json` and `history.html`: commits, their changes and
  the life of every table, column, DAG and parameter.
- Desktop app (Qt 6 / Qt 5.15): two folders or a git repository with branch and
  commit lists, summary cards, changes with a level filter, blast radius tree
  and graph, recalculation, history of a branch, report, "Copy Markdown for the
  PR", "Open in draw.io", light and dark themes, English and Russian.
- Windows installer (x64 and x86) with an optional PATH entry and an Explorer
  folder menu item; `.deb` and `tar.gz` for Linux, an app bundle for macOS.

[0.1.0]: https://github.com/Siyavush3/dag2impact/releases/tag/v0.1.0
