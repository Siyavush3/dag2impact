// SPDX-License-Identifier: MIT
// Unit tests without a framework: run the binary, a non-zero exit code means failure.
#include <algorithm>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "columns.hpp"
#include "diff.hpp"
#include "drawio.hpp"
#include "history.hpp"
#include "impact.hpp"
#include "path.hpp"
#include "report.hpp"
#include "runner.hpp"
#include "schema.hpp"
#include "snapshot.hpp"
#include "textutil.hpp"
#include "util.hpp"

using namespace imp;

namespace imp {
std::ostream& operator<<(std::ostream& os, Level l) { return os << levelName(l); }
}  // namespace imp

namespace {

int gFailures = 0;
int gChecks = 0;
std::string gTest;

#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        ++gChecks;                                                                                    \
        if (!(cond)) {                                                                                \
            ++gFailures;                                                                              \
            std::cerr << "FAIL [" << gTest << "] " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; \
        }                                                                                             \
    } while (0)

#define CHECK_EQ(a, b)                                                                                 \
    do {                                                                                               \
        ++gChecks;                                                                                     \
        auto va_ = (a);                                                                                \
        auto vb_ = (b);                                                                                \
        if (!(va_ == vb_)) {                                                                           \
            ++gFailures;                                                                               \
            std::cerr << "FAIL [" << gTest << "] " << __FILE__ << ":" << __LINE__ << ": " #a " == " #b \
                      << "\n    got: " << va_ << "\n    expected: " << vb_ << "\n";                    \
        }                                                                                              \
    } while (0)

#define CHECK_HAS(text, part)                                                                                     \
    do {                                                                                                          \
        ++gChecks;                                                                                                \
        std::string t_ = (text);                                                                                  \
        std::string p_ = (part);                                                                                  \
        if (t_.find(p_) == std::string::npos) {                                                                   \
            ++gFailures;                                                                                          \
            std::cerr << "FAIL [" << gTest << "] " << __FILE__ << ":" << __LINE__ << ": missing \"" << p_ << "\"" \
                      << "\n--- in:\n" << t_ << "\n---\n";                                                        \
        }                                                                                                         \
    } while (0)

#define CHECK_NOT_HAS(text, part)                                                                           \
    do {                                                                                                    \
        ++gChecks;                                                                                          \
        std::string t_ = (text);                                                                            \
        std::string p_ = (part);                                                                            \
        if (t_.find(p_) != std::string::npos) {                                                             \
            ++gFailures;                                                                                    \
            std::cerr << "FAIL [" << gTest << "] " << __FILE__ << ":" << __LINE__ << ": unexpected \"" << p_ \
                      << "\"\n";                                                                            \
        }                                                                                                   \
    } while (0)

struct TestCase {
    const char* name;
    std::function<void()> fn;
};

std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}

struct Register {
    Register(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

#define TEST(name)                           \
    void test_##name();                      \
    Register reg_##name(#name, test_##name); \
    void test_##name()

using Files = std::map<std::string, std::string>;

Snapshot snap(const Files& files, const std::string& label = "s") {
    Snapshot s;
    s.label = label;
    for (const auto& kv : files) {
        if (isOwnersPath(kv.first)) {
            s.ownerPaths.push_back(kv.first);
            s.ownerFiles.push_back(kv.second);
            continue;
        }
        d2d::SourceFile f;
        f.path = kv.first;
        f.absPath = "/virtual/" + label + "/" + kv.first;
        f.isSql = isSqlPath(kv.first);
        f.text = kv.second;
        s.files.push_back(f);
    }
    std::sort(s.files.begin(), s.files.end(),
              [](const d2d::SourceFile& a, const d2d::SourceFile& b) { return a.path < b.path; });
    return s;
}

std::vector<Change> schemaDiff(const std::string& before, const std::string& after) {
    Schema b = buildSchema(snap({{"ddl.sql", before}}, "b"));
    Schema h = buildSchema(snap({{"ddl.sql", after}}, "h"));
    return diffSchemas(b, h).changes;
}

const Change* findChange(const std::vector<Change>& cs, ChangeKind k, const std::string& column = "") {
    for (const auto& c : cs) {
        if (c.kind == k && (column.empty() || c.column == column)) return &c;
    }
    return nullptr;
}

Level typeLevel(const std::string& a, const std::string& b, dq::Dialect d = dq::Dialect::ClickHouse) {
    dq::Column x, y;
    x.name = y.name = "c";
    x.type = a;
    y.type = b;
    std::string note;
    return typeChangeLevel(x, y, d, note);
}

const char* const kCh = R"(
CREATE TABLE raw.orders
(
    id UInt64,
    amount Decimal(18, 2),
    status Enum8('new' = 1, 'paid' = 2),
    comment String
)
ENGINE = MergeTree
PARTITION BY toYYYYMM(created)
ORDER BY id;
)";

// raw.orders -> stg.orders (SQL file of a DAG) -> dm.revenue (another DAG)
Files project() {
    return {
        {"ddl/tables.sql", R"(
CREATE TABLE raw.orders (id UInt64, amount Decimal(18, 2), status String, note String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE stg.orders (id UInt64, amount Decimal(18, 2), status String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE dm.revenue (day Date, revenue Decimal(18, 2)) ENGINE = MergeTree ORDER BY day;
)"},
        {"dags/sql/stg_orders.sql", "INSERT INTO stg.orders SELECT id, amount, status FROM raw.orders;\n"},
        {"dags/load.py", R"(from airflow import DAG
from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator
with DAG(dag_id="load", schedule="0 3 * * *") as dag:
    stg = SQLExecuteQueryOperator(task_id="stg_orders", sql="sql/stg_orders.sql")
)"},
        {"dags/calendar.py", R"(from airflow import DAG
from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator
with DAG(dag_id="calendar", schedule="@monthly") as dag:
    c = SQLExecuteQueryOperator(task_id="days", sql="INSERT INTO ref.days SELECT toDate(ts) FROM raw.clicks")
)"},
        {"dags/revenue.py", R"(from airflow import DAG
from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator
with DAG(dag_id="revenue", schedule="@daily") as dag:
    r = SQLExecuteQueryOperator(task_id="build", sql="INSERT INTO dm.revenue SELECT today(), sum(amount) FROM stg.orders")
)"},
    };
}

// remove_all fails on read-only files (git objects on Windows): make them writable first.
void removeTree(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(root, ec)) return;
    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, ec);
    }
    fs::remove_all(root, ec);
}

Analysis run(const Files& base, const Files& head, int maxDepth = 0) {
    ImpactOptions o;
    o.maxDepth = maxDepth;
    return analyze(snap(base, "base"), snap(head, "head"), o);
}

}  // namespace

// ---------------------------------------------------------------------------

TEST(levels) {
    Level l;
    CHECK(parseLevel("breaking", l) && l == Level::Breaking);
    CHECK(parseLevel("RED", l) && l == Level::Breaking);
    CHECK(parseLevel("warning", l) && l == Level::Warning);
    CHECK(parseLevel("safe", l) && l == Level::Safe);
    CHECK(!parseLevel("maybe", l));
    CHECK(Level::Breaking > Level::Warning && Level::Warning > Level::Safe);
}

TEST(text_helpers) {
    CHECK(globMatch("dm.*", "dm.orders"));
    CHECK(globMatch("DM.*", "dm.orders"));
    CHECK(!globMatch("dm.*", "stg.orders"));
    CHECK(globMatch("*.sql", "a/b/c.sql"));
    CHECK(pathPatternMatch("/dags/", "dags/x.py"));
    CHECK(pathPatternMatch("*.sql", "deep/dir/x.sql"));
    CHECK(!pathPatternMatch("/dags/", "other/dags2/x.py"));
    auto ps = splitSql("-- c; not a split\nSELECT 'a;b';\n/* ; */ CREATE OR REPLACE TABLE x (a int);\n");
    CHECK_EQ(ps.size(), static_cast<size_t>(2));
    if (ps.size() == 2) {
        CHECK_EQ(ps[1].first, std::string("CREATE TABLE"));
        CHECK_EQ(ps[1].line, 3);
    }
    CHECK(isSqlPath("a/b.sql"));
    CHECK(isPythonPath("dags/x.py"));
    CHECK(isOwnersPath("owners.yml"));
    CHECK(isOwnersPath(".github/CODEOWNERS"));
    CHECK(!isOwnersPath("src/owners.py"));
}

TEST(type_rules) {
    CHECK_EQ(typeLevel("Int32", "Int64"), Level::Warning);
    CHECK_EQ(typeLevel("Int64", "Int32"), Level::Breaking);
    CHECK_EQ(typeLevel("UInt32", "Int32"), Level::Breaking);
    CHECK_EQ(typeLevel("UInt32", "Int64"), Level::Warning);
    CHECK_EQ(typeLevel("String", "Int64"), Level::Breaking);
    CHECK_EQ(typeLevel("Float32", "Float64"), Level::Warning);
    CHECK_EQ(typeLevel("Decimal(18, 2)", "Decimal(12, 2)"), Level::Breaking);
    CHECK_EQ(typeLevel("Decimal(12, 2)", "Decimal(18, 2)"), Level::Warning);
    CHECK_EQ(typeLevel("Date", "DateTime"), Level::Warning);
    CHECK_EQ(typeLevel("DateTime", "Date"), Level::Breaking);
    CHECK_EQ(typeLevel("String", "LowCardinality(String)"), Level::Safe);
    CHECK_EQ(typeLevel("varchar(100)", "varchar(255)", dq::Dialect::Postgres), Level::Warning);
    CHECK_EQ(typeLevel("varchar(255)", "varchar(100)", dq::Dialect::Postgres), Level::Breaking);
    CHECK_EQ(typeLevel("int4", "int8", dq::Dialect::Postgres), Level::Warning);
    CHECK_EQ(typeLevel("bigint", "integer", dq::Dialect::Postgres), Level::Breaking);
    CHECK_EQ(typeLevel("Enum8('a' = 1)", "String"), Level::Warning);
    CHECK_EQ(typeLevel("String", "Enum8('a' = 1)"), Level::Breaking);
}

TEST(diff_columns) {
    std::string after = R"(
CREATE TABLE raw.orders
(
    id UInt64,
    amount Decimal(12, 2),
    status Enum8('new' = 1),
    created Nullable(DateTime),
    channel String DEFAULT 'web'
)
ENGINE = MergeTree
PARTITION BY toYYYYMM(created)
ORDER BY id;
)";
    auto cs = schemaDiff(kCh, after);
    const Change* drop = findChange(cs, ChangeKind::ColumnDropped, "comment");
    CHECK(drop && drop->level == Level::Breaking);
    const Change* type = findChange(cs, ChangeKind::TypeChanged, "amount");
    CHECK(type && type->level == Level::Breaking);
    const Change* en = findChange(cs, ChangeKind::EnumValuesRemoved, "status");
    CHECK(en && en->level == Level::Breaking);
    if (en) CHECK_HAS(en->before, "paid");
    const Change* nn = findChange(cs, ChangeKind::ColumnAdded, "created");
    CHECK(nn && nn->level == Level::Safe);
    const Change* df = findChange(cs, ChangeKind::ColumnAdded, "channel");
    CHECK(df && df->level == Level::Safe);
    if (df) CHECK_EQ(df->file, std::string("ddl.sql:8"));
}

TEST(diff_table_level) {
    std::string after = R"(
CREATE TABLE raw.orders
(
    id UInt64,
    amount Decimal(18, 2),
    status Enum8('new' = 1, 'paid' = 2, 'done' = 3),
    comment String COMMENT 'free text'
)
ENGINE = ReplacingMergeTree
PARTITION BY toDate(created)
ORDER BY (id, status);
CREATE TABLE raw.new_one (id UInt64) ENGINE = MergeTree ORDER BY id;
)";
    auto cs = schemaDiff(kCh, after);
    const Change* ord = findChange(cs, ChangeKind::OrderByChanged);
    CHECK(ord && ord->level == Level::Breaking);
    const Change* part = findChange(cs, ChangeKind::PartitionByChanged);
    CHECK(part && part->level == Level::Breaking);
    const Change* eng = findChange(cs, ChangeKind::EngineChanged);
    CHECK(eng && eng->level == Level::Warning);
    const Change* add = findChange(cs, ChangeKind::EnumValuesAdded, "status");
    CHECK(add && add->level == Level::Safe);
    const Change* com = findChange(cs, ChangeKind::CommentChanged, "comment");
    CHECK(com && com->level == Level::Safe);
    const Change* nt = findChange(cs, ChangeKind::TableAdded);
    CHECK(nt && nt->level == Level::Safe);
}

TEST(diff_postgres_not_null) {
    std::string before = "CREATE TABLE crm.c (id bigint PRIMARY KEY, email text, phone text);";
    std::string after =
        "CREATE TABLE crm.c (id bigint PRIMARY KEY, email text NOT NULL, phone text, code text NOT NULL, "
        "seg text NOT NULL DEFAULT 'x');";
    auto cs = schemaDiff(before, after);
    const Change* nn = findChange(cs, ChangeKind::NullableRemoved, "email");
    CHECK(nn && nn->level == Level::Breaking);
    const Change* code = findChange(cs, ChangeKind::ColumnAdded, "code");
    CHECK(code && code->level == Level::Warning);
    const Change* seg = findChange(cs, ChangeKind::ColumnAdded, "seg");
    CHECK(seg && seg->level == Level::Safe);
}

TEST(alter_and_drop_scripts) {
    std::string base = "CREATE TABLE s.a (id int, x int);\nCREATE TABLE s.b (id int);\nCREATE TABLE s.c (id int);\n";
    Schema b = buildSchema(snap({{"ddl.sql", base}}, "b"));
    Schema h = buildSchema(snap({{"ddl.sql", base},
                                 {"migrations/V2.sql",
                                  "ALTER TABLE s.a ADD COLUMN y text;\nALTER TABLE s.a DROP COLUMN x;\n"
                                  "DROP TABLE IF EXISTS s.b;\nALTER TABLE s.c RENAME TO d;\n"}},
                                "h"));
    CHECK(h.find("s.b") == nullptr);
    CHECK(h.dropped.count("s.b") == 1);
    CHECK(h.find("s.d") != nullptr);
    auto cs = diffSchemas(b, h).changes;
    const Change* y = findChange(cs, ChangeKind::ColumnAdded, "y");
    CHECK(y && y->level == Level::Safe);
    if (y) CHECK_EQ(y->file, std::string("migrations/V2.sql:1"));
    const Change* x = findChange(cs, ChangeKind::ColumnDropped, "x");
    CHECK(x && x->level == Level::Breaking);
    if (x) CHECK_EQ(x->file, std::string("migrations/V2.sql:2"));
    const Change* dr = findChange(cs, ChangeKind::TableDropped);
    CHECK(dr && dr->table == "s.b");
    const Change* rn = findChange(cs, ChangeKind::TableRenamed);
    CHECK(rn && rn->level == Level::Breaking);
}

TEST(no_changes) {
    Analysis a = run(project(), project());
    CHECK(a.changes.empty());
    CHECK(a.impacted.empty());
    CHECK_EQ(a.verdict, Level::Safe);
    ReportOptions ro;
    ro.base = "main";
    ro.head = "feature";
    CHECK_HAS(renderMarkdown(a, ro), "No changes");
}

TEST(blast_radius_hops) {
    Files head = project();
    head["ddl/tables.sql"] = R"(
CREATE TABLE raw.orders (id UInt64, amount Decimal(18, 2), status String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE stg.orders (id UInt64, amount Decimal(18, 2), status String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE dm.revenue (day Date, revenue Decimal(18, 2)) ENGINE = MergeTree ORDER BY day;
)";
    Analysis a = run(project(), head);
    CHECK_EQ(a.verdict, Level::Breaking);
    const Impacted* raw = a.impact("tbl:raw.orders");
    CHECK(raw && raw->hop == 0);
    const Impacted* stg = a.impact("tbl:stg.orders");
    CHECK(stg && stg->hop >= 1);
    const Impacted* dm = a.impact("tbl:dm.revenue");
    CHECK(dm && dm->hop > (stg ? stg->hop : 0));
    if (dm) CHECK_EQ(dm->level, Level::Breaking);
    const Entity* rev = a.entity("tbl:dm.revenue");
    CHECK(rev && rev->role == "final");
    CHECK_EQ(a.affectedFinals(), 1);
    CHECK(a.affectedDags() >= 1);

    Analysis lim = run(project(), head, 1);
    CHECK(lim.impact("tbl:dm.revenue") == nullptr);
}

TEST(broken_links) {
    Files head = project();
    head["ddl/tables.sql"] = R"(
CREATE TABLE raw.orders (id UInt64, amount Decimal(18, 2), note String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE stg.orders (id UInt64, amount Decimal(18, 2), status String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE dm.revenue (day Date, revenue Decimal(18, 2)) ENGINE = MergeTree ORDER BY day;
)";
    head["migrations/V9.sql"] = "DROP TABLE stg.orders;\n";
    Analysis a = run(project(), head);
    bool dropped = false, column = false;
    for (const auto& b : a.broken) {
        if (b.reason == "dropped" && b.table == "tbl:stg.orders") dropped = !b.readers.empty();
        if (b.reason == "column" && b.column == "status") {
            column = true;
            CHECK(!b.uses.empty());
            if (!b.uses.empty()) CHECK_HAS(b.uses[0].file, "dags/sql/stg_orders.sql:1");
        }
    }
    CHECK(dropped);
    CHECK(column);
    CHECK_EQ(a.verdict, Level::Breaking);
}

const Recalc* findRecalc(const Analysis& a, const std::string& id, const std::string& column) {
    for (const auto& r : a.recalc) {
        if (r.table == id && r.column == column) return &r;
    }
    return nullptr;
}

TEST(column_parser) {
    auto w = parseWrites(
        "INSERT INTO dm.x (id, total) WITH o AS (SELECT id, amount * 2 AS gross FROM stg.orders WHERE ok = 1)\n"
        "SELECT o.id, sum(o.gross) FROM o GROUP BY o.id;\n"
        "CREATE MATERIALIZED VIEW mv TO mart.d AS SELECT toDate(ts) AS d, uniqExact(u) users FROM raw.e GROUP BY d;\n"
        "INSERT INTO t2 SELECT * FROM raw.a;\n"
        "CREATE TABLE plain (a Int32) ENGINE = Memory;\n",
        "x.sql");
    CHECK_EQ(w.size(), static_cast<size_t>(3));
    if (w.size() == 3) {
        CHECK_EQ(w[0].target, std::string("dm.x"));
        CHECK_EQ(w[0].columns.size(), static_cast<size_t>(2));
        if (w[0].columns.size() == 2) {
            CHECK_EQ(w[0].columns[1].name, std::string("total"));
            CHECK_HAS(w[0].columns[1].resolved, "amount * 2");
            CHECK(!w[0].columns[1].refs.empty() && w[0].columns[1].refs[0].column == "amount");
        }
        CHECK_HAS(w[0].rowKey, "ok=1");  // the CTE filter belongs to the rows
        CHECK_EQ(w[1].target, std::string("mart.d"));
        CHECK(w[1].columns.size() == 2 && w[1].columns[1].name == "users");
        CHECK(w[2].positional && !w[2].starFrom.empty());
    }
    CHECK_EQ(normalizeExpr("SUM( o.Amount )  *  2"), normalizeExpr("sum(amount)*2"));
    auto prm = templateParams("x > {{ params.min_amount }} and d = '{{ ds }}'");
    CHECK(std::find(prm.begin(), prm.end(), "params.min_amount") != prm.end());
}

TEST(column_logic) {
    Files base = project();
    base["ddl/dm.sql"] = "CREATE TABLE dm.customers (id UInt64, total Decimal(18, 2), cnt UInt64) ENGINE = MergeTree ORDER BY id;\n";
    base["dags/sql/dm.sql"] =
        "INSERT INTO dm.customers (id, total, cnt)\n"
        "WITH o AS (SELECT id, amount * 2 AS gross FROM stg.orders)\n"
        "SELECT id, sum(gross) AS total, count() AS cnt FROM o GROUP BY id;\n"
        "INSERT INTO mart.top (id, total) SELECT id, total FROM dm.customers WHERE total > 10;\n"
        "INSERT INTO mart.cnt (id, cnt) SELECT id, cnt FROM dm.customers;\n";
    // The formula inside the CTE changes.
    Files head = base;
    head["dags/sql/dm.sql"] = d2d::replaceAll(base["dags/sql/dm.sql"], "amount * 2", "amount * 3");
    Analysis a = run(base, head);
    const Change* f = findChange(a.changes, ChangeKind::ColumnLogicChanged, "total");
    CHECK(f && f->level == Level::Warning);
    if (f) {
        CHECK_HAS(f->before, "amount * 2");
        CHECK_HAS(f->after, "amount * 3");
    }
    CHECK(findChange(a.changes, ChangeKind::ColumnLogicChanged, "cnt") == nullptr);
    CHECK(findChange(a.changes, ChangeKind::SqlLogicChanged) == nullptr);
    const Recalc* top = findRecalc(a, "tbl:mart.top", "total");
    CHECK(top && top->hop == 1);
    if (top) CHECK_EQ(top->via, std::string("dm.customers.total"));
    CHECK(findRecalc(a, "tbl:mart.top", "") != nullptr);  // WHERE total > 10: other rows
    CHECK(findRecalc(a, "tbl:mart.cnt", "cnt") == nullptr);
    CHECK(findRecalc(a, "tbl:mart.cnt", "") == nullptr);
    std::string md = renderMarkdown(a, ReportOptions());
    CHECK_HAS(md, "Will recalculate");
    CHECK_HAS(renderJsonReport(a, ReportOptions()), "\"recalc\": [");

    // Only case, spaces and aliases differ.
    Files same = base;
    same["dags/sql/dm.sql"] = d2d::replaceAll(base["dags/sql/dm.sql"], "sum(gross) AS total", "SUM( gross )   total");
    Analysis b = run(base, same);
    CHECK(findChange(b.changes, ChangeKind::ColumnLogicChanged) == nullptr);
    CHECK(findChange(b.changes, ChangeKind::RowSetChanged) == nullptr);
    CHECK(b.recalc.empty());

    // A column that is no longer filled.
    Files less = base;
    less["dags/sql/dm.sql"] = d2d::replaceAll(d2d::replaceAll(base["dags/sql/dm.sql"], "(id, total, cnt)", "(id, total)"),
                                              ", count() AS cnt FROM o", " FROM o");
    Analysis c = run(base, less);
    const Change* gone = findChange(c.changes, ChangeKind::ColumnLogicChanged, "cnt");
    CHECK(gone && gone->after.empty());
    if (gone) CHECK_HAS(gone->note, "no longer filled");
    CHECK(findRecalc(c, "tbl:mart.cnt", "cnt") != nullptr);
}

TEST(param_changed) {
    auto dag = [](const std::string& v) {
        return "from airflow import DAG\n"
               "from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator\n"
               "with DAG(dag_id=\"big\", schedule=\"@daily\") as dag:\n"
               "    t = SQLExecuteQueryOperator(\n"
               "        task_id=\"big\",\n"
               "        sql=\"INSERT INTO dm.big SELECT id, amount FROM stg.orders WHERE amount > {{ params.min_amount }}\",\n"
               "        params={\"min_amount\": " + v + "},\n"
               "    )\n";
    };
    Files base = project(), head = project();
    base["dags/big.py"] = dag("5");
    head["dags/big.py"] = dag("10");
    Analysis a = run(base, head);
    const Change* p = findChange(a.changes, ChangeKind::ParamChanged, "params.min_amount");
    CHECK(p && p->level == Level::Warning);
    if (p) {
        CHECK_EQ(p->before, std::string("5"));
        CHECK_EQ(p->after, std::string("10"));
        CHECK_HAS(p->table, "dm.big");
    }
    CHECK(findRecalc(a, "tbl:dm.big", "") != nullptr);
    CHECK(findChange(a.changes, ChangeKind::DagChanged) == nullptr);  // told by the parameter
    CHECK(a.impact("tbl:dm.big") != nullptr);
}

TEST(not_written_any_more) {
    Files head = project();
    head.erase("dags/sql/stg_orders.sql");
    head["dags/load.py"] = R"(from airflow import DAG
from airflow.operators.empty import EmptyOperator
with DAG(dag_id="load", schedule="0 3 * * *") as dag:
    noop = EmptyOperator(task_id="noop")
)";
    Analysis a = run(project(), head);
    CHECK(findChange(a.changes, ChangeKind::SqlFileRemoved) != nullptr);
    CHECK(findChange(a.changes, ChangeKind::TableNoLongerWritten) != nullptr);
    bool notWritten = false;
    for (const auto& b : a.broken) notWritten = notWritten || (b.reason == "not_written" && b.table == "tbl:stg.orders");
    CHECK(notWritten);
}

TEST(sql_logic_and_schedule) {
    Files head = project();
    head["dags/sql/stg_orders.sql"] =
        "-- only paid orders\nINSERT INTO stg.orders SELECT id, amount, status FROM raw.orders WHERE status = 'paid';\n";
    head["dags/revenue.py"] = d2d::replaceAll(head["dags/revenue.py"], "@daily", "@weekly");
    Analysis a = run(project(), head);
    // A new WHERE: told as other rows, not as a whole file.
    const Change* rows = findChange(a.changes, ChangeKind::RowSetChanged);
    CHECK(rows && rows->level == Level::Warning);
    if (rows) CHECK_HAS(rows->after, "status = 'paid'");
    CHECK(findChange(a.changes, ChangeKind::SqlLogicChanged) == nullptr);
    const Change* sch = findChange(a.changes, ChangeKind::ScheduleChanged);
    CHECK(sch && sch->level == Level::Warning);
    if (sch) {
        CHECK_EQ(sch->before, std::string("@daily"));
        CHECK_HAS(sch->note, "less often");
    }
    CHECK(findChange(a.changes, ChangeKind::DagChanged) == nullptr);  // the schedule line only
    CHECK_EQ(a.verdict, Level::Warning);
    CHECK(a.impact("tbl:stg.orders") != nullptr);
    CHECK(a.impact("tbl:dm.revenue") != nullptr);

    // Only a comment and whitespace: not a logic change.
    Files same = project();
    same["dags/sql/stg_orders.sql"] = "-- comment\nINSERT INTO stg.orders\n  SELECT id, amount, status\n  FROM raw.orders;\n";
    Analysis b = run(project(), same);
    CHECK(findChange(b.changes, ChangeKind::SqlLogicChanged) == nullptr);
}

TEST(owners) {
    Files base = project();
    Files head = project();
    head["ddl/tables.sql"] = d2d::replaceAll(head["ddl/tables.sql"], "note String", "note Int32");
    std::string owners = "owners:\n  raw.*: \"@platform\"\n  dm.revenue: [\"@finance\", \"@bi\"]\n  dag:load: \"@loaders\"\n";
    head["owners.yml"] = owners;
    head[".github/CODEOWNERS"] = "/ddl/ @ddl-owners\n";
    Analysis a = run(base, head);
    auto has = [&](const std::string& who) {
        for (const auto& r : a.reviewers) {
            if (r.owner == who) return true;
        }
        return false;
    };
    CHECK(has("@platform"));
    CHECK(has("@finance"));
    CHECK(has("@bi"));
    CHECK(has("@ddl-owners"));
    auto it = a.ownersOf.find("tbl:dm.revenue");
    CHECK(it != a.ownersOf.end());
}

TEST(reports) {
    Files head = project();
    head["ddl/tables.sql"] = d2d::replaceAll(head["ddl/tables.sql"], "note String", "note Int32");
    Analysis a = run(project(), head);
    ReportOptions ro;
    ro.base = "main";
    ro.head = "feature";
    ro.version = "test";
    std::string md = renderMarkdown(a, ro);
    CHECK_HAS(md, "Breaking");
    CHECK_HAS(md, "`main` → `feature`");
    CHECK_HAS(md, "`raw.orders`");
    CHECK_HAS(md, "dm.revenue");
    ro.lang = "ru";
    CHECK_HAS(renderMarkdown(a, ro), "Ломающие изменения");
    ro.lang = "en";
    std::string js = renderJsonReport(a, ro);
    CHECK_HAS(js, "\"verdict\": \"breaking\"");
    CHECK_HAS(js, "\"kind\": \"type_changed\"");
    std::string html = renderHtml(a, ro);
    CHECK_HAS(html, "<!DOCTYPE html>");
    CHECK_HAS(html, "<svg");
    CHECK_HAS(html, "prefers-color-scheme: dark");
    CHECK_NOT_HAS(renderHtml(a, ro, "light", false, false), "<svg");
    std::string dio = renderImpactDrawio(a, false, "en");
    CHECK_HAS(dio, "<mxfile");
    CHECK_HAS(dio, "fillColor=#F8CECC");
    CHECK_HAS(dio, "fillColor=#FFE6CC");
    CHECK_HAS(dio, "impactLegend");
    CHECK_HAS(dio, "fillColor=#F5F5F5");  // the calendar DAG is not affected
    std::string only = renderImpactDrawio(a, true, "en");
    CHECK(only.size() < dio.size());
    CHECK_NOT_HAS(only, "ref.days");
}

TEST(error_path) {
    Files head = project();
    head["ddl/tables.sql"] = R"(
CREATE TABLE raw.orders (id UInt64, amount Decimal(18, 2), note String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE stg.orders (id UInt64, amount Decimal(18, 2), status String) ENGINE = MergeTree ORDER BY id;
CREATE TABLE dm.revenue (day Date, revenue Decimal(18, 2)) ENGINE = MergeTree ORDER BY day;
)";
    Analysis a = run(project(), head);
    PathGraph g = impactPath(a, "en");
    const int mr = g.index("mr"), file = g.index("file:ddl/tables.sql"), raw = g.index("tbl:raw.orders"),
              load = g.index("dag:load"), stg = g.index("tbl:stg.orders"), rev = g.index("tbl:dm.revenue");
    CHECK(mr >= 0 && file >= 0 && raw >= 0 && load >= 0 && stg >= 0 && rev >= 0);
    if (mr < 0 || file < 0 || raw < 0 || load < 0 || stg < 0 || rev < 0) return;
    CHECK(g.index("dag:calendar") < 0);  // not reached
    // Columns from the MR to the mart.
    CHECK_EQ(g.nodes[mr].layer, 0);
    CHECK_EQ(g.nodes[file].layer, 1);
    CHECK_EQ(g.nodes[raw].layer, 2);
    CHECK(g.nodes[load].layer > g.nodes[raw].layer);
    CHECK(g.nodes[stg].layer > g.nodes[load].layer);
    CHECK(g.nodes[rev].layer > g.nodes[stg].layer);
    CHECK(g.nodes[rev].final);
    CHECK_EQ(g.nodes[raw].state, std::string("changed"));
    CHECK_EQ(g.nodes[rev].state, std::string("reached"));
    // The query of the DAG still reads the dropped column: it fails, along a broken link.
    CHECK_EQ(g.nodes[load].state, std::string("fails"));
    CHECK_HAS(g.nodes[load].lines.empty() ? std::string() : g.nodes[load].lines[0].text, "uses dropped column raw.orders.status");
    bool broken = false;
    for (const auto& e : g.edges) broken = broken || (e.from == raw && e.to == load && e.kind == "broken");
    CHECK(broken);
    CHECK_HAS(g.nodes[file].lines.empty() ? std::string() : g.nodes[file].lines[0].text, "raw.orders: column status dropped");
    // Cards of a column do not overlap.
    for (size_t i = 0; i < g.nodes.size(); ++i) {
        for (size_t j = i + 1; j < g.nodes.size(); ++j) {
            const auto& x = g.nodes[i];
            const auto& y = g.nodes[j];
            if (x.layer != y.layer) continue;
            CHECK(x.y + x.h <= y.y || y.y + y.h <= x.y);
        }
    }
    CHECK(g.width > 0 && g.height > 0);
    // The way to the mart, and the highlight of a node.
    auto way = pathTo(g, rev);
    CHECK(way.size() >= 5 && way.front() == mr && way.back() == rev);
    CHECK(std::find(way.begin(), way.end(), raw) != way.end());
    std::vector<char> nodes, edges;
    pathThrough(g, stg, nodes, edges);
    CHECK(nodes[mr] && nodes[raw] && nodes[stg] && nodes[rev]);
    auto chains = pathChains(g);
    CHECK(!chains.empty() && chains[0].back() == rev);
    // Renderers.
    std::string mm = renderMermaid(g, "en");
    CHECK_HAS(mm, "```mermaid\nflowchart LR\n");
    CHECK_HAS(mm, " -. ✕ .-> ");
    CHECK_HAS(mm, "classDef fails");
    std::string svg = renderPathSvg(g, "ru", "auto", true);
    CHECK_HAS(svg, "<svg");
    CHECK_HAS(svg, "pc fails");
    CHECK_HAS(svg, "УПАДЁТ");
    CHECK_HAS(svg, "prefers-color-scheme: dark");
    CHECK_HAS(svg, "<script>");
    ReportOptions ro;
    std::string md = renderMarkdown(a, ro);
    CHECK_HAS(md, "### \xF0\x9F\xA7\xAD Path from the MR");
    CHECK_HAS(md, "`ddl/tables.sql` → `raw.orders` → DAG `load` ⛔ → `stg.orders` → DAG `revenue` → **`dm.revenue`**");
    CHECK_HAS(md, "```mermaid");
    std::string html = renderHtml(a, ro);
    CHECK_HAS(html, "class=\"pathsvg\"");
    CHECK_HAS(html, "Click a card");
    // Only problems: the safe column `note` added nowhere, so the graph stays; safe nodes go.
    PathOptions po;
    po.safeSeeds = false;
    PathGraph p = impactPath(a, "en", po);
    for (const auto& n : p.nodes) CHECK(n.kind == "mr" || n.level != Level::Safe);
    CHECK(p.index("tbl:dm.revenue") >= 0);
}

TEST(runner_folders) {
    namespace fs = std::filesystem;
    fs::path root = fs::temp_directory_path() / "dag2impact-test";
    std::error_code ec;
    fs::remove_all(root, ec);
    Files head = project();
    head["ddl/tables.sql"] = d2d::replaceAll(head["ddl/tables.sql"], "note String", "note Int32");
    for (const auto& side : {std::make_pair("base", project()), std::make_pair("head", head)}) {
        for (const auto& kv : side.second) {
            fs::path p = root / side.first / d2d::pathFromUtf8(kv.first);
            fs::create_directories(p.parent_path(), ec);
            d2d::writeTextFile(p, kv.second);
        }
    }
    RunOptions o;
    o.baseDir = d2d::pathToUtf8(root / "base");
    o.headDir = d2d::pathToUtf8(root / "head");
    o.output = d2d::pathToUtf8(root / "out");
    o.failOn = "breaking";
    RunResult r;
    std::string err;
    int rc = imp::run(o, r, err, nullptr);
    CHECK_EQ(rc, static_cast<int>(kExitFailOn));
    CHECK_EQ(r.written.size(), static_cast<size_t>(4));
    CHECK(fs::exists(root / "out" / "impact.drawio"));
    CHECK_EQ(r.baseName, std::string("base"));

    o.failOn = "never";
    o.output = "-";
    o.formats = {"json"};
    RunResult r2;
    CHECK_EQ(imp::run(o, r2, err, nullptr), static_cast<int>(kExitOk));
    CHECK_HAS(r2.stdoutText, "\"tool\": \"dag2impact\"");

    o.baseDir = d2d::pathToUtf8(root / "missing");
    RunResult r3;
    CHECK_EQ(imp::run(o, r3, err, nullptr), static_cast<int>(kExitError));
    fs::remove_all(root, ec);
}

TEST(git_revisions) {
    namespace fs = std::filesystem;
    std::string out;
    int code = 0;
    if (!runCommand("git --version", out, code) || code != 0) {
        std::cout << "     (git not found, skipped)\n";
        return;
    }
    fs::path root = fs::temp_directory_path() / "dag2impact-git-test";
    std::error_code ec;
    removeTree(root);
    fs::create_directories(root, ec);
    auto writeAll = [&](const Files& files) {
        for (const auto& kv : files) {
            fs::path p = root / d2d::pathFromUtf8(kv.first);
            fs::create_directories(p.parent_path(), ec);
            d2d::writeTextFile(p, kv.second);
        }
    };
    std::string git = "git -C " + shellQuote(d2d::pathToUtf8(root)) +
                      " -c user.name=test -c user.email=test@example.com -c commit.gpgsign=false ";
    writeAll(project());
    CHECK(runCommand(git + "init -q -b main", out, code) && code == 0);
    CHECK(runCommand(git + "add -A", out, code) && code == 0);
    CHECK(runCommand(git + "commit -q -m base", out, code) && code == 0);
    Files head = project();
    head["ddl/tables.sql"] = d2d::replaceAll(head["ddl/tables.sql"], "note String", "note Int32");
    writeAll(head);
    CHECK(runCommand(git + "commit -q -am head", out, code) && code == 0);
    CHECK(isGitRepo(d2d::pathToUtf8(root)));

    GitRefs refs = listGitRefs(d2d::pathToUtf8(root));
    CHECK(std::find(refs.branches.begin(), refs.branches.end(), "main") != refs.branches.end());
    CHECK_EQ(refs.commits.size(), static_cast<size_t>(2));

    RunOptions o;
    o.repo = d2d::pathToUtf8(root);
    o.baseRev = "HEAD~1";
    o.headRev = "HEAD";
    RunResult r;
    std::string err;
    CHECK(analyzeRun(o, r, err, nullptr));
    CHECK(findChange(r.analysis.changes, ChangeKind::TypeChanged, "note") != nullptr);
    CHECK_HAS(r.baseName, "HEAD~1");

    // Uncommitted change in the working tree.
    d2d::writeTextFile(root / "dags" / "revenue.py",
                       d2d::replaceAll(head["dags/revenue.py"], "@daily", "@hourly"));
    o.baseRev = "HEAD";
    o.headRev = "WORKTREE";
    RunResult w;
    CHECK(analyzeRun(o, w, err, nullptr));
    CHECK(findChange(w.analysis.changes, ChangeKind::ScheduleChanged) != nullptr);
    CHECK(findChange(w.analysis.changes, ChangeKind::TypeChanged) == nullptr);

    o.baseRev = "--output=x";
    RunResult opt;
    CHECK(!analyzeRun(o, opt, err, nullptr));
    CHECK_HAS(err, "not a valid revision");
    o.baseRev = "main & echo x";
    CHECK(!analyzeRun(o, opt, err, nullptr));

    o.baseRev = "no-such-branch";
    RunResult bad;
    CHECK(!analyzeRun(o, bad, err, nullptr));
    removeTree(root);
}

TEST(git_history) {
    namespace fs = std::filesystem;
    std::string out;
    int code = 0;
    if (!runCommand("git --version", out, code) || code != 0) {
        std::cout << "     (git not found, skipped)\n";
        return;
    }
    fs::path root = fs::temp_directory_path() / "dag2impact-history-test";
    std::error_code ec;
    removeTree(root);
    fs::create_directories(root, ec);
    auto writeAll = [&](const Files& files) {
        for (const auto& kv : files) {
            fs::path p = root / d2d::pathFromUtf8(kv.first);
            fs::create_directories(p.parent_path(), ec);
            d2d::writeTextFile(p, kv.second);
        }
    };
    std::string git = "git -C " + shellQuote(d2d::pathToUtf8(root)) +
                      " -c user.name=test -c user.email=test@example.com -c commit.gpgsign=false ";
    Files files = project();
    writeAll(files);
    CHECK(runCommand(git + "init -q -b main", out, code) && code == 0);
    CHECK(runCommand(git + "add -A", out, code) && code == 0);
    CHECK(runCommand(git + "commit -q -m first", out, code) && code == 0);
    files["dags/sql/stg_orders.sql"] = "INSERT INTO stg.orders SELECT id, amount, status FROM raw.orders WHERE status = 'paid';\n";
    writeAll(files);
    CHECK(runCommand(git + "commit -q -am \"only paid\"", out, code) && code == 0);
    writeAll({{"README.md", "docs\n"}});
    CHECK(runCommand(git + "add -A", out, code) && code == 0);
    CHECK(runCommand(git + "commit -q -m docs", out, code) && code == 0);
    files["ddl/tables.sql"] = d2d::replaceAll(files["ddl/tables.sql"], ", note String", "");
    writeAll(files);
    CHECK(runCommand(git + "commit -q -am \"drop note\"", out, code) && code == 0);

    std::vector<GitCommit> commits;
    std::string err;
    CHECK(listGitCommits(d2d::pathToUtf8(root), "main", 0, commits, err));
    CHECK_EQ(commits.size(), static_cast<size_t>(4));
    if (commits.size() == 4) {
        CHECK_EQ(commits[0].subject, std::string("first"));
        CHECK(commits[0].parent.empty());
        CHECK_EQ(commits[3].parent, commits[2].id);
    }
    CHECK(!listGitCommits(d2d::pathToUtf8(root), "--all", 0, commits, err));

    HistoryOptions ho;
    ho.repo = d2d::pathToUtf8(root);
    ho.range = "main";
    HistoryResult h;
    CHECK(analyzeHistory(ho, h, err));
    CHECK_EQ(h.steps.size(), static_cast<size_t>(4));
    if (h.steps.size() == 4) {
        CHECK(h.steps[0].analyzed && findChange(h.steps[0].analysis.changes, ChangeKind::TableAdded) != nullptr);
        CHECK(findChange(h.steps[1].analysis.changes, ChangeKind::RowSetChanged) != nullptr);
        CHECK(!h.steps[2].analyzed);  // README only
        const Change* drop = findChange(h.steps[3].analysis.changes, ChangeKind::ColumnDropped, "note");
        CHECK(drop && drop->level == Level::Breaking);
        CHECK_EQ(h.steps[3].analysis.verdict, Level::Breaking);
    }
    CHECK_EQ(h.stepsWith(Level::Breaking), 1);
    bool noteSeen = false;
    for (const auto& kv : historyTimeline(h)) noteSeen |= kv.first == "raw.orders.note";
    CHECK(noteSeen);
    ReportOptions ro;
    std::string md = renderHistoryMarkdown(h, ro);
    CHECK_HAS(md, "drop note");
    CHECK_HAS(md, "only paid");
    CHECK_HAS(renderHistoryJson(h, ro), "\"with_changes\": 3");
    CHECK_HAS(renderHistoryHtml(h, ro), "raw.orders.note");

    // The last two commits only.
    ho.maxCommits = 2;
    HistoryResult last;
    CHECK(analyzeHistory(ho, last, err));
    CHECK_EQ(last.steps.size(), static_cast<size_t>(2));
    if (last.steps.size() == 2) CHECK(findChange(last.steps[1].analysis.changes, ChangeKind::ColumnDropped) != nullptr);
    removeTree(root);
}

int main() {
    for (auto& t : registry()) {
        gTest = t.name;
        int before = gFailures;
        t.fn();
        std::cout << (gFailures == before ? "ok   " : "FAIL ") << t.name << "\n";
    }
    std::cout << "\n" << registry().size() << " tests, " << gChecks << " checks, " << gFailures << " failures\n";
    return gFailures == 0 ? 0 : 1;
}
