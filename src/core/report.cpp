// SPDX-License-Identifier: MIT
// Markdown, JSON and HTML reports. The HTML uses tables and simple CSS, so it looks
// the same in a browser and in the Qt rich text view of the app.
#include "report.hpp"

#include <algorithm>
#include <functional>
#include <sstream>

#include "drawio.hpp"
#include "layout.hpp"
#include "util.hpp"

namespace imp {

using d2d::join;
using d2d::replaceAll;
using d2d::startsWith;

namespace {

bool ru(const std::string& lang) { return lang == "ru"; }

std::string T(const std::string& lang, const char* en, const char* r) { return ru(lang) ? r : en; }

const char* kindCode(ChangeKind k) {
    switch (k) {
        case ChangeKind::TableAdded: return "table_added";
        case ChangeKind::TableDropped: return "table_dropped";
        case ChangeKind::TableRenamed: return "table_renamed";
        case ChangeKind::ColumnAdded: return "column_added";
        case ChangeKind::ColumnDropped: return "column_dropped";
        case ChangeKind::ColumnRenamed: return "column_renamed";
        case ChangeKind::TypeChanged: return "type_changed";
        case ChangeKind::NullableRemoved: return "not_null_added";
        case ChangeKind::NullableAdded: return "nullable_added";
        case ChangeKind::EnumValuesRemoved: return "values_removed";
        case ChangeKind::EnumValuesAdded: return "values_added";
        case ChangeKind::OrderByChanged: return "order_by_changed";
        case ChangeKind::PartitionByChanged: return "partition_by_changed";
        case ChangeKind::PrimaryKeyChanged: return "primary_key_changed";
        case ChangeKind::DistributedByChanged: return "distributed_by_changed";
        case ChangeKind::UniqueKeyChanged: return "unique_changed";
        case ChangeKind::CheckChanged: return "check_changed";
        case ChangeKind::EngineChanged: return "engine_changed";
        case ChangeKind::CommentChanged: return "comment_changed";
        case ChangeKind::SqlLogicChanged: return "sql_logic_changed";
        case ChangeKind::SqlFileAdded: return "sql_file_added";
        case ChangeKind::SqlFileRemoved: return "sql_file_removed";
        case ChangeKind::DagAdded: return "dag_added";
        case ChangeKind::DagRemoved: return "dag_removed";
        case ChangeKind::DagChanged: return "dag_changed";
        case ChangeKind::ScheduleChanged: return "schedule_changed";
        case ChangeKind::TableNoLongerWritten: return "table_not_written";
        case ChangeKind::ColumnLogicChanged: return "column_logic_changed";
        case ChangeKind::RowSetChanged: return "rows_changed";
        case ChangeKind::ParamChanged: return "param_changed";
    }
    return "change";
}

std::string q(const std::string& s) { return "`" + s + "`"; }

std::string md(const std::string& s) { return replaceAll(replaceAll(s, "|", "\\|"), "\n", " "); }

std::string esc(const std::string& s) {
    std::string o;
    for (char ch : s) {
        switch (ch) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            default: o += ch;
        }
    }
    return o;
}

// `x` -> <code>x</code>, the rest escaped.
std::string codeHtml(const std::string& s) {
    std::string o;
    bool in = false;
    std::string cur;
    for (char c : s) {
        if (c == '`') {
            o += in ? "<code>" + esc(cur) + "</code>" : esc(cur);
            cur.clear();
            in = !in;
        } else {
            cur += c;
        }
    }
    o += in ? "`" + esc(cur) : esc(cur);
    return o;
}

std::string jstr(const std::string& s) { return "\"" + d2d::jsonEscape(s) + "\""; }

std::string jlist(const std::vector<std::string>& v) {
    std::string r = "[";
    for (size_t i = 0; i < v.size(); ++i) r += (i ? ", " : "") + jstr(v[i]);
    return r + "]";
}

}  // namespace

std::string levelText(Level l, const std::string& lang) {
    switch (l) {
        case Level::Breaking: return T(lang, "Breaking", "Ломает");
        case Level::Warning: return T(lang, "Warning", "Внимание");
        default: return T(lang, "Safe", "Безопасно");
    }
}

const char* levelEmoji(Level l) {
    switch (l) {
        case Level::Breaking: return "\xF0\x9F\x94\xB4";  // red circle
        case Level::Warning: return "\xF0\x9F\x9F\xA1";   // yellow circle
        default: return "\xF0\x9F\x9F\xA2";               // green circle
    }
}

// The level of the entity's own changes (the impact level may come from upstream).
Level ownLevel(const Analysis& a, const Impacted& im) {
    bool any = false;
    Level l = Level::Safe;
    for (const auto& c : a.changes) {
        bool mine = c.object == im.id;
        if (!mine && startsWith(c.object, "file:")) {
            for (const auto& t : d2d::split(c.table, ',')) mine = mine || d2d::trim(t) == a.label(im.id);
        }
        if (!mine) continue;
        l = any ? std::max(l, c.level) : c.level;
        any = true;
    }
    for (const auto& b : a.broken) {
        if (b.table == im.id) l = Level::Breaking, any = true;
    }
    return any ? l : im.level;
}

std::string changeObject(const Analysis& a, const Change& c) {
    if (!startsWith(c.object, "file:")) return a.label(c.object);
    if (c.kind == ChangeKind::ParamChanged) {
        std::string p = c.object.substr(5);
        size_t slash = p.rfind('/');
        return slash == std::string::npos ? p : p.substr(slash + 1);
    }
    return "SQL";
}

std::string roleText(const std::string& role, const std::string& lang) {
    if (role == "source") return T(lang, "source", "источник");
    if (role == "final") return T(lang, "final", "витрина");
    if (role == "intermediate") return T(lang, "intermediate", "промежуточная");
    if (role == "temp") return T(lang, "temp", "временная");
    return role;
}

std::string explain(const std::string& note, const std::string& lang) {
    if (!ru(lang) || note.empty()) return note;
    static const std::pair<const char*, const char*> phrases[] = {
        {"storage only (LowCardinality)", "только хранение (LowCardinality)"},
        {"wider integer", "целое шире"},
        {"narrower integer: values may not fit", "целое уже: значения могут не поместиться"},
        {"signed integer of the same size: large values do not fit",
         "знаковое целое того же размера: большие значения не поместятся"},
        {"unsigned integer: negative values do not fit", "беззнаковое целое: отрицательные значения не поместятся"},
        {"integer to a fractional type: arithmetic and comparisons may change",
         "целое в дробный тип: арифметика и сравнения могут измениться"},
        {"wider float", "float шире"},
        {"narrower float: precision is lost", "float уже: теряется точность"},
        {"wider decimal", "decimal шире"},
        {"smaller precision or scale: values may not fit or are rounded",
         "меньше точность или масштаб: значения не поместятся или округлятся"},
        {"decimal to float: exact values become approximate", "decimal в float: точные значения станут приближёнными"},
        {"fixed length to variable length", "фиксированная длина в переменную"},
        {"fixed length string changed", "изменилась строка фиксированной длины"},
        {"longer string", "строка длиннее"},
        {"shorter string: long values do not fit", "строка короче: длинные значения не поместятся"},
        {"date to date and time", "дата в дату со временем"},
        {"wider range or precision", "шире диапазон или точность"},
        {"the time part is lost", "теряется время"},
        {"smaller range or precision", "уже диапазон или точность"},
        {"Enum storage changed", "изменилось хранение Enum"},
        {"Enum to string: any value is now allowed", "Enum в строку: теперь допустимо любое значение"},
        {"string to Enum: other values are rejected", "строка в Enum: другие значения отклоняются"},
        {"incompatible type", "несовместимый тип"},
        {"other values are rejected now", "другие значения теперь отклоняются"},
        {"Nullable removed: NULL becomes the default value", "снят Nullable: NULL превращается в значение по умолчанию"},
        {"NOT NULL added: rows with NULL are rejected", "добавлен NOT NULL: строки с NULL отклоняются"},
        {"NULL values may appear: check readers that do not expect them",
         "могут появиться NULL: проверьте читателей, которые их не ждут"},
        {"existing rows get the default value of the type", "у старых строк будет значение по умолчанию для типа"},
        {"NOT NULL without DEFAULT: writers that do not fill it fail",
         "NOT NULL без DEFAULT: запись без этой колонки упадёт"},
        {"rows are merged by the new key: duplicates change", "строки схлопываются по новому ключу: меняются дубли"},
        {"sorting key changed: the table is rebuilt, queries may slow down",
         "изменился ключ сортировки: таблицу пересоздают, запросы могут замедлиться"},
        {"partitions change: jobs that drop or replace partitions break",
         "меняются партиции: ломаются задачи, которые удаляют или заменяют партиции"},
        {"uniqueness and joins by the key change", "меняются уникальность и join по ключу"},
        {"data is redistributed between segments", "данные перераспределяются между сегментами"},
        {"unique constraints changed", "изменились ограничения уникальности"},
        {"a new CHECK may reject rows that writers send", "новый CHECK может отклонить строки, которые пишут"},
        {"a CHECK was removed", "CHECK удалён"},
        {"same engine family (replication changed)", "то же семейство движков (изменилась репликация)"},
        {"rows with the same key will be merged", "строки с одинаковым ключом будут схлопываться"},
        {"rows are no longer merged: duplicates stay", "строки больше не схлопываются: дубли останутся"},
        {"runs less often: downstream data gets older", "запускается реже: данные ниже по графу устаревают"},
        {"runs more often", "запускается чаще"},
        {"writes tables that already exist", "пишет в таблицы, которые уже есть"},
        {"no longer filled: gets the default value", "больше не заполняется: будет значение по умолчанию"},
        {"now filled: old rows keep the old values", "теперь заполняется: у старых строк останутся старые значения"},
        {"a subquery or a CTE takes other rows", "подзапрос или CTE берёт другие строки"},
    };
    for (const auto& p : phrases) {
        if (note == p.first) return p.second;
    }
    std::string r = note;
    r = replaceAll(r, "probably renamed to ", "вероятно, переименована в ");
    r = replaceAll(r, "no longer writes ", "больше не пишет ");
    r = replaceAll(r, "now writes ", "теперь пишет ");
    return r;
}

std::string describeChange(const Change& c, const std::string& lang) {
    const std::string col = q(c.column);
    switch (c.kind) {
        case ChangeKind::TableAdded: return T(lang, "new table", "новая таблица");
        case ChangeKind::TableDropped: return T(lang, "table dropped", "таблица удалена");
        case ChangeKind::TableRenamed: return T(lang, "table renamed to ", "таблица переименована в ") + q(c.after);
        case ChangeKind::ColumnAdded: return T(lang, "column ", "добавлена колонка ") + col + T(lang, " added", "") + " (" + c.after + ")";
        case ChangeKind::ColumnDropped: return T(lang, "column ", "удалена колонка ") + col + T(lang, " dropped", "");
        case ChangeKind::ColumnRenamed:
            return T(lang, "column ", "колонка ") + col + T(lang, " renamed to ", " переименована в ") + q(c.after);
        case ChangeKind::TypeChanged: return col + ": " + q(c.before) + " → " + q(c.after);
        case ChangeKind::NullableRemoved: return col + T(lang, ": NULL is no longer allowed", ": NULL больше не допускается");
        case ChangeKind::NullableAdded: return col + T(lang, ": may contain NULL now", ": теперь может быть NULL");
        case ChangeKind::EnumValuesRemoved: return col + T(lang, ": values removed: ", ": удалены значения: ") + c.before;
        case ChangeKind::EnumValuesAdded: return col + T(lang, ": values added: ", ": добавлены значения: ") + c.after;
        case ChangeKind::OrderByChanged: return "ORDER BY: " + q(c.before) + " → " + q(c.after);
        case ChangeKind::PartitionByChanged: return "PARTITION BY: " + q(c.before) + " → " + q(c.after);
        case ChangeKind::PrimaryKeyChanged: return "PRIMARY KEY: " + q(c.before) + " → " + q(c.after);
        case ChangeKind::DistributedByChanged: return "DISTRIBUTED BY: " + q(c.before) + " → " + q(c.after);
        case ChangeKind::UniqueKeyChanged: return "UNIQUE: " + q(c.before) + " → " + q(c.after);
        case ChangeKind::CheckChanged:
            if (!c.column.empty()) return col + ": CHECK " + q(c.after);
            return "CHECK: " + q(c.before) + " → " + q(c.after);
        case ChangeKind::EngineChanged: return T(lang, "engine: ", "движок: ") + q(c.before) + " → " + q(c.after);
        case ChangeKind::CommentChanged:
            return (c.column.empty() ? std::string() : col + ": ") + T(lang, "comment changed", "изменён комментарий");
        case ChangeKind::SqlLogicChanged:
            return T(lang, "SQL logic changed in ", "изменилась логика SQL в ") + q(c.file) +
                   (c.table.empty() ? std::string() : T(lang, ", writes ", ", пишет в ") + c.table);
        case ChangeKind::SqlFileAdded:
            return T(lang, "new SQL file ", "новый SQL-файл ") + q(c.file) +
                   (c.table.empty() ? std::string() : T(lang, ", writes ", ", пишет в ") + c.table);
        case ChangeKind::SqlFileRemoved:
            return T(lang, "SQL file removed: ", "удалён SQL-файл ") + q(c.file) +
                   (c.table.empty() ? std::string() : T(lang, ", wrote ", ", писал в ") + c.table);
        case ChangeKind::DagAdded:
            return T(lang, "new DAG", "новый DAG") + (c.after.empty() ? std::string() : ", " + q(c.after));
        case ChangeKind::DagRemoved: return T(lang, "DAG removed", "DAG удалён");
        case ChangeKind::DagChanged: {
            std::string r = T(lang, "DAG code changed", "изменился код DAG");
            std::vector<std::string> parts;
            if (!c.after.empty()) parts.push_back(T(lang, "tasks ", "задачи ") + c.after);
            if (!c.before.empty()) parts.push_back(T(lang, "tasks ", "задачи ") + c.before);
            if (!parts.empty()) r += ": " + join(parts, "; ");
            return r;
        }
        case ChangeKind::ScheduleChanged: return T(lang, "schedule: ", "расписание: ") + q(c.before) + " → " + q(c.after);
        case ChangeKind::TableNoLongerWritten:
            return T(lang, "no longer written by the pipelines", "пайплайны больше не пишут в таблицу") +
                   (c.before.empty() ? std::string() : T(lang, " (was: ", " (раньше: ") + c.before + ")");
        case ChangeKind::ColumnLogicChanged:
            if (c.after.empty()) return col + T(lang, " is no longer filled (was ", " больше не заполняется (было ") + q(c.before) + ")";
            if (c.before.empty()) return col + T(lang, " is now filled: ", " теперь заполняется: ") + q(c.after);
            return col + T(lang, ": formula ", ": формула ") + q(c.before) + " → " + q(c.after);
        case ChangeKind::RowSetChanged:
            if (c.before.empty() && c.after.empty()) return T(lang, "other rows are taken", "берутся другие строки");
            return T(lang, "rows: ", "строки: ") + (c.before.empty() ? std::string("—") : q(c.before)) + " → " +
                   (c.after.empty() ? std::string("—") : q(c.after));
        case ChangeKind::ParamChanged:
            return T(lang, "parameter ", "параметр ") + col + ": " + q(c.before) + " → " + q(c.after) +
                   (c.table.empty() ? std::string() : T(lang, ", used by ", ", используют: ") + c.table);
    }
    return {};
}

std::string brokenText(const BrokenLink& b, const Analysis& a, const std::string& lang) {
    std::vector<std::string> readers;
    for (const auto& r : b.readers) {
        const Entity* e = a.entity(r);
        readers.push_back((e && e->kind == "dag" ? "DAG " : "") + q(a.label(r)));
    }
    std::string t = q(a.label(b.table));
    if (b.reason == "dropped")
        return t + T(lang, " is dropped, but still read by ", " удалена, но её всё ещё читают: ") + join(readers, ", ");
    if (b.reason == "renamed")
        return t + T(lang, " is renamed to ", " переименована в ") + q(b.detail) +
               T(lang, ", but still read by the old name: ", ", но её читают по старому имени: ") + join(readers, ", ");
    if (b.reason == "not_written")
        return t + T(lang, " is no longer written, but still read by ", " больше не пишется, но её читают: ") +
               join(readers, ", ");
    if (b.reason == "value")
        return T(lang, "value ", "значение ") + q("'" + b.detail + "'") + T(lang, " is removed from ", " удалено из ") +
               q(a.label(b.table) + "." + b.column) + T(lang, ", but the code still uses it", ", но код всё ещё его использует");
    std::string r = T(lang, "column ", "колонка ") + q(a.label(b.table) + "." + b.column) +
                    (b.detail.empty() ? T(lang, " is dropped", " удалена")
                                      : T(lang, " is renamed to ", " переименована в ") + q(b.detail)) +
                    T(lang, ", but still used", ", но всё ещё используется");
    return r;
}

namespace {

struct TreeNode {
    const Impacted* im = nullptr;
    std::vector<const Impacted*> kids;
};

std::map<std::string, std::vector<const Impacted*>> childrenOf(const Analysis& a) {
    std::map<std::string, std::vector<const Impacted*>> kids;
    for (const auto& im : a.impacted) {
        if (im.hop > 0) kids[im.via].push_back(&im);
    }
    return kids;
}

std::string zoneEmoji(const Analysis& a, const Impacted& im) {
    if (im.hop == 0) return levelEmoji(ownLevel(a, im));
    return im.hop == 1 ? "\xF0\x9F\x9F\xA0" : "\xF0\x9F\x9F\xA1";  // orange, yellow
}

std::string entityLine(const Analysis& a, const Impacted& im, const std::string& lang, bool markdown) {
    const Entity* e = a.entity(im.id);
    std::string name = a.label(im.id);
    std::string r = markdown ? q(name) : name;
    std::vector<std::string> meta;
    if (e && e->kind == "dag") {
        meta.push_back("DAG");
        if (!e->schedule.empty()) meta.push_back(markdown ? q(e->schedule) : e->schedule);
    } else if (e && e->kind == "table" && !e->role.empty()) {
        std::string role = roleText(e->role, lang);
        meta.push_back(e->role == "final" && markdown ? "**" + role + "**" : role);
    } else if (e && e->kind == "other") {
        meta.push_back(e->variant);
    }
    if (im.hop == 0) meta.push_back(T(lang, "changed", "изменено"));
    if (!meta.empty()) r += " · " + join(meta, " · ");
    auto o = a.ownersOf.find(im.id);
    if (o != a.ownersOf.end()) r += " · " + join(o->second, " ");
    return r;
}

std::string statesLine(const ReportOptions& opt) { return q(opt.base) + " → " + q(opt.head); }

std::string verdictTitle(const Analysis& a, const std::string& lang) {
    if (a.changes.empty()) return T(lang, "No changes in DDL, SQL or DAGs", "Изменений в DDL, SQL и DAG нет");
    switch (a.verdict) {
        case Level::Breaking: return T(lang, "Breaking changes", "Ломающие изменения");
        case Level::Warning: return T(lang, "Changes that need attention", "Изменения требуют внимания");
        default: return T(lang, "Safe changes", "Безопасные изменения");
    }
}

}  // namespace

std::vector<RecalcTable> recalcByTable(const Analysis& a) {
    std::vector<RecalcTable> r;
    std::map<std::string, size_t> at;
    for (const auto& x : a.recalc) {
        auto it = at.find(x.table);
        if (it == at.end()) {
            RecalcTable t;
            t.table = x.table;
            t.hop = x.hop;
            const Entity* e = a.entity(x.table);
            t.final = e && e->role == "final";
            at[x.table] = r.size();
            r.push_back(t);
            it = at.find(x.table);
        }
        RecalcTable& t = r[it->second];
        t.hop = std::min(t.hop, x.hop);
        if (x.column.empty()) t.allRows = true;
        else if (std::find(t.columns.begin(), t.columns.end(), x.column) == t.columns.end()) t.columns.push_back(x.column);
        if (!x.via.empty() && std::find(t.via.begin(), t.via.end(), x.via) == t.via.end()) t.via.push_back(x.via);
        t.items.push_back(&x);
    }
    return r;
}

std::string renderMarkdown(const Analysis& a, const ReportOptions& opt) {
    const std::string& L = opt.lang;
    std::ostringstream o;
    o << "## " << levelEmoji(a.changes.empty() ? Level::Safe : a.verdict) << " dag2impact: " << verdictTitle(a, L) << "\n\n";
    o << statesLine(opt) << "\n\n";
    int tables = 0;
    for (const auto& im : a.impacted) {
        const Entity* e = a.entity(im.id);
        tables += e && e->kind == "table";
    }
    o << "| " << levelEmoji(Level::Breaking) << " " << levelText(Level::Breaking, L) << " | " << levelEmoji(Level::Warning)
      << " " << levelText(Level::Warning, L) << " | " << levelEmoji(Level::Safe) << " " << levelText(Level::Safe, L)
      << " | " << T(L, "Broken links", "Битые связи") << " | " << T(L, "Tables affected", "Задето таблиц") << " | "
      << T(L, "Final marts", "Витрин") << " | DAG |\n|:-:|:-:|:-:|:-:|:-:|:-:|:-:|\n";
    o << "| " << a.count(Level::Breaking) << " | " << a.count(Level::Warning) << " | " << a.count(Level::Safe) << " | "
      << a.broken.size() << " | " << tables << " | " << a.affectedFinals() << " | " << a.affectedDags() << " |\n\n";

    if (!a.broken.empty()) {
        o << "### \xE2\x9B\x94 " << T(L, "Broken links", "Битые связи") << "\n\n";
        for (const auto& b : a.broken) {
            o << "- " << brokenText(b, a, L) << "\n";
            for (const auto& u : b.uses) o << "  - " << q(u.file) << " — " << q(u.text) << "\n";
        }
        o << "\n";
    }

    auto table = [&](const std::vector<const Change*>& list) {
        o << "| | " << T(L, "Object", "Объект") << " | " << T(L, "Change", "Изменение") << " | " << T(L, "Where", "Где")
          << " |\n|---|---|---|---|\n";
        for (const Change* c : list) {
            std::string obj = startsWith(c->object, "file:") && c->kind != ChangeKind::ParamChanged
                                  ? std::string("SQL")
                                  : q(changeObject(a, *c));
            if (startsWith(c->object, "dag:")) obj = "DAG " + obj;
            std::string what = describeChange(*c, L);
            if (!c->note.empty()) what += " — " + explain(c->note, L);
            o << "| " << levelEmoji(c->level) << " | " << md(obj) << " | " << md(what) << " | "
              << (c->file.empty() ? std::string() : md(q(c->file))) << " |\n";
        }
        o << "\n";
    };
    std::vector<const Change*> main, safe;
    for (const auto& c : a.changes) (c.level == Level::Safe ? safe : main).push_back(&c);
    auto byLevel = [](const Change* x, const Change* y) { return x->level > y->level; };
    std::stable_sort(main.begin(), main.end(), byLevel);
    if (!main.empty()) {
        o << "### " << T(L, "Changes", "Изменения") << "\n\n";
        table(main);
    }
    if (!safe.empty()) {
        o << "<details><summary>" << levelEmoji(Level::Safe) << " " << T(L, "Safe changes", "Безопасные изменения") << " ("
          << safe.size() << ")</summary>\n\n";
        table(safe);
        o << "</details>\n\n";
    }

    // Blast radius tree
    std::vector<const Impacted*> roots;
    for (const auto& im : a.impacted) {
        if (im.hop == 0 && im.level != Level::Safe) roots.push_back(&im);
    }
    std::stable_sort(roots.begin(), roots.end(),
                     [&](const Impacted* x, const Impacted* y) { return ownLevel(a, *x) > ownLevel(a, *y); });
    if (!roots.empty()) {
        auto kids = childrenOf(a);
        o << "### " << T(L, "Blast radius", "Радиус поражения") << "\n\n";
        int shown = 0;
        std::function<void(const Impacted*, int)> walk = [&](const Impacted* im, int depth) {
            if (shown >= opt.maxTree) return;
            ++shown;
            o << std::string(static_cast<size_t>(depth) * 2, ' ') << "- " << zoneEmoji(a, *im) << " "
              << entityLine(a, *im, L, true) << "\n";
            auto it = kids.find(im->id);
            if (it == kids.end()) return;
            for (const Impacted* k : it->second) walk(k, depth + 1);
        };
        for (const Impacted* r : roots) walk(r, 0);
        if (shown >= opt.maxTree) o << "- …\n";
        o << "\n";
        // Final marts and DAGs in one line, for a quick read.
        std::vector<std::string> finals, dags;
        for (const auto& im : a.impacted) {
            if (im.level == Level::Safe) continue;
            const Entity* e = a.entity(im.id);
            if (!e) continue;
            if (e->kind == "table" && e->role == "final") finals.push_back(q(e->label));
            if (e->kind == "dag") dags.push_back(q(e->label) + (e->schedule.empty() ? "" : " (" + e->schedule + ")"));
        }
        if (!finals.empty()) o << "**" << T(L, "Final marts", "Витрины") << ":** " << join(finals, ", ") << "  \n";
        if (!dags.empty()) o << "**DAG:** " << join(dags, ", ") << "\n";
        o << "\n";
    }

    // Recalculation
    auto rec = recalcByTable(a);
    if (!rec.empty()) {
        o << "### \xF0\x9F\x94\x81 " << T(L, "Will recalculate", "Пересчитается") << "\n\n";
        o << T(L, "Values of these columns will differ from what the tables hold now.",
               "Значения этих колонок будут отличаться от того, что сейчас лежит в таблицах.")
          << "\n\n";
        o << "| " << T(L, "Hop", "Шаг") << " | " << T(L, "Table", "Таблица") << " | " << T(L, "Columns", "Колонки") << " | "
          << T(L, "From", "Из") << " |\n|:-:|---|---|---|\n";
        size_t shown = 0;
        for (const auto& t : rec) {
            if (++shown > static_cast<size_t>(opt.maxTree)) {
                o << "| | … | | |\n";
                break;
            }
            std::vector<std::string> cols;
            if (t.allRows) cols.push_back(T(L, "all rows", "все строки"));
            for (size_t i = 0; i < t.columns.size() && i < 12; ++i) cols.push_back(q(t.columns[i]));
            if (t.columns.size() > 12) cols.push_back("…");
            std::vector<std::string> via;
            for (size_t i = 0; i < t.via.size() && i < 4; ++i) via.push_back(q(t.via[i]));
            if (t.via.size() > 4) via.push_back("…");
            std::string name = q(a.label(t.table));
            if (t.final) name += " **" + roleText("final", L) + "**";
            o << "| " << t.hop << " | " << md(name) << " | " << md(join(cols, ", ")) << " | "
              << (t.hop == 0 ? T(L, "changed", "изменено") : md(join(via, ", "))) << " |\n";
        }
        o << "\n";
        std::vector<std::string> finals;
        for (const auto& t : rec) {
            if (t.final) finals.push_back(q(a.label(t.table)));
        }
        if (!finals.empty())
            o << "> " << T(L, "Final marts ", "Витрины ") << join(finals, ", ")
              << T(L, " will show other numbers from the next run. Rebuild the history (backfill) for the period that "
                      "reports need, or tell the people who read them.",
                   " начнут показывать другие цифры со следующего запуска. Пересчитайте историю (backfill) за нужный "
                   "отчётам период или предупредите тех, кто их читает.")
              << "\n\n";
    }

    if (!a.reviewers.empty()) {
        o << "### " << T(L, "Who to ask for review", "Кого позвать на ревью") << "\n\n";
        for (const auto& r : a.reviewers) {
            std::vector<std::string> rs;
            for (size_t i = 0; i < r.reasons.size() && i < 6; ++i) rs.push_back(q(r.reasons[i]));
            if (r.reasons.size() > 6) rs.push_back("…");
            o << "- " << r.owner << " — " << join(rs, ", ") << "\n";
        }
        o << "\n";
    }
    o << "<sub>dag2impact " << opt.version << " · " << T(L, "static analysis, nothing was run", "статический анализ, ничего не запускалось")
      << "</sub>\n";
    return o.str();
}

std::string renderJsonReport(const Analysis& a, const ReportOptions& opt) {
    std::ostringstream o;
    o << "{\n  \"tool\": \"dag2impact\",\n  \"version\": " << jstr(opt.version) << ",\n  \"base\": " << jstr(opt.base)
      << ",\n  \"head\": " << jstr(opt.head) << ",\n  \"verdict\": " << jstr(levelName(a.verdict)) << ",\n";
    int tables = 0;
    for (const auto& im : a.impacted) {
        const Entity* e = a.entity(im.id);
        tables += e && e->kind == "table";
    }
    o << "  \"summary\": {\"breaking\": " << a.count(Level::Breaking) << ", \"warning\": " << a.count(Level::Warning)
      << ", \"safe\": " << a.count(Level::Safe) << ", \"broken_links\": " << a.broken.size()
      << ", \"impacted_tables\": " << tables << ", \"impacted_finals\": " << a.affectedFinals()
      << ", \"impacted_dags\": " << a.affectedDags() << ", \"recalc_tables\": " << a.recalcTables()
      << ", \"recalc_finals\": " << a.recalcFinals() << ", \"changed_files\": " << a.changedFiles.size() << "},\n";
    o << "  \"changes\": [";
    for (size_t i = 0; i < a.changes.size(); ++i) {
        const Change& c = a.changes[i];
        o << (i ? "," : "") << "\n    {\"level\": " << jstr(levelName(c.level)) << ", \"kind\": " << jstr(kindCode(c.kind))
          << ", \"object\": " << jstr(c.object) << ", \"table\": " << jstr(c.table) << ", \"column\": " << jstr(c.column)
          << ", \"before\": " << jstr(c.before) << ", \"after\": " << jstr(c.after) << ", \"note\": " << jstr(c.note)
          << ", \"file\": " << jstr(c.file) << ", \"text\": " << jstr(describeChange(c, opt.lang)) << "}";
    }
    o << (a.changes.empty() ? "" : "\n  ") << "],\n  \"broken_links\": [";
    for (size_t i = 0; i < a.broken.size(); ++i) {
        const BrokenLink& b = a.broken[i];
        o << (i ? "," : "") << "\n    {\"table\": " << jstr(b.table) << ", \"reason\": " << jstr(b.reason)
          << ", \"column\": " << jstr(b.column) << ", \"detail\": " << jstr(b.detail) << ", \"readers\": " << jlist(b.readers)
          << ", \"uses\": [";
        for (size_t k = 0; k < b.uses.size(); ++k)
            o << (k ? ", " : "") << "{\"file\": " << jstr(b.uses[k].file) << ", \"text\": " << jstr(b.uses[k].text) << "}";
        o << "]}";
    }
    o << (a.broken.empty() ? "" : "\n  ") << "],\n  \"impacted\": [";
    for (size_t i = 0; i < a.impacted.size(); ++i) {
        const Impacted& im = a.impacted[i];
        const Entity* e = a.entity(im.id);
        auto ow = a.ownersOf.find(im.id);
        o << (i ? "," : "") << "\n    {\"id\": " << jstr(im.id) << ", \"kind\": " << jstr(e ? e->kind : "")
          << ", \"name\": " << jstr(a.label(im.id)) << ", \"role\": " << jstr(e ? e->role : "")
          << ", \"schedule\": " << jstr(e ? e->schedule : "") << ", \"hop\": " << im.hop << ", \"via\": " << jstr(im.via)
          << ", \"level\": " << jstr(levelName(im.level)) << ", \"causes\": " << jlist(im.causes)
          << ", \"owners\": " << jlist(ow == a.ownersOf.end() ? std::vector<std::string>() : ow->second) << "}";
    }
    o << (a.impacted.empty() ? "" : "\n  ") << "],\n  \"recalc\": [";
    for (size_t i = 0; i < a.recalc.size(); ++i) {
        const Recalc& r = a.recalc[i];
        std::vector<std::string> causes;
        for (size_t c : r.causes) causes.push_back(describeChange(a.changes[c], opt.lang));
        o << (i ? "," : "") << "\n    {\"table\": " << jstr(r.table) << ", \"name\": " << jstr(a.label(r.table))
          << ", \"column\": " << jstr(r.column) << ", \"all_rows\": " << (r.column.empty() ? "true" : "false")
          << ", \"hop\": " << r.hop << ", \"via\": " << jstr(r.via) << ", \"expr\": " << jstr(r.expr)
          << ", \"file\": " << jstr(r.file) << ", \"causes\": " << jlist(causes) << "}";
    }
    o << (a.recalc.empty() ? "" : "\n  ") << "],\n  \"reviewers\": [";
    for (size_t i = 0; i < a.reviewers.size(); ++i) {
        o << (i ? ", " : "") << "{\"owner\": " << jstr(a.reviewers[i].owner) << ", \"reasons\": " << jlist(a.reviewers[i].reasons)
          << "}";
    }
    o << "],\n  \"changed_files\": " << jlist(a.changedFiles) << ",\n  \"warnings\": " << jlist(a.warnings) << "\n}\n";
    return o.str();
}

// ---------------------------------------------------------------------------
// HTML
// ---------------------------------------------------------------------------

namespace {

struct Colors {
    const char* bg;
    const char* text;
    const char* muted;
    const char* border;
    const char* card;
    const char* accent;
    const char* redBg;
    const char* redFg;
    const char* yelBg;
    const char* yelFg;
    const char* grnBg;
    const char* grnFg;
    const char* orgBg;
    const char* orgFg;
    const char* greyBg;
    const char* greyFg;
    const char* blueBg;
    const char* blueFg;
};

const Colors kLight{"#ffffff", "#1f2328", "#656d76", "#d8dee4", "#f6f8fa", "#0969da", "#ffebe9", "#cf222e",
                    "#fff8c5", "#7d4e00", "#dafbe1", "#116329", "#fff1e5", "#bc4c00", "#eaeef2", "#424a53",
                    "#ddf4ff", "#0550ae"};
const Colors kDark{"#0d1117", "#e6edf3", "#8d96a0", "#30363d", "#161b22", "#4493f8", "#3c1618", "#ff7b72",
                   "#3b2a00", "#e3b341", "#0f3d1e", "#56d364", "#3d1d00", "#ffa657", "#21262d", "#b1bac4",
                   "#0c2d6b", "#79c0ff"};

std::string css(const Colors& c) {
    std::ostringstream o;
    o << "body { background-color: " << c.bg << "; color: " << c.text << "; }\n"
      << "a { color: " << c.accent << "; text-decoration: none; }\n"
      << ".muted, .why, .sub, th, .lbl { color: " << c.muted << "; }\n"
      << "th { background-color: " << c.card << "; border-bottom: 1px solid " << c.border << "; }\n"
      << "td.cell { border-bottom: 1px solid " << c.border << "; }\n"
      << "td.stat { background-color: " << c.card << "; border: 1px solid " << c.border << "; }\n"
      << ".num { color: " << c.text << "; }\n"
      << ".l-breaking { background-color: " << c.redBg << "; color: " << c.redFg << "; }\n"
      << ".l-warning { background-color: " << c.yelBg << "; color: " << c.yelFg << "; }\n"
      << ".l-safe, .r-source { background-color: " << c.grnBg << "; color: " << c.grnFg << "; }\n"
      << ".h-1 { background-color: " << c.orgBg << "; color: " << c.orgFg << "; }\n"
      << ".h-2 { background-color: " << c.yelBg << "; color: " << c.yelFg << "; }\n"
      << ".r-final, .dag { background-color: " << c.blueBg << "; color: " << c.blueFg << "; }\n"
      << ".r-intermediate, .r-temp, .r-other { background-color: " << c.greyBg << "; color: " << c.greyFg << "; }\n"
      << "td.broken { background-color: " << c.redBg << "; color: " << c.text << "; border-left: 3px solid " << c.redFg
      << "; }\n"
      << "td.verdict-breaking { border-left: 4px solid " << c.redFg << "; }\n"
      << "td.verdict-warning { border-left: 4px solid " << c.yelFg << "; }\n"
      << "td.verdict-safe { border-left: 4px solid " << c.grnFg << "; }\n"
      << "code, .tname { color: " << c.text << "; }\n"
      << ".n-breaking { color: " << c.redFg << "; } .n-warning { color: " << c.yelFg << "; } .n-safe { color: " << c.grnFg
      << "; }\n";
    return o.str();
}

const char* const kBaseCss = R"(body { font-family: "Segoe UI", -apple-system, "Helvetica Neue", Arial, sans-serif;
       font-size: 10pt; margin: 18px 22px; }
h1 { font-size: 17pt; font-weight: 600; margin: 0 0 2px 0; }
h2 { font-size: 13pt; font-weight: 600; margin: 22px 0 6px 0; }
code, .tname { font-family: "Cascadia Mono", Consolas, "SF Mono", Menlo, monospace; }
.sub { font-size: 9.5pt; margin: 0 0 12px 0; }
table { border-collapse: collapse; }
th { text-align: left; font-weight: 600; font-size: 9pt; padding: 6px 10px; }
td.cell { padding: 7px 10px; vertical-align: top; }
td.stat { padding: 10px 16px; }
.num { font-size: 18pt; font-weight: 600; }
.lbl { font-size: 9pt; }
.badge { font-size: 8.5pt; font-weight: 600; padding: 1px 7px; border-radius: 10px; white-space: nowrap; }
.why { font-size: 8.5pt; }
td.broken { padding: 8px 12px; }
td.verdict-breaking, td.verdict-warning, td.verdict-safe { padding: 4px 12px; }
.verdict { font-size: 15pt; font-weight: 600; }
svg text { font-family: "Segoe UI", -apple-system, Arial, sans-serif; }
)";

std::string badge(const std::string& cls, const std::string& text) {
    return "<span class=\"badge " + cls + "\">&nbsp;" + esc(text) + "&nbsp;</span>";
}

std::string levelBadge(Level l, const std::string& lang) {
    return badge(std::string("l-") + levelName(l), levelText(l, lang));
}

std::string hopBadge(const Analysis& a, const Impacted& im, const std::string& lang) {
    if (im.hop == 0) return levelBadge(ownLevel(a, im), lang);
    std::string t = (ru(lang) ? "шаг " : "hop ") + std::to_string(im.hop);
    return badge(im.hop == 1 ? "h-1" : "h-2", t);
}

std::string entityBadge(const Entity* e, const std::string& lang) {
    if (!e) return {};
    if (e->kind == "dag") return badge("dag", "DAG");
    if (e->kind == "table") {
        if (e->role.empty()) return badge("r-other", T(lang, "table", "таблица"));
        return badge("r-" + e->role, roleText(e->role, lang));
    }
    return badge("r-other", e->variant);
}

// The blast radius as an SVG picture, laid out by the dag2drawio layout.
std::string svgGraph(const Analysis& a, const std::string& lang, const Colors& c) {
    d2d::Graph g = impactGraph(a, lang);
    if (g.nodes().empty()) return {};
    d2d::LayoutOptions lo;
    lo.leftToRight = true;
    auto boxes = d2d::layoutGraph(g, lo);
    double w = 0, h = 0;
    for (const auto& kv : boxes) {
        w = std::max(w, kv.second.x + kv.second.w);
        h = std::max(h, kv.second.y + kv.second.h);
    }
    std::ostringstream o;
    o << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << w + 20 << "\" height=\"" << h + 20 << "\" viewBox=\"-10 -10 "
      << w + 20 << " " << h + 20 << "\" style=\"max-width: 100%; height: auto;\">\n"
      << "<defs><marker id=\"arr\" viewBox=\"0 0 10 10\" refX=\"10\" refY=\"5\" markerWidth=\"7\" markerHeight=\"7\" "
         "orient=\"auto-start-reverse\"><path d=\"M0,0 L10,5 L0,10 z\" fill=\""
      << c.muted << "\"/></marker></defs>\n";
    for (const auto& e : g.edges()) {
        auto ia = boxes.find(e.from), ib = boxes.find(e.to);
        if (ia == boxes.end() || ib == boxes.end()) continue;
        const auto& p = ia->second;
        const auto& r = ib->second;
        double x1 = p.x + p.w, y1 = p.y + p.h / 2, x2 = r.x, y2 = r.y + r.h / 2;
        double mx = (x1 + x2) / 2;
        o << "<path d=\"M" << x1 << "," << y1 << " C" << mx << "," << y1 << " " << mx << "," << y2 << " " << x2 << "," << y2
          << "\" fill=\"none\" stroke=\"" << c.muted << "\" stroke-width=\"1.3\" marker-end=\"url(#arr)\"/>\n";
    }
    for (const auto& n : g.nodes()) {
        auto it = boxes.find(n.id);
        if (it == boxes.end()) continue;
        const auto& b = it->second;
        ZoneColor zc = zoneColor(a.impact(n.id));
        bool dag = n.kind == d2d::NodeKind::Pipeline;
        o << "<g><title>" << esc(n.tooltip) << "</title><rect x=\"" << b.x << "\" y=\"" << b.y << "\" width=\"" << b.w
          << "\" height=\"" << b.h << "\" rx=\"" << (dag ? 4 : 10) << "\" fill=\"" << zc.fill << "\" stroke=\"" << zc.stroke
          << "\" stroke-width=\"" << (a.impact(n.id) && a.impact(n.id)->hop == 0 ? 2.2 : 1.2) << "\"/>"
          << "<text x=\"" << b.x + b.w / 2 << "\" y=\"" << b.y + (n.subtitle.empty() ? b.h / 2 + 4 : b.h / 2 - 2)
          << "\" text-anchor=\"middle\" font-size=\"12\" font-weight=\"600\" fill=\"#1f2328\">" << esc(n.label) << "</text>";
        if (!n.subtitle.empty()) {
            o << "<text x=\"" << b.x + b.w / 2 << "\" y=\"" << b.y + b.h / 2 + 13
              << "\" text-anchor=\"middle\" font-size=\"10\" fill=\"#57606a\">" << esc(d2d::split(n.subtitle, '\n')[0])
              << "</text>";
        }
        o << "</g>\n";
    }
    o << "</svg>\n";
    return o.str();
}

}  // namespace

std::string renderHtml(const Analysis& a, const ReportOptions& opt, const std::string& theme, bool full, bool svg) {
    const std::string& L = opt.lang;
    std::ostringstream o;
    o << "<!DOCTYPE html>\n<html lang=\"" << (ru(L) ? "ru" : "en") << "\">\n<head>\n<meta charset=\"utf-8\">\n"
      << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>dag2impact: "
      << esc(opt.base) << " → " << esc(opt.head) << "</title>\n<style>\n"
      << kBaseCss;
    const Colors& colors = theme == "dark" ? kDark : kLight;
    o << css(colors);
    if (theme == "auto") o << "@media (prefers-color-scheme: dark) {\n" << css(kDark) << "}\n";
    if (!full) o << "body { margin: 6px 12px; } h2 { margin-top: 16px; }\n";
    o << "</style>\n</head>\n<body>\n";

    const std::string verdictCls = std::string("verdict-") + (a.changes.empty() ? "safe" : levelName(a.verdict));
    if (full) {
        o << "<h1>dag2impact</h1>\n<p class=\"sub\"><code>" << esc(opt.base) << "</code> → <code>" << esc(opt.head)
          << "</code> · " << T(L, "static analysis, nothing was run", "статический анализ, ничего не запускалось")
          << (opt.version.empty() ? "" : " · " + opt.version) << "</p>\n";
    }
    o << "<table><tr><td class=\"" << verdictCls << "\"><span class=\"verdict\">" << esc(verdictTitle(a, L))
      << "</span></td></tr></table>\n";
    if (full) {
        int tables = 0;
        for (const auto& im : a.impacted) {
            const Entity* e = a.entity(im.id);
            tables += e && e->kind == "table";
        }
        struct Stat {
            int n;
            std::string label;
            const char* cls;
        };
        std::vector<Stat> stats = {{a.count(Level::Breaking), levelText(Level::Breaking, L), "n-breaking"},
                                   {a.count(Level::Warning), levelText(Level::Warning, L), "n-warning"},
                                   {a.count(Level::Safe), levelText(Level::Safe, L), "n-safe"},
                                   {static_cast<int>(a.broken.size()), T(L, "broken links", "битых связей"), "n-breaking"},
                                   {tables, T(L, "tables affected", "задето таблиц"), ""},
                                   {a.affectedFinals(), T(L, "final marts", "витрин"), ""},
                                   {a.affectedDags(), "DAG", ""}};
        o << "<table cellspacing=\"8\" style=\"margin: 6px 0 0 -8px;\"><tr>";
        for (const auto& s : stats) {
            o << "<td class=\"stat\"><div class=\"num " << s.cls << "\">" << s.n << "</div><div class=\"lbl\">"
              << esc(s.label) << "</div></td>";
        }
        o << "</tr></table>\n";
    }

    if (!a.broken.empty()) {
        o << "<h2>" << T(L, "Broken links", "Битые связи") << "</h2>\n<table width=\"100%\" cellspacing=\"0\">";
        for (const auto& b : a.broken) {
            o << "<tr><td class=\"broken\">" << codeHtml(brokenText(b, a, L));
            for (const auto& u : b.uses) {
                o << "<br><span class=\"why\"><code>" << esc(u.file) << "</code> — <code>" << esc(u.text) << "</code></span>";
            }
            o << "</td></tr><tr><td style=\"height: 6px;\"></td></tr>";
        }
        o << "</table>\n";
    }

    if (!a.changes.empty()) {
        o << "<h2>" << T(L, "Changes", "Изменения") << "</h2>\n<table width=\"100%\" cellspacing=\"0\"><tr><th></th><th>"
          << T(L, "Object", "Объект") << "</th><th>" << T(L, "Change", "Изменение") << "</th><th>" << T(L, "Where", "Где")
          << "</th></tr>\n";
        std::vector<const Change*> list;
        for (const auto& c : a.changes) list.push_back(&c);
        std::stable_sort(list.begin(), list.end(), [](const Change* x, const Change* y) { return x->level > y->level; });
        for (const Change* c : list) {
            std::string obj = changeObject(a, *c);
            o << "<tr><td class=\"cell\">" << levelBadge(c->level, L) << "</td><td class=\"cell\"><code>" << esc(obj)
              << "</code>" << (startsWith(c->object, "dag:") ? " " + badge("dag", "DAG") : std::string()) << "</td><td class=\"cell\">"
              << codeHtml(describeChange(*c, L));
            if (!c->note.empty()) o << "<br><span class=\"why\">" << esc(explain(c->note, L)) << "</span>";
            o << "</td><td class=\"cell\"><span class=\"why\"><code>" << esc(c->file) << "</code></span></td></tr>\n";
        }
        o << "</table>\n";
    }

    if (!a.impacted.empty()) {
        o << "<h2>" << T(L, "Blast radius", "Радиус поражения") << "</h2>\n";
        if (svg) o << svgGraph(a, L, colors);
        o << "<table width=\"100%\" cellspacing=\"0\"><tr><th></th><th>" << T(L, "Table or DAG", "Таблица или DAG") << "</th><th>"
          << T(L, "Kind", "Тип") << "</th><th>" << T(L, "Reached from", "Через") << "</th><th>" << T(L, "Owners", "Владельцы")
          << "</th></tr>\n";
        for (const auto& im : a.impacted) {
            const Entity* e = a.entity(im.id);
            std::string meta = e && e->kind == "dag" && !e->schedule.empty() ? " <span class=\"why\"><code>" + esc(e->schedule) + "</code></span>" : "";
            auto ow = a.ownersOf.find(im.id);
            o << "<tr><td class=\"cell\">" << hopBadge(a, im, L) << "</td><td class=\"cell\"><code>" << esc(a.label(im.id))
              << "</code>" << meta << "</td><td class=\"cell\">" << entityBadge(e, L) << "</td><td class=\"cell\"><span class=\"why\">"
              << (im.via.empty() ? std::string("—") : "<code>" + esc(a.label(im.via)) + "</code>") << "</span></td><td class=\"cell\">"
              << (ow == a.ownersOf.end() ? std::string() : esc(join(ow->second, " "))) << "</td></tr>\n";
        }
        o << "</table>\n";
    }

    auto rec = recalcByTable(a);
    if (!rec.empty()) {
        o << "<h2>" << T(L, "Will recalculate", "Пересчитается") << "</h2>\n<p class=\"why\">"
          << T(L, "Values of these columns will differ from what the tables hold now.",
               "Значения этих колонок будут отличаться от того, что сейчас лежит в таблицах.")
          << "</p>\n<table width=\"100%\" cellspacing=\"0\"><tr><th>" << T(L, "Hop", "Шаг") << "</th><th>"
          << T(L, "Table", "Таблица") << "</th><th>" << T(L, "Columns", "Колонки") << "</th><th>" << T(L, "From", "Из")
          << "</th></tr>\n";
        for (const auto& t : rec) {
            std::string cols = t.allRows ? "<b>" + esc(T(L, "all rows", "все строки")) + "</b>" : std::string();
            for (const auto& c : t.columns) cols += (cols.empty() ? "" : ", ") + std::string("<code>") + esc(c) + "</code>";
            std::string via;
            for (const auto& v : t.via) via += (via.empty() ? "" : ", ") + std::string("<code>") + esc(v) + "</code>";
            o << "<tr><td class=\"cell\">" << t.hop << "</td><td class=\"cell\"><code>" << esc(a.label(t.table)) << "</code>"
              << (t.final ? " " + badge("r-final", roleText("final", L)) : std::string()) << "</td><td class=\"cell\">" << cols
              << "</td><td class=\"cell\"><span class=\"why\">"
              << (t.hop == 0 ? esc(T(L, "changed", "изменено")) : via) << "</span></td></tr>\n";
        }
        o << "</table>\n";
    }

    if (!a.reviewers.empty()) {
        o << "<h2>" << T(L, "Who to ask for review", "Кого позвать на ревью") << "</h2>\n<table cellspacing=\"0\">";
        for (const auto& r : a.reviewers) {
            o << "<tr><td class=\"cell\"><b>" << esc(r.owner) << "</b></td><td class=\"cell\"><span class=\"why\">"
              << esc(join(r.reasons, ", ")) << "</span></td></tr>";
        }
        o << "</table>\n";
    }
    if (!a.warnings.empty() && full) {
        o << "<h2>" << T(L, "Notes", "Замечания") << "</h2>\n<p class=\"why\">";
        for (size_t i = 0; i < a.warnings.size() && i < 30; ++i) o << esc(a.warnings[i]) << "<br>";
        o << "</p>\n";
    }
    o << "</body>\n</html>\n";
    return o.str();
}

// ---------------------------------------------------------------------------
// History
// ---------------------------------------------------------------------------

namespace {

std::string stepLevelEmoji(const HistoryStep& s) {
    if (!s.analyzed || s.analysis.changes.empty()) return "\xE2\x9A\xAA";  // white circle
    return levelEmoji(s.analysis.verdict);
}

std::vector<const HistoryStep*> stepsWithChanges(const HistoryResult& h) {
    std::vector<const HistoryStep*> r;
    for (auto it = h.steps.rbegin(); it != h.steps.rend(); ++it) {
        if (it->analyzed && !it->analysis.changes.empty()) r.push_back(&*it);
    }
    return r;
}

std::string objectText(const Analysis& a, const Change& c) {
    if (startsWith(c.object, "dag:")) return "DAG " + a.label(c.object);
    if (startsWith(c.object, "file:")) return changeObject(a, c);
    return a.label(c.object);
}

}  // namespace

std::string renderHistoryMarkdown(const HistoryResult& h, const ReportOptions& opt) {
    const std::string& L = opt.lang;
    std::ostringstream o;
    auto steps = stepsWithChanges(h);
    o << "## dag2impact: " << T(L, "history of ", "история ") << q(h.range) << "\n\n";
    o << h.steps.size() << T(L, " commits, ", " коммитов, ") << steps.size()
      << T(L, " with changes in contracts or data", " с изменениями контрактов или данных") << " · "
      << levelEmoji(Level::Breaking) << " " << h.count(Level::Breaking) << " · " << levelEmoji(Level::Warning) << " "
      << h.count(Level::Warning) << " · " << levelEmoji(Level::Safe) << " " << h.count(Level::Safe) << "\n\n";
    if (steps.empty()) {
        o << T(L, "No changes in DDL, SQL or DAGs.", "Изменений DDL, SQL и DAG нет.") << "\n";
        return o.str();
    }
    o << "| | " << T(L, "Date", "Дата") << " | " << T(L, "Commit", "Коммит") << " | " << T(L, "Author", "Автор") << " | "
      << T(L, "Subject", "Описание") << " | " << levelEmoji(Level::Breaking) << " | " << levelEmoji(Level::Warning) << " | "
      << levelEmoji(Level::Safe) << " | " << T(L, "Broken", "Битые") << " | " << T(L, "Recalc. marts", "Пересчёт витрин")
      << " |\n|---|---|---|---|---|:-:|:-:|:-:|:-:|:-:|\n";
    for (const HistoryStep* s : steps) {
        const Analysis& a = s->analysis;
        o << "| " << stepLevelEmoji(*s) << " | " << s->commit.date << " | " << q(s->commit.shortId) << " | "
          << md(s->commit.author) << " | " << md(s->commit.subject) << " | " << a.count(Level::Breaking) << " | "
          << a.count(Level::Warning) << " | " << a.count(Level::Safe) << " | " << a.broken.size() << " | "
          << a.recalcFinals() << " |\n";
    }
    o << "\n### " << T(L, "Commits", "Коммиты") << "\n\n";
    for (const HistoryStep* s : steps) {
        const Analysis& a = s->analysis;
        o << "#### " << stepLevelEmoji(*s) << " " << s->commit.date << " · " << q(s->commit.shortId) << " · "
          << md(s->commit.subject) << " — " << md(s->commit.author) << "\n\n";
        std::vector<const Change*> list;
        for (const auto& c : a.changes) list.push_back(&c);
        std::stable_sort(list.begin(), list.end(), [](const Change* x, const Change* y) { return x->level > y->level; });
        size_t shown = 0;
        for (const Change* c : list) {
            if (++shown > 30) {
                o << "- … (" << list.size() - 30 << ")\n";
                break;
            }
            o << "- " << levelEmoji(c->level) << " " << q(objectText(a, *c)) << ": " << describeChange(*c, L);
            if (!c->file.empty()) o << " · " << q(c->file);
            o << "\n";
        }
        for (const auto& b : a.broken) o << "- \xE2\x9B\x94 " << brokenText(b, a, L) << "\n";
        auto rec = recalcByTable(a);
        if (!rec.empty()) {
            std::vector<std::string> names;
            for (const auto& t : rec) {
                std::string n = q(a.label(t.table));
                if (t.allRows) n += " (" + T(L, "all rows", "все строки") + ")";
                else if (!t.columns.empty()) n += " (" + join(t.columns, ", ") + ")";
                names.push_back(n);
            }
            o << "- \xF0\x9F\x94\x81 " << T(L, "Recalculated: ", "Пересчитается: ") << join(names, ", ") << "\n";
        }
        o << "\n";
    }
    auto timeline = historyTimeline(h);
    if (!timeline.empty()) {
        o << "### " << T(L, "History of tables, columns and DAGs", "История таблиц, колонок и DAG") << "\n\n<details><summary>"
          << timeline.size() << T(L, " objects", " объектов") << "</summary>\n\n";
        for (const auto& kv : timeline) {
            o << "- " << q(kv.first) << ": ";
            std::vector<std::string> ev;
            for (const auto& e : kv.second) {
                const HistoryStep& s = h.steps[e.step];
                const Change& c = s.analysis.changes[e.change];
                ev.push_back(s.commit.date + " " + q(s.commit.shortId) + " " + levelEmoji(c.level) + " " +
                             describeChange(c, L));
            }
            o << join(ev, " → ") << "\n";
        }
        o << "\n</details>\n\n";
    }
    o << "<sub>dag2impact " << opt.version << " · "
      << T(L, "static analysis, nothing was run", "статический анализ, ничего не запускалось") << "</sub>\n";
    return o.str();
}

std::string renderHistoryJson(const HistoryResult& h, const ReportOptions& opt) {
    std::ostringstream o;
    auto steps = stepsWithChanges(h);
    int analyzed = 0;
    for (const auto& s : h.steps) analyzed += s.analyzed;
    o << "{\n  \"tool\": \"dag2impact\",\n  \"version\": " << jstr(opt.version) << ",\n  \"range\": " << jstr(h.range)
      << ",\n  \"summary\": {\"commits\": " << h.steps.size() << ", \"analyzed\": " << analyzed
      << ", \"with_changes\": " << steps.size() << ", \"breaking\": " << h.count(Level::Breaking)
      << ", \"warning\": " << h.count(Level::Warning) << ", \"safe\": " << h.count(Level::Safe) << "},\n  \"commits\": [";
    for (size_t i = 0; i < h.steps.size(); ++i) {
        const HistoryStep& s = h.steps[i];
        const Analysis& a = s.analysis;
        o << (i ? "," : "") << "\n    {\"id\": " << jstr(s.commit.id) << ", \"short\": " << jstr(s.commit.shortId)
          << ", \"parent\": " << jstr(s.commit.parent) << ", \"date\": " << jstr(s.commit.date)
          << ", \"author\": " << jstr(s.commit.author) << ", \"subject\": " << jstr(s.commit.subject)
          << ", \"analyzed\": " << (s.analyzed ? "true" : "false")
          << ", \"verdict\": " << jstr(a.changes.empty() ? "none" : levelName(a.verdict)) << ", \"files\": " << jlist(s.files)
          << ",\n     \"changes\": [";
        for (size_t k = 0; k < a.changes.size(); ++k) {
            const Change& c = a.changes[k];
            o << (k ? ", " : "") << "{\"level\": " << jstr(levelName(c.level)) << ", \"kind\": " << jstr(kindCode(c.kind))
              << ", \"object\": " << jstr(c.object) << ", \"name\": " << jstr(objectText(a, c))
              << ", \"column\": " << jstr(c.column) << ", \"before\": " << jstr(c.before) << ", \"after\": " << jstr(c.after)
              << ", \"file\": " << jstr(c.file) << ", \"text\": " << jstr(describeChange(c, opt.lang)) << "}";
        }
        o << "],\n     \"broken_links\": [";
        for (size_t k = 0; k < a.broken.size(); ++k) o << (k ? ", " : "") << jstr(brokenText(a.broken[k], a, opt.lang));
        o << "],\n     \"recalc\": [";
        for (size_t k = 0; k < a.recalc.size(); ++k) {
            const Recalc& r = a.recalc[k];
            o << (k ? ", " : "") << "{\"name\": " << jstr(a.label(r.table)) << ", \"column\": " << jstr(r.column)
              << ", \"hop\": " << r.hop << "}";
        }
        o << "]}";
    }
    o << (h.steps.empty() ? "" : "\n  ") << "],\n  \"objects\": [";
    auto timeline = historyTimeline(h);
    for (size_t i = 0; i < timeline.size(); ++i) {
        o << (i ? "," : "") << "\n    {\"name\": " << jstr(timeline[i].first) << ", \"events\": [";
        for (size_t k = 0; k < timeline[i].second.size(); ++k) {
            const auto& e = timeline[i].second[k];
            const HistoryStep& s = h.steps[e.step];
            const Change& c = s.analysis.changes[e.change];
            o << (k ? ", " : "") << "{\"commit\": " << jstr(s.commit.shortId) << ", \"date\": " << jstr(s.commit.date)
              << ", \"level\": " << jstr(levelName(c.level)) << ", \"kind\": " << jstr(kindCode(c.kind))
              << ", \"text\": " << jstr(describeChange(c, opt.lang)) << "}";
        }
        o << "]}";
    }
    o << (timeline.empty() ? "" : "\n  ") << "]\n}\n";
    return o.str();
}

std::string renderHistoryHtml(const HistoryResult& h, const ReportOptions& opt, const std::string& theme, bool full) {
    const std::string& L = opt.lang;
    std::ostringstream o;
    o << "<!DOCTYPE html>\n<html lang=\"" << (ru(L) ? "ru" : "en") << "\">\n<head>\n<meta charset=\"utf-8\">\n"
      << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>dag2impact: "
      << esc(h.range) << "</title>\n<style>\n"
      << kBaseCss;
    o << css(theme == "dark" ? kDark : kLight);
    if (theme == "auto") o << "@media (prefers-color-scheme: dark) {\n" << css(kDark) << "}\n";
    if (!full) o << "body { margin: 6px 12px; } h2 { margin-top: 16px; }\n";
    o << "</style>\n</head>\n<body>\n";
    auto steps = stepsWithChanges(h);
    if (full) {
        o << "<h1>dag2impact</h1>\n<p class=\"sub\">" << T(L, "History of ", "История ") << "<code>" << esc(h.range)
          << "</code> · " << T(L, "static analysis, nothing was run", "статический анализ, ничего не запускалось")
          << (opt.version.empty() ? "" : " · " + opt.version) << "</p>\n";
    }
    struct Stat {
        int n;
        std::string label;
        const char* cls;
    };
    std::vector<Stat> stats = {{static_cast<int>(h.steps.size()), T(L, "commits", "коммитов"), ""},
                               {static_cast<int>(steps.size()), T(L, "with changes", "с изменениями"), ""},
                               {h.stepsWith(Level::Breaking), T(L, "breaking commits", "ломающих коммитов"), "n-breaking"},
                               {h.count(Level::Breaking), levelText(Level::Breaking, L), "n-breaking"},
                               {h.count(Level::Warning), levelText(Level::Warning, L), "n-warning"},
                               {h.count(Level::Safe), levelText(Level::Safe, L), "n-safe"}};
    o << "<table cellspacing=\"8\" style=\"margin: 6px 0 0 -8px;\"><tr>";
    for (const auto& s : stats) {
        o << "<td class=\"stat\"><div class=\"num " << s.cls << "\">" << s.n << "</div><div class=\"lbl\">" << esc(s.label)
          << "</div></td>";
    }
    o << "</tr></table>\n";
    if (steps.empty()) {
        o << "<p>" << T(L, "No changes in DDL, SQL or DAGs.", "Изменений DDL, SQL и DAG нет.") << "</p>\n</body>\n</html>\n";
        return o.str();
    }
    o << "<h2>" << T(L, "Commits", "Коммиты") << "</h2>\n";
    for (const HistoryStep* s : steps) {
        const Analysis& a = s->analysis;
        o << "<p style=\"margin: 14px 0 4px 0;\">" << levelBadge(a.verdict, L) << " <b>" << esc(s->commit.subject)
          << "</b><br><span class=\"why\">" << esc(s->commit.date) << " · <code>" << esc(s->commit.shortId) << "</code> · "
          << esc(s->commit.author) << "</span></p>\n<table width=\"100%\" cellspacing=\"0\">";
        std::vector<const Change*> list;
        for (const auto& c : a.changes) list.push_back(&c);
        std::stable_sort(list.begin(), list.end(), [](const Change* x, const Change* y) { return x->level > y->level; });
        for (const Change* c : list) {
            o << "<tr><td class=\"cell\" style=\"width: 90px;\">" << levelBadge(c->level, L) << "</td><td class=\"cell\"><code>"
              << esc(objectText(a, *c)) << "</code></td><td class=\"cell\">" << codeHtml(describeChange(*c, L))
              << "</td><td class=\"cell\"><span class=\"why\"><code>" << esc(c->file) << "</code></span></td></tr>\n";
        }
        for (const auto& b : a.broken)
            o << "<tr><td class=\"cell\">" << levelBadge(Level::Breaking, L) << "</td><td class=\"cell broken\" colspan=\"3\">"
              << codeHtml(brokenText(b, a, L)) << "</td></tr>\n";
        auto rec = recalcByTable(a);
        if (!rec.empty()) {
            std::string names;
            for (const auto& t : rec) {
                names += (names.empty() ? "" : ", ") + std::string("<code>") + esc(a.label(t.table)) + "</code>";
                if (t.final) names += " " + badge("r-final", roleText("final", L));
            }
            o << "<tr><td class=\"cell\"><span class=\"why\">" << T(L, "recalc", "пересчёт")
              << "</span></td><td class=\"cell\" colspan=\"3\">" << names << "</td></tr>\n";
        }
        o << "</table>\n";
    }
    auto timeline = historyTimeline(h);
    if (!timeline.empty()) {
        o << "<h2>" << T(L, "History of tables, columns and DAGs", "История таблиц, колонок и DAG") << "</h2>\n"
          << "<table width=\"100%\" cellspacing=\"0\">";
        for (const auto& kv : timeline) {
            o << "<tr><td class=\"cell\"><code>" << esc(kv.first) << "</code></td><td class=\"cell\">";
            for (const auto& e : kv.second) {
                const HistoryStep& s = h.steps[e.step];
                const Change& c = s.analysis.changes[e.change];
                o << levelBadge(c.level, L) << " <span class=\"why\">" << esc(s.commit.date) << " <code>"
                  << esc(s.commit.shortId) << "</code></span> " << codeHtml(describeChange(c, L)) << "<br>";
            }
            o << "</td></tr>\n";
        }
        o << "</table>\n";
    }
    o << "</body>\n</html>\n";
    return o.str();
}

}  // namespace imp
