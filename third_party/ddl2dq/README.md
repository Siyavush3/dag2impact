# ddl2dq parts (vendored)

The DDL parser and the small JSON/YAML and pipeline graph readers of
[ddl2dq](https://github.com/Siyavush3/ddl2dq) 0.1.0 (commit 3cd6c0a), copied
without changes from `src/core/`: `ddl.*`, `data.*`, `pipeline.*`. MIT license,
see `LICENSE`.

dag2impact uses them to read `CREATE TABLE` / `ALTER TABLE` for ClickHouse,
PostgreSQL and Greenplum, `owners.yml`, and table roles and DAG schedules from
the dag2drawio graph.

To update: copy these files from a newer ddl2dq release and change the version above.
