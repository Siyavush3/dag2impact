<p align="center"><img src="docs/logo.png" width="96" alt="логотип dag2impact"></p>

<h1 align="center">dag2impact</h1>

<p align="center">
Радиус поражения pull request для пайплайнов данных.<br>
Сравнивает два состояния репозитория и показывает, какие изменения DDL, SQL и DAG ломают контракты,<br>
какие цифры начнут считаться по-другому, какие таблицы, витрины и DAG ниже по графу,<br>
кого позвать на ревью и надо ли CI блокировать merge. Или проходит всю историю git.<br>
Офлайн. Ничего не запускается. Настольное приложение и небольшая программа командной строки.
</p>

<p align="center">
<a href="https://github.com/Siyavush3/dag2impact/actions/workflows/ci.yml"><img src="https://github.com/Siyavush3/dag2impact/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
<a href="https://github.com/Siyavush3/dag2impact/releases/latest"><img src="https://img.shields.io/github/v/release/Siyavush3/dag2impact" alt="Релиз"></a>
<a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="MIT"></a>
</p>

<p align="center"><a href="README.md">English</a> · <b>Русский</b> · <a href="docs/ru/README.md">Документация</a></p>

---

![приложение dag2impact: путь ошибки от MR до витрины](docs/images/app-ru-path.png)

## Что делает

В pull request удаляют колонку в staging-таблице. Diff зелёный, ревью
быстрое, а через два дня в 3 часа ночи падает витрина в трёх шагах ниже.
Ревьюер не мог увидеть, что колонку всё ещё читают: читатель лежит в другом
DAG и в другой папке.

dag2impact читает проект до и после изменения и в одном комментарии к pull
request отвечает на пять вопросов:

* **Что изменилось в контрактах.** У каждого изменения DDL есть уровень:
  удалённые таблицы и колонки, более узкие типы, удалённые значения `Enum`,
  новый `NOT NULL`, изменённые `ORDER BY` и `PARTITION BY` **ломают**; более
  широкий тип, новый движок, новое расписание и новая логика SQL требуют
  **внимания**; новые таблицы и Nullable-колонки **безопасны**.
* **Что ниже по графу и как туда дойдёт ошибка.** От каждого изменённого
  файла граф обходится вниз: таблицы и DAG, которые он меняет, промежуточные
  таблицы, DAG, которые их читают, витрины. Приложение и HTML-отчёт рисуют это
  колонками от MR до витрин; нажатие на карточку оставляет только её путь. В
  комментарий к pull request попадают те же пути текстом и диаграммой
  Mermaid, которую рисуют GitHub и GitLab.
* **Какие цифры изменятся.** Ничего не ломается, но `amount - discount`
  становится `amount - discount - bonus`, в `WHERE` появляется ещё одно
  условие или меняется значение `params={"min_ltv": 100}`. Каждая колонка
  каждого `INSERT`, `CREATE TABLE AS` и представления сравнивается вместе с
  CTE и подзапросами, а дальше прослеживается lineage колонок вниз:
  `dm.orders.net_amount` → `mart.daily_revenue.revenue`. Витринам на этом пути
  нужен пересчёт истории (backfill).
* **Что уже сломано.** Удалённая таблица, которую всё ещё читает DAG; колонка,
  которую всё ещё выбирает запрос; значение `Enum`, с которым код всё ещё
  сравнивает. С файлом и строкой.
* **Кого позвать.** Владельцы берутся из `owners.yml` или `CODEOWNERS`.

Тот же анализ работает по **всей истории** ветки (`--history`): каждый коммит
сравнивается с предыдущим, получается хронология ломающих изменений и жизнь
каждой таблицы и колонки: когда `amount` стал `Decimal(12,2)` и в каком коммите.

```
## 🔴 dag2impact: Ломающие изменения

| 🔴 Ломает | 🟡 Внимание | 🟢 Безопасно | Битые связи | Задето таблиц | Витрин | DAG |
|:-:|:-:|:-:|:-:|:-:|:-:|:-:|
| 5 | 6 | 2 | 2 | 8 | 3 | 3 |

### ⛔ Битые связи
- `raw.refunds` удалена, но её всё ещё читают: DAG `load_orders`, `dm.orders`
- колонка `stg.orders.discount` удалена, но всё ещё используется
  - `dags/sql/dm_orders.sql:6` — `o.amount - o.discount AS net_amount,`

### 🧭 Путь от MR
- 🔴 `migrations/V2__orders_channel_and_cleanup.sql` → `raw.refunds` → `dm.orders` ⛔ → DAG `daily_revenue` → **`mart.daily_revenue`**
- 🔴 `migrations/V2__orders_channel_and_cleanup.sql` → `raw.refunds` → `dm.orders` ⛔ → **`mart.customer_ltv`**
- 🟡 `dags/events_daily.py` → **`mart.daily_events`**

<details><summary>Граф</summary> тот же путь диаграммой Mermaid </details>

### Радиус поражения
- 🔴 `raw.orders` · источник · изменено · @data-platform
- 🔴 `stg.orders` · промежуточная · изменено · @data-platform @data-engineering
- 🟡 `dm.orders` · промежуточная · изменено · @data-engineering
  - 🟠 `mart.daily_revenue` · витрина · @finance-analytics @data-engineering
- 🟡 `load_orders` · DAG · `0 3 * * *` · изменено · @data-engineering
  - 🟠 `daily_revenue` · DAG · `@daily` · @data-engineering
...

### 🔁 Пересчитается
| Шаг | Таблица | Колонки | Из |
|:-:|---|---|---|
| 0 | `dm.orders` | все строки | изменено |
| 0 | `mart.daily_events` **витрина** | `users` | изменено |
| 1 | `mart.daily_revenue` **витрина** | все строки | `dm.orders.*` |
```

Весь путь примера, как его рисуют приложение и HTML-отчёт: красные карточки —
ломающие изменения, красная пунктирная — упадёт при запуске, оранжевые — под
угрозой ниже, толстая рамка — витрина.

![Путь от MR до витрин](docs/images/app-ru-path-full.png)

В папку `impact/` пишутся четыре файла:

| Файл | Что это | Где использовать |
|---|---|---|
| `impact.md` | Вердикт, битые связи, пути от MR до витрин с диаграммой Mermaid, таблица изменений, дерево радиуса поражения, колонки к пересчёту, ревьюеры | комментарий к pull request |
| `impact.json` | Те же данные для своих правил | проверка в CI, бот, дашборд |
| `impact.html` | Отчёт с кликабельным графом пути, светлый или тёмный, как в системе | браузер, вики, письмо |
| `impact.drawio` | Радиус поражения схемой: изменённое красное, 1 шаг оранжевое, 2+ шага жёлтое, остальное серое | [draw.io](https://www.drawio.com/) |

<table>
<tr>
<td><img src="docs/images/app-ru-changes.png" alt="Изменения"></td>
<td><img src="docs/images/app-ru-dark.png" alt="Тёмная тема"></td>
</tr>
<tr>
<td align="center">Изменения: двойной клик открывает путь</td>
<td align="center">Путь ошибки, тёмная тема</td>
</tr>
<tr>
<td><img src="docs/images/app-ru-recalc.png" alt="Пересчёт"></td>
<td><img src="docs/images/app-ru-history.png" alt="История"></td>
</tr>
<tr>
<td align="center">Пересчёт: колонки, значения которых изменятся</td>
<td align="center">История: каждый коммит ветки</td>
</tr>
</table>

## Почему это безопасно и легко

* **Ничего не выполняется.** Файлы SQL, DDL и DAG только читаются. Код DAG
  не импортируется и не запускается: не нужны ни Airflow, ни Python, ни база.
* **Без checkout.** С `--repo` оба состояния читаются из объектов git. Рабочая
  копия и ветки не меняются.
* **Ничего не уходит с компьютера.** Нет сетевых запросов, телеметрии и ключей API.
* **Легко.** Ядро на чистом C++17 без сторонних библиотек, приложение на Qt.
  Хватит любого ПК с 4 ГБ памяти.

## Установка

Скачайте файл из [последнего релиза](https://github.com/Siyavush3/dag2impact/releases/latest):

| Система | Файл | Примечание |
|---|---|---|
| Windows 10/11 64-бит | `dag2impact-<вер>-setup-x64.exe` | Установщик: приложение и программа командной строки. По желанию: запись в PATH и пункт «Радиус поражения в dag2impact» в меню папок. Права администратора не нужны. |
| Windows 7/8/10 32-бит | `dag2impact-<вер>-setup-x86.exe` | То же приложение на Qt 5.15 для старых систем. |
| Windows без установки | `dag2impact-<вер>-win64.zip` / `-win32.zip` | Распакуйте и запустите `bin\dag2impact-gui.exe`. |
| Debian / Ubuntu 22.04+ | `dag2impact_<вер>_amd64.deb` | `sudo apt install ./dag2impact_<вер>_amd64.deb` |
| Другой Linux | `dag2impact-<вер>-Linux.tar.gz` | Приложению нужен Qt 6 из дистрибутива. |
| macOS 12+ | `dag2impact-<вер>-Darwin.tar.gz` | `dag2impact.app` и программа командной строки. Intel и Apple Silicon. |
| Только командная строка | `dag2impact-windows-x64.exe`, `dag2impact-linux-x64`, `dag2impact-macos` | Один файл. |

Сборки для Windows содержат Qt и среду выполнения. Для режима git нужен `git` в `PATH`.

## Как пользоваться

### Приложение

1. Запустите **dag2impact**. Выберите **Две папки** и укажите проект до и
   после изменения или перетащите две папки на окно. Или выберите
   **Git-репозиторий** и две ветки, тега или коммита; **Head** может быть и
   рабочей копией с незакоммиченными изменениями.
2. По желанию: файл `owners.yml` или `CODEOWNERS`. По умолчанию берутся файлы из head.
3. Нажмите **Анализировать** (F5).
4. **Изменения**: все изменения с уровнями; выберите строку, чтобы увидеть,
   почему у неё такой уровень и что ниже по графу. **Радиус поражения**:
   дерево и граф. **Пересчёт**: колонки, значения которых изменятся, с формулой
   и тем, откуда они считаются. **Отчёт**: тот же HTML, что `impact.html`.
5. **Скопировать Markdown для PR** кладёт комментарий в буфер обмена.
   **Открыть в draw.io** открывает схему.
6. В режиме git вкладка **История** проходит коммиты ветки: выберите ветку и
   сколько коммитов взять, нажмите **Анализ истории**. Выберите коммит, чтобы
   увидеть его изменения; введите в фильтр таблицу или колонку, чтобы оставить
   только коммиты, которые её меняли, и увидеть всю её жизнь.

Интерфейс на русском и английском (**Язык**), светлая и тёмная темы
(**Тема**). Можно щёлкнуть правой кнопкой по папке git-репозитория в
Проводнике и выбрать **Радиус поражения в dag2impact**.

### Командная строка

```
dag2impact --base ./old --head ./new -o impact/
dag2impact --repo . --base origin/main --head HEAD -f md -o -
dag2impact --repo . --base origin/main --fail-on breaking
dag2impact --repo . --base main --head WORKTREE          # с незакоммиченными изменениями
dag2impact --repo . --history --head main --max-commits 200
dag2impact --repo . --history --base v1.0 --head main     # коммиты после v1.0
```

Попробуйте на примере из репозитория:

```
dag2impact --base examples/base --head examples/head --lang ru
```

```
dag2impact --base ПАПКА --head ПАПКА [параметры]
dag2impact --repo ПАПКА --base РЕВИЗИЯ [--head РЕВИЗИЯ] [параметры]
  --repo ПАПКА          git-репозиторий: оба состояния читаются без checkout
  -x, --exclude ШАБЛОН  пропустить пути (можно несколько раз, * и ?)
  -m, --mode РЕЖИМ      all (по умолчанию), sql или dag: из чего строить граф
  -d, --dialect ИМЯ     clickhouse, postgres или greenplum для DDL без явных признаков
      --max-depth N     идти по графу не дальше N шагов
      --owners ФАЙЛ     owners.yml или CODEOWNERS
  -f, --format СПИСОК   md,json,html,drawio (по умолчанию все четыре)
  -o, --output ПАПКА    папка результата (по умолчанию impact); "-" печатает один формат
      --impact-only     draw.io: на страницах пайплайнов только задетые узлы
      --lang en|ru      язык отчётов
      --fail-on УРОВЕНЬ breaking, warning или never (по умолчанию)
      --history         каждый коммит --head (по умолчанию HEAD) против родителя;
                        --base РЕВИЗИЯ: начать после неё. Пишет history.md/json/html
      --max-commits N   последние N коммитов по первым родителям (50, 0 = все)
```

Код выхода: 0 нет изменений уровня `--fail-on`, 1 ошибка, 2 неверные
параметры, 3 найдены изменения уровня `--fail-on`.

### Комментарий в каждом pull request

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
          fetch-depth: 0          # dag2impact читает базовую ветку из git
      - name: dag2impact
        run: |
          curl -sLo dag2impact https://github.com/Siyavush3/dag2impact/releases/latest/download/dag2impact-linux-x64
          chmod +x dag2impact
          ./dag2impact --repo . --base origin/${{ github.base_ref }} --head HEAD \
                       -f md -o - --lang ru --fail-on breaking > impact.md
      - name: Comment
        if: always()
        run: gh pr comment ${{ github.event.pull_request.number }} --body-file impact.md
        env:
          GH_TOKEN: ${{ github.token }}
```

Задача падает на ломающих изменениях, а комментарий объясняет почему. Для
своих правил читайте `impact.json`: `verdict`, `summary`, `changes`,
`broken_links`, `impacted`, `recalc` и `reviewers`. Больше примеров, в том числе для
GitLab: [docs/ru/ci.md](docs/ru/ci.md). Пересчёт: [docs/ru/recalc.md](docs/ru/recalc.md).
История: [docs/ru/history.md](docs/ru/history.md).

## Уровни

| Уровень | Изменения |
|---|---|
| 🔴 Ломает | Таблица или колонка удалена или переименована. Тип уже или несовместим (`Int64` → `Int32`, `String` → `Int64`, `Decimal(18,2)` → `Decimal(12,2)`, `DateTime` → `Date`). Удалены значения `Enum` или `CHECK`. Добавлен `NOT NULL`, снят `Nullable`. Изменены `ORDER BY`, `PARTITION BY`, `PRIMARY KEY`, `DISTRIBUTED BY`. Любая битая связь. |
| 🟡 Внимание | Тип шире (`Int32` → `Int64`, `varchar(100)` → `varchar(255)`). Сменился движок. Добавлена колонка `NOT NULL` без `DEFAULT`. Изменилось расписание DAG. Изменилась формула колонки. Берутся другие строки (`WHERE`, `JOIN`, `GROUP BY`, `DISTINCT`, `LIMIT`). Колонка больше не заполняется. Изменился параметр или константа DAG, которую использует SQL. Другие изменения логики SQL. Добавлены или удалены задачи. Таблицу больше никто не пишет. |
| 🟢 Безопасно | Новая таблица. Новая Nullable-колонка или колонка с `DEFAULT`. Добавлено значение `Enum`. Изменён комментарий. |

Комментарии, форматирование и порядок операторов не считаются изменением
логики: SQL сравнивается после нормализации. Полная таблица с причиной для
каждого правила: [docs/ru/levels.md](docs/ru/levels.md).

### Что читается

- `CREATE TABLE` для ClickHouse, PostgreSQL и Greenplum и миграции:
  `ALTER TABLE ... ADD / DROP / MODIFY / RENAME COLUMN`, `ALTER COLUMN ... TYPE`,
  `SET / DROP NOT NULL`, `MODIFY ORDER BY`, `RENAME TO`, `RENAME TABLE`,
  `DROP TABLE`, `COMMENT ON`. Скрипты применяются по порядку файлов, так что
  схема получается такой, какой она будет после всех миграций.
- Файлы SQL и SQL внутри кода DAG: какие таблицы читает и пишет каждый запрос,
  а для `INSERT ... SELECT`, `CREATE TABLE ... AS`, представлений и
  материализованных представлений ClickHouse ещё и как считается каждая
  колонка: CTE и подзапросы подставляются, алиасы таблиц не важны.
- Параметры: Jinja `{{ params.x }}` в SQL, `params={...}` и константы верхнего
  уровня в коде DAG.
- DAG Airflow: задачи, зависимости, расписания, `ExternalTaskSensor`, datasets.

## Владельцы: owners.yml

```yaml
owners:
  raw.*: "@data-platform"
  dm.*: "@data-engineering"
  mart.daily_revenue: ["@finance-analytics", "@bi"]
  dag:events_*: "@product-analytics"        # DAG
  dags/finance/: "@finance"                 # пути (со знаком '/' это путь)
```

`owners.yml`, `.dag2impact/owners.yml` и `CODEOWNERS` (в корне, `.github/`,
`docs/` или `.gitlab/`) ищутся в состоянии head. `--owners ФАЙЛ` задаёт файл
явно. Если есть оба, `owners.yml` даёт владельцев таблиц и DAG, а `CODEOWNERS`
владельцев изменённых файлов.

## Ограничения

- Граф строится статическим анализом (см.
  [dag2drawio](https://github.com/Siyavush3/dag2drawio)). Таблиц, имена
  которых собираются из переменных во время выполнения, в нём может не быть.
- Использование колонки ищется по имени в коде, который читает таблицу.
  Колонка с частым именем может дать ложную битую связь, а `SELECT *` скрывает
  настоящую.
- Lineage колонок строится по спискам SELECT. Колонка, переданная через
  `SELECT *`, функция, внутрь которой не видно (UDF, макрос), или SQL, который
  собирается во время выполнения, могут быть пропущены; колонка без имени
  таблицы в join может указывать на несколько таблиц.
- Программа не знает ваших данных. Изменение типа, безопасное для ваших
  значений, всё равно оценивается по типу.

## Сборка из исходников

Нужны CMake 3.16+ и компилятор C++17 (MSVC 2019+, GCC 9+, Clang 9+, MinGW-w64 с GCC 9+).
Приложению нужен Qt 6 (или Qt 5.15) с модулем Widgets. Без Qt собирается
только программа командной строки.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release      # при необходимости -DCMAKE_PREFIX_PATH=<папка Qt>
cmake --build build --config Release
ctest --test-dir build -C Release
cmake --install build --prefix ./dist      # в Windows и macOS копирует Qt рядом с приложением
```

Параметры CMake: `DAG2IMPACT_BUILD_GUI`, `DAG2IMPACT_BUILD_TESTS`, `DAG2IMPACT_STATIC_RUNTIME`,
`DAG2IMPACT_DEPLOY_QT`, `DAG2IMPACT_WIN_RESOURCES`. Все включены по умолчанию.

Установщик для Windows собирается [Inno Setup 6](https://jrsoftware.org/isinfo.php):

```
iscc /DAppVersion=0.1.0 /DArch=x64 /DSourceDir=%CD%\dist packaging\windows\dag2impact.iss
```

### Структура проекта

```
src/core/          состояния (папки, git), схема, diff, логика колонок, радиус поражения, история, отчёты, draw.io
src/cli/           программа командной строки
src/gui/           настольное приложение (Qt Widgets)
third_party/       ядро dag2drawio (анализ DAG и SQL) и парсер DDL из ddl2dq, без изменений
tests/             модульные тесты (фреймворк не нужен)
examples/          проект до (base) и после (head) изменения
packaging/         скрипт установщика для Windows
docs/              документация (docs/ru), скриншоты
```

## Связанные проекты

dag2impact входит в небольшой набор открытых инструментов для дата-инженеров:

* [dag2drawio](https://github.com/Siyavush3/dag2drawio) рисует DAG Airflow и
  lineage SQL редактируемыми схемами draw.io.
* [ddl2dq](https://github.com/Siyavush3/ddl2dq) делает проверки качества
  данных из DDL и графа пайплайнов.
* **dag2impact** показывает, что сломает изменение, до merge.

Один граф, три инструмента: схема для людей, проверки для базы, радиус
поражения для ревью.

## Участие

Самая полезная помощь: сообщение об ошибке с небольшим примером «до и после».
См. [CONTRIBUTING.md](CONTRIBUTING.md).

## Лицензия

[MIT](LICENSE)
