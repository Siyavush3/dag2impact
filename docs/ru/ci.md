# dag2impact в CI

## GitHub Actions: комментарий и проверка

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
          fetch-depth: 0
      - name: dag2impact
        run: |
          curl -sLo dag2impact https://github.com/Siyavush3/dag2impact/releases/latest/download/dag2impact-linux-x64
          chmod +x dag2impact
          ./dag2impact --repo . --base origin/${{ github.base_ref }} --head HEAD \
                       -o impact --lang ru --fail-on breaking
      - name: Comment
        if: always()
        run: gh pr comment ${{ github.event.pull_request.number }} --body-file impact/impact.md
        env:
          GH_TOKEN: ${{ github.token }}
      - uses: actions/upload-artifact@v4
        if: always()
        with:
          name: impact
          path: impact/
```

* `fetch-depth: 0` нужен, чтобы в клоне была базовая ветка.
* `--fail-on breaking` возвращает код 3, задача падает, но файлы уже записаны,
  поэтому шаги с `if: always()` публикуют комментарий и схему.
* В артефакте лежат `impact.drawio` и `impact.html`.

## GitLab CI

```yaml
blast-radius:
  stage: test
  rules:
    - if: $CI_PIPELINE_SOURCE == "merge_request_event"
  variables:
    GIT_DEPTH: 0
  script:
    - curl -sLo dag2impact https://github.com/Siyavush3/dag2impact/releases/latest/download/dag2impact-linux-x64
    - chmod +x dag2impact
    - git fetch origin "$CI_MERGE_REQUEST_TARGET_BRANCH_NAME"
    - ./dag2impact --repo . --base "origin/$CI_MERGE_REQUEST_TARGET_BRANCH_NAME" --head HEAD -o impact --lang ru --fail-on breaking
  artifacts:
    when: always
    paths: [impact/]
```

## Свои правила по impact.json

```json
{
  "verdict": "breaking",
  "summary": {"breaking": 5, "warning": 4, "safe": 2, "broken_links": 2,
              "impacted_tables": 7, "impacted_finals": 2, "impacted_dags": 3, "changed_files": 6},
  "changes": [{"level": "breaking", "kind": "column_dropped", "object": "tbl:stg.orders",
               "table": "stg.orders", "column": "discount", "file": "ddl/warehouse.sql:37", ...}],
  "broken_links": [...],
  "impacted": [{"id": "tbl:mart.daily_revenue", "kind": "table", "role": "final", "hop": 1,
                "level": "warning", "owners": ["@finance-analytics"], ...}],
  "reviewers": [{"owner": "@finance-analytics", "reasons": ["mart.daily_revenue"]}]
}
```

Например, блокировать merge, если задеты витрины, даже при уровне «внимание»:

```sh
python3 - <<'PY'
import json, sys
r = json.load(open("impact/impact.json"))
finals = [i["name"] for i in r["impacted"] if i["role"] == "final" and i["level"] != "safe"]
if finals:
    print("Задеты витрины:", ", ".join(finals))
    sys.exit(1)
PY
```

Значения `kind` у изменений: `table_added`, `table_dropped`, `table_renamed`,
`column_added`, `column_dropped`, `column_renamed`, `type_changed`,
`not_null_added`, `nullable_added`, `values_removed`, `values_added`,
`order_by_changed`, `partition_by_changed`, `primary_key_changed`,
`distributed_by_changed`, `unique_changed`, `check_changed`, `engine_changed`,
`comment_changed`, `sql_logic_changed`, `column_logic_changed`, `rows_changed`,
`param_changed`, `sql_file_added`, `sql_file_removed`, `dag_added`, `dag_removed`,
`dag_changed`, `schedule_changed`, `table_not_written`.

Массив `recalc` перечисляет колонки, значения которых изменятся: `table`,
`column` (пусто и `all_rows: true`, если меняется набор строк), `hop`, `via`
(из какой колонки пришло изменение), `expr`, `file`, `causes`. В `summary`
есть `recalc_tables` и `recalc_finals`. Пример правила: требовать метку
`backfill` в PR, если `recalc_finals > 0`.

## История ветки в CI

```
dag2impact --repo . --history --base origin/main~50 --head origin/main -o history
```

Пишет `history.md`, `history.json` и `history.html`; подробнее в [history.md](history.md).

## Локально перед push

```
dag2impact --repo . --base origin/main --head WORKTREE -f md -o -
```

`WORKTREE` берёт файлы с диска, вместе с незакоммиченными изменениями.
