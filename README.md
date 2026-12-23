<p align="center"><img src="docs/logo.png" width="96" alt="dag2impact logo"></p>

<h1 align="center">dag2impact</h1>

<p align="center">
The blast radius of a pull request for data pipelines.<br>
Compares two states of a repository and shows which DDL, SQL and DAG changes break contracts,<br>
which numbers will be computed differently, which tables, marts and DAGs are downstream,<br>
who should review, and whether CI should block the merge. Or walks the whole git history.<br>
Offline. Nothing is run. A desktop app and a small command line tool.
</p>

<p align="center">
<a href="https://github.com/Siyavush3/dag2impact/actions/workflows/ci.yml"><img src="https://github.com/Siyavush3/dag2impact/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
<a href="https://github.com/Siyavush3/dag2impact/releases/latest"><img src="https://img.shields.io/github/v/release/Siyavush3/dag2impact" alt="Release"></a>
<a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="MIT"></a>
</p>

<p align="center"><b>English</b> · <a href="README.ru.md">Русский</a> · <a href="docs/ru/README.md">Документация на русском</a></p>

---

![dag2impact app: the path of an error from the MR to the final mart](docs/images/app-en-path.png)

## What it does

A pull request drops a column in a staging table. The diff is green, the
review is quick, and two days later a mart three hops away fails at 3 a.m.
The reviewer could not see that the column was still read: the reader is in
another DAG, in another folder.

dag2impact reads the project before and after the change and answers five
questions in one pull request comment:

* **What changed in the contracts.** Every DDL change gets a level: dropped
  tables and columns, narrower types, removed `Enum` values, a new `NOT NULL`,
  a changed `ORDER BY` or `PARTITION BY` are **breaking**; a wider type, a new
  engine, a new schedule or new SQL logic need **attention**; new tables and
  nullable columns are **safe**.
* **What is downstream, and how the error gets there.** From each changed
  file the graph is followed down: the tables and DAGs it changes, the
  intermediate tables, the DAGs that read them, the final marts. The app and
  the HTML report draw it as columns from the MR to the marts; a click on a
  card keeps only its path. The pull request comment gets the same paths as
  text and as a Mermaid diagram, which GitHub and GitLab draw.
* **Which numbers will change.** Nothing breaks, but `amount - discount`
  becomes `amount - discount - bonus`, a `WHERE` gets one more condition, or
  a `params={"min_ltv": 100}` value changes. Each column of each `INSERT`,
  `CREATE TABLE AS` and view is compared, CTEs and subqueries included, and
  the column lineage is followed down: `dm.orders.net_amount` →
  `mart.daily_revenue.revenue`. Final marts on that path need a backfill.
* **What is already broken.** A dropped table that a DAG still reads, a column
  that a query still selects, an `Enum` value that the code still compares
  with. Each one with the file and the line.
* **Who should look.** Owners come from `owners.yml` or `CODEOWNERS`.

The same analysis runs over the **whole history** of a branch (`--history`):
every commit against the one before it, a timeline of breaking changes, and
the life of every table and column: when `amount` became `Decimal(12,2)`, and
in which commit.

```
## 🔴 dag2impact: Breaking changes

| 🔴 Breaking | 🟡 Warning | 🟢 Safe | Broken links | Tables affected | Final marts | DAG |
|:-:|:-:|:-:|:-:|:-:|:-:|:-:|
| 5 | 6 | 2 | 2 | 8 | 3 | 3 |

### ⛔ Broken links
- `raw.refunds` is dropped, but still read by DAG `load_orders`, `dm.orders`
- column `stg.orders.discount` is dropped, but still used
  - `dags/sql/dm_orders.sql:6` — `o.amount - o.discount AS net_amount,`

### 🧭 Path from the MR
- 🔴 `migrations/V2__orders_channel_and_cleanup.sql` → `raw.refunds` → `dm.orders` ⛔ → DAG `daily_revenue` → **`mart.daily_revenue`**
- 🔴 `migrations/V2__orders_channel_and_cleanup.sql` → `raw.refunds` → `dm.orders` ⛔ → **`mart.customer_ltv`**
- 🟡 `dags/events_daily.py` → **`mart.daily_events`**

<details><summary>Graph</summary> a Mermaid flowchart of the same path </details>

### Blast radius
- 🔴 `raw.orders` · source · changed · @data-platform
- 🔴 `stg.orders` · intermediate · changed · @data-platform @data-engineering
- 🟡 `dm.orders` · intermediate · changed · @data-engineering
  - 🟠 `mart.daily_revenue` · final · @finance-analytics @data-engineering
- 🟡 `load_orders` · DAG · `0 3 * * *` · changed · @data-engineering
  - 🟠 `daily_revenue` · DAG · `@daily` · @data-engineering
...

### 🔁 Will recalculate
| Hop | Table | Columns | From |
|:-:|---|---|---|
| 0 | `dm.orders` | all rows | changed |
| 0 | `mart.daily_events` **final** | `users` | changed |
| 1 | `mart.daily_revenue` **final** | all rows | `dm.orders.*` |
```

The whole path of the example, as the app and the HTML report draw it: red
cards are breaking changes, a dashed red card fails at run time, orange cards
are at risk below, a thick border is a final mart.

![The path from the MR to the final marts](docs/images/app-en-path-full.png)

You get four outputs in `impact/`:

| File | What it is | Use it in |
|---|---|---|
| `impact.md` | Verdict, broken links, paths from the MR to the final marts with a Mermaid graph, changes table, blast radius tree, columns to recalculate, reviewers | a pull request comment |
| `impact.json` | The same data for your own rules | a CI gate, a bot, a dashboard |
| `impact.html` | A report with the clickable path graph, light or dark like the system | a browser, a wiki, an email |
| `impact.drawio` | The blast radius as a diagram: changed nodes red, 1 hop orange, 2+ hops yellow, the rest grey | [draw.io](https://www.drawio.com/) |

<table>
<tr>
<td><img src="docs/images/app-en-changes.png" alt="Changes"></td>
<td><img src="docs/images/app-en-dark.png" alt="Dark theme"></td>
</tr>
<tr>
<td align="center">Changes: double-click a row to see its path</td>
<td align="center">Error path, dark theme</td>
</tr>
<tr>
<td><img src="docs/images/app-en-recalc.png" alt="Recalculation"></td>
<td><img src="docs/images/app-en-history.png" alt="History"></td>
</tr>
<tr>
<td align="center">Recalculation: columns whose values change</td>
<td align="center">History: every commit of a branch</td>
</tr>
</table>

## Why it is safe and light

* **Nothing is executed.** SQL, DDL and DAG files are only read. The DAG code
  is never imported or run, so no Airflow, Python or database is needed.
* **No checkout.** With `--repo` both states are read from git objects. Your
  working tree and branches are not touched.
* **Nothing leaves your computer.** No network calls, no telemetry, no API keys.
* **Light.** The core is plain C++17 with no third-party libraries; the app uses Qt.
  Any PC with 4 GB of RAM is enough.

## Install

Download a file from the [latest release](https://github.com/Siyavush3/dag2impact/releases/latest):

| System | File | Notes |
|---|---|---|
| Windows 10/11 64-bit | `dag2impact-<ver>-setup-x64.exe` | Installer: app and command line tool. Optional PATH entry and "Blast radius with dag2impact" in the folder context menu. No admin rights needed. |
| Windows 7/8/10 32-bit | `dag2impact-<ver>-setup-x86.exe` | The same app built with Qt 5.15 for old systems. |
| Windows portable | `dag2impact-<ver>-win64.zip` / `-win32.zip` | Unpack and run `bin\dag2impact-gui.exe`. |
| Debian / Ubuntu 22.04+ | `dag2impact_<ver>_amd64.deb` | `sudo apt install ./dag2impact_<ver>_amd64.deb` |
| Linux, other | `dag2impact-<ver>-Linux.tar.gz` | The app needs Qt 6 from your distribution. |
| macOS 12+ | `dag2impact-<ver>-Darwin.tar.gz` | `dag2impact.app` and the command line tool. Intel and Apple Silicon. |
| Command line only | `dag2impact-windows-x64.exe`, `dag2impact-linux-x64`, `dag2impact-macos` | A single file. |

The Windows builds include Qt and the runtime. For the git mode, `git` must be
in `PATH`.

## Usage

### The app

1. Start **dag2impact**. Choose **Two folders** and set the project before and
   after the change, or drag two folders onto the window. Or choose **Git
   repository** and pick two branches, tags or commits; **Head** can also be the
   working tree with uncommitted changes.
2. Optional: an `owners.yml` or `CODEOWNERS` file. By default the files of the
   head are used.
3. Press **Analyze** (F5).
4. **Changes** lists every change with its level; select one to see why it has
   this level and what is downstream. **Blast radius** shows the tree and the
   graph. **Recalculation** lists the columns whose values change, with the
   formula and where it comes from. **Report** is the same HTML as `impact.html`.
5. **Copy Markdown for the PR** puts the comment on the clipboard.
   **Open in draw.io** opens the diagram.
6. In the git mode, **History** walks the commits of a branch: pick the branch
   and how many commits, press **Analyze history**. Select a commit to see its
   changes; type a table or a column in the filter to see only the commits
   that touched it and its whole life.

The interface is in English and Russian (**Language**), with light and dark
themes (**Theme**). You can also right-click a git repository folder in Explorer
and choose **Blast radius with dag2impact**.

### Command line

```
dag2impact --base ./old --head ./new -o impact/
dag2impact --repo . --base origin/main --head HEAD -f md -o -
dag2impact --repo . --base origin/main --fail-on breaking
dag2impact --repo . --base main --head WORKTREE          # uncommitted changes too
dag2impact --repo . --history --head main --max-commits 200
dag2impact --repo . --history --base v1.0 --head main     # the commits after v1.0
```

Try it on the examples in this repository:

```
dag2impact --base examples/base --head examples/head
```

```
dag2impact --base DIR --head DIR [options]
dag2impact --repo DIR --base REV [--head REV] [options]
  --repo DIR            git repository: both states are read from it without checkout
  -x, --exclude PATTERN skip paths (repeatable, * and ? allowed)
  -m, --mode MODE       all (default), sql or dag: what the graph is built from
  -d, --dialect NAME    clickhouse, postgres or greenplum, for DDL without clear marks
      --max-depth N     follow the graph at most N hops down
      --owners FILE     owners.yml or CODEOWNERS
  -f, --format LIST     md,json,html,drawio (default: all four)
  -o, --output DIR      output folder (default: impact); "-" prints one format
      --impact-only     draw.io: keep only the affected nodes on the pipeline pages
      --lang en|ru      language of the reports
      --fail-on LEVEL   breaking, warning or never (default)
      --history         every commit of --head (default HEAD) against its parent;
                        --base REV starts after REV. Writes history.md/json/html
      --max-commits N   the latest N first-parent commits (default 50, 0 = all)
```

Exit code: 0 no changes at the `--fail-on` level, 1 error, 2 bad arguments,
3 changes at the `--fail-on` level were found.

### A comment in every pull request

```yaml
name: Blast radius
on: pull_request

jobs:
  impact:
    runs-on: ubuntu-latest
    permissions:
      contents: read
      pull-requests: write
    steps:
      - uses: actions/checkout@v4
        with:
          fetch-depth: 0          # dag2impact reads the base branch from git
      - name: dag2impact
        run: |
          curl -sLo dag2impact https://github.com/Siyavush3/dag2impact/releases/latest/download/dag2impact-linux-x64
          chmod +x dag2impact
          ./dag2impact --repo . --base origin/${{ github.base_ref }} --head HEAD \
                       -f md -o - --fail-on breaking > impact.md
      - name: Comment
        if: always()
        run: gh pr comment ${{ github.event.pull_request.number }} --body-file impact.md
        env:
          GH_TOKEN: ${{ github.token }}
```

The job fails on breaking changes, and the comment says why. For your own
rules, read `impact.json`: `verdict`, `summary`, `changes`, `broken_links`,
`impacted`, `recalc` and `reviewers`.

## Levels

| Level | Changes |
|---|---|
| 🔴 Breaking | Table or column dropped or renamed. Narrower or incompatible type (`Int64` → `Int32`, `String` → `Int64`, `Decimal(18,2)` → `Decimal(12,2)`, `DateTime` → `Date`). `Enum` or `CHECK` values removed. `NOT NULL` added, `Nullable` removed. `ORDER BY`, `PARTITION BY`, `PRIMARY KEY`, `DISTRIBUTED BY` changed. Any broken link. |
| 🟡 Warning | Wider type (`Int32` → `Int64`, `varchar(100)` → `varchar(255)`). Engine changed. `NOT NULL` column without `DEFAULT` added. DAG schedule changed. A column formula changed. Other rows are taken (`WHERE`, `JOIN`, `GROUP BY`, `DISTINCT`, `LIMIT`). A column is no longer filled. A DAG parameter or constant that the SQL uses changed. Other SQL logic changes. Tasks added or removed. A table that is no longer written. |
| 🟢 Safe | New table. New nullable column or a column with `DEFAULT`. `Enum` value added. Comment changed. |

Comments, whitespace and letter case are not logic changes: SQL is compared
after normalization. The full table, with the reason for each rule,
is in [docs/ru/levels.md](docs/ru/levels.md) (in Russian).

### What is read

- `CREATE TABLE` for ClickHouse, PostgreSQL and Greenplum, plus migrations:
  `ALTER TABLE ... ADD / DROP / MODIFY / RENAME COLUMN`, `ALTER COLUMN ... TYPE`,
  `SET / DROP NOT NULL`, `MODIFY ORDER BY`, `RENAME TO`, `RENAME TABLE`,
  `DROP TABLE`, `COMMENT ON`. The scripts are applied in file order, so the
  schema is the one after all migrations.
- SQL files and SQL inside DAG code: which tables each statement reads and writes,
  and for `INSERT ... SELECT`, `CREATE TABLE ... AS`, views and ClickHouse
  materialized views, how each column is computed: CTEs and subqueries are
  put in, table aliases do not matter.
- Parameters: Jinja `{{ params.x }}` in SQL, `params={...}` and top level
  constants of DAG code.
- Airflow DAGs: tasks, dependencies, schedules, `ExternalTaskSensor`, datasets.

## Owners: owners.yml

```yaml
owners:
  raw.*: "@data-platform"
  dm.*: "@data-engineering"
  mart.daily_revenue: ["@finance-analytics", "@bi"]
  dag:events_*: "@product-analytics"        # DAGs
  dags/finance/: "@finance"                 # paths (a '/' means a path)
```

`owners.yml`, `.dag2impact/owners.yml` and `CODEOWNERS` (in the root, `.github/`,
`docs/` or `.gitlab/`) are found in the head state. `--owners FILE` sets the file.
With both, `owners.yml` gives the owners of tables and DAGs, `CODEOWNERS` the
owners of the changed files.

## Limits

- The graph comes from static analysis (see
  [dag2drawio](https://github.com/Siyavush3/dag2drawio)). Tables built from
  variables at run time may be missing from it.
- A column use is found by name in the code that reads the table. A column
  with a common name may give a false broken link; a `SELECT *` hides a real one.
- Column lineage is built from the SELECT lists. A column passed through
  `SELECT *`, a function that the tool cannot see into (UDF, macro) or SQL
  built at run time may be missed; an unqualified column name in a join may
  point to more than one table.
- The tool does not know your data. A type change that is safe for your values
  is still reported by its type.

## Build from source

You need CMake 3.16+ and a C++17 compiler (MSVC 2019+, GCC 9+, Clang 9+, MinGW-w64 with GCC 9+).
The app needs Qt 6 (or Qt 5.15) with the Widgets module. Without Qt only the
command line tool is built.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release      # add -DCMAKE_PREFIX_PATH=<Qt dir> if needed
cmake --build build --config Release
ctest --test-dir build -C Release
cmake --install build --prefix ./dist      # copies Qt next to the app on Windows and macOS
```

CMake options: `DAG2IMPACT_BUILD_GUI`, `DAG2IMPACT_BUILD_TESTS`, `DAG2IMPACT_STATIC_RUNTIME`,
`DAG2IMPACT_DEPLOY_QT`, `DAG2IMPACT_WIN_RESOURCES`. All are `ON` by default.

The Windows installer is made with [Inno Setup 6](https://jrsoftware.org/isinfo.php):

```
iscc /DAppVersion=0.1.0 /DArch=x64 /DSourceDir=%CD%\dist packaging\windows\dag2impact.iss
```

### Project layout

```
src/core/          snapshots (folders, git), schema, diff, column logic, blast radius, history, reports, draw.io
src/cli/           command line tool
src/gui/           desktop app (Qt Widgets)
third_party/       the dag2drawio core (DAG and SQL analysis) and the ddl2dq DDL parser, unchanged
tests/             unit tests (no test framework needed)
examples/          a project before (base) and after (head) a change
packaging/         Windows installer script
docs/              documentation (Russian: docs/ru), screenshots
```

## Related

dag2impact is part of a small set of open tools for data engineers:

* [dag2drawio](https://github.com/Siyavush3/dag2drawio) draws Airflow DAGs and
  SQL lineage as editable draw.io diagrams.
* [ddl2dq](https://github.com/Siyavush3/ddl2dq) makes data quality checks from
  DDL and the pipeline graph.
* **dag2impact** shows what a change breaks before it is merged.

One graph, three tools: the diagram for people, the checks for the database,
the blast radius for the review.

## Contributing

Bug reports with a small before/after sample are the most useful help. See
[CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE)
