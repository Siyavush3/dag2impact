// SPDX-License-Identifier: MIT
#include "i18n.hpp"

#include <QHash>
#include <QLocale>

namespace gui {

namespace {

Lang gLang = Lang::En;

const QHash<QString, QString>& russian() {
    static const QHash<QString, QString> t = [] {
        QHash<QString, QString> m;
        auto add = [&m](const char* en, const char* ru) { m.insert(QString::fromUtf8(en), QString::fromUtf8(ru)); };
        add("&File", "&Файл");
        add("Error path", "Путь ошибки");
        add("Only problems", "Только проблемы");
        add("Hide safe changes and what only they reach", "Скрыть безопасные изменения и то, что задевают только они");
        add("Find a table or DAG", "Найти таблицу или DAG");
        add("Show all", "Показать всё");
        add("changed: breaking", "изменено: ломает");
        add("changed: attention", "изменено: внимание");
        add("at risk below", "под угрозой ниже");
        add("fails", "упадёт");
        add("A thick border is a final mart. A click on a card keeps only its path.", "Толстая рамка — витрина. Нажмите на карточку, чтобы оставить только её путь.");
        add("Path from the MR", "Путь от MR");
        add("Columns from left to right: the MR, the files it changes, the tables and DAGs they change, and everything below them down to the final marts. Click a card to keep only its path.", "Колонки слева направо: MR, файлы, которые он меняет, таблицы и DAG, которые меняют эти файлы, и всё ниже по графу до витрин. Нажмите на карточку, чтобы оставить только её путь.");
        add("Ways to the final marts", "Пути до витрин");
        add("The changes reach no final mart.", "Изменения не доходят до витрин.");
        add("Will fail at run time", "Упадёт при запуске");
        add("Changed in the MR", "Изменено в MR");
        add("At risk: %1 from the change", "Под угрозой: %1 от изменения");
        add("Changed file", "Изменённый файл");
        add("Final marts below", "Витрины ниже");
        add("Also below", "Ещё ниже");
        add("Nothing below it in the graph.", "Ниже по графу ничего нет.");
        add("Show the whole graph", "Показать весь граф");
        add("Show the path on the graph", "Показать путь на графе");
        add("&Help", "&Справка");
        add("&Language", "&Язык");
        add("&Theme", "&Тема");
        add("All files", "Все файлы");
        add("As in the system", "Как в системе");
        add("Cannot write the file:", "Не удалось записать файл:");
        add("DAG (whole)", "DAG целиком");
        add("DAG / flow", "DAG / поток");
        add("DAGs", "DAG");
        add("Dark", "Тёмная");
        add("Dataset", "Датасет");
        add("Defined in", "Где описано");
        add("Dialect", "Диалект");
        add("Documentation", "Документация");
        add("Done in %1 s: %2 files written", "Готово за %1 с: записано файлов: %2");
        add("Downstream", "Исходящие");
        add("Error", "Ошибка");
        add("Exit", "Выход");
        add("External object", "Внешний объект");
        add("External system", "Внешняя система");
        add("Files: %1", "Файлы: %1");
        add("Fit", "Целиком");
        add("Folder", "Папка");
        add("Kafka topic", "Топик Kafka");
        add("Light", "Светлая");
        add("Log", "Журнал");
        add("Object storage", "Объектное хранилище");
        add("Open folder", "Открыть папку");
        add("Open in draw.io", "Открыть в draw.io");
        add("Open output folder", "Открыть папку с результатом");
        add("Output folder", "Папка для результата");
        add("Ready", "Готово к работе");
        add("Report", "Отчёт");
        add("Report a problem", "Сообщить о проблеме");
        add("Report to read in a browser", "Отчёт для чтения в браузере");
        add("Role", "Роль");
        add("SELECT query", "Запрос SELECT");
        add("SQL file", "Файл SQL");
        add("Schema", "Схема БД");
        add("Skip", "Пропустить");
        add("Table", "Таблица");
        add("Task", "Задача");
        add("Task group", "Группа задач");
        add("Upstream", "Входящие");
        add("View", "Представление");
        add("Working...", "Идёт работа...");
        add("detect automatically", "определить автоматически");
        add("error: ", "ошибка: ");
        add("final (only written)", "итоговая (только запись)");
        add("intermediate", "промежуточная");
        add("source (only read)", "источник (только чтение)");
        add("to", "в");
        add("warning: ", "предупреждение: ");
        add(" hops", " шаг.");
        add("%1 hops", "шагов: %1");
        add("%1 hops away", "%1 шаг. ниже");
        add("1 hop", "1 шаг");
        add("2+ hops", "2+ шага");
        add("1. What to compare", "1. Что сравниваем");
        add("2. Analysis", "2. Анализ");
        add("3. Output", "3. Результат");
        add("<h3>dag2impact</h3>"
                "<p>The blast radius of a pull request for data pipelines.</p>"
                "<ol><li>Choose the project before and after the change: two folders, or a git repository with two branches or commits.</li>"
                "<li>Press <b>Analyze</b>. DDL, SQL and Airflow DAGs are read without running anything.</li>"
                "<li>See which changes break contracts, which tables, marts and DAGs are downstream, and who to ask for review.</li></ol>"
                "<p>Copy the Markdown into the pull request, or open the impact in draw.io.</p>",
            "<h3>dag2impact</h3>"
                "<p>Радиус поражения pull request для пайплайнов данных.</p>"
                "<ol><li>Выберите проект до и после изменения: две папки или git-репозиторий с двумя ветками или коммитами.</li>"
                "<li>Нажмите <b>Анализировать</b>. DDL, SQL и DAG Airflow читаются без запуска.</li>"
                "<li>Смотрите, какие изменения ломают контракты, какие таблицы, витрины и DAG ниже по графу и кого позвать на ревью.</li></ol>"
                "<p>Скопируйте Markdown в pull request или откройте схему в draw.io.</p>");
        add("About dag2impact", "О программе dag2impact");
        add("After", "После");
        add("All changes", "Все изменения");
        add("Analyze", "Анализировать");
        add("Analyzing...", "Анализ...");
        add("Base", "Base");
        add("Base: the state before the change", "Base: состояние до изменения");
        add("Because of", "Из-за");
        add("Before", "До");
        add("Blast radius", "Радиус поражения");
        add("Branches: %1, tags: %2", "Веток: %1, тегов: %2");
        add("Breaking", "Ломает");
        add("Breaking and warnings", "Ломает и внимание");
        add("Breaking changes: contracts of tables or DAGs are broken",
            "Ломающие изменения: нарушены контракты таблиц или DAG");
        add("Broken link", "Битая связь");
        add("Broken link: ", "Битая связь: ");
        add("Change", "Изменение");
        add("Changed", "Изменено");
        add("Changed files: %1", "Изменено файлов: %1");
        add("Changes", "Изменения");
        add("Changes that need attention", "Изменения требуют внимания");
        add("Choose both folders: before and after the change.", "Выберите обе папки: до и после изменения.");
        add("Choose the base revision: a branch, tag or commit.",
            "Выберите базовую ревизию: ветку, тег или коммит.");
        add("Choose the git repository.", "Выберите git-репозиторий.");
        add("Choose two states of the project and press \"Analyze\".",
            "Выберите два состояния проекта и нажмите «Анализировать».");
        add("Comment for the pull request", "Комментарий для pull request");
        add("Copy Markdown for the PR", "Скопировать Markdown для PR");
        add("DAGs only", "Только DAG");
        add("Depth", "Глубина");
        add("Distance", "Расстояние");
        add("Done: %1", "Готово: %1");
        add("Files are read with git, without checkout. Head can be the working tree with uncommitted changes.",
            "Файлы читаются через git, без checkout. Head может быть рабочей копией с незакоммиченными изменениями.");
        add("Folder not found: ", "Папка не найдена: ");
        add("For CI gates", "Для проверок в CI");
        add("Git repository", "Git-репозиторий");
        add("Git repository: two revisions", "Git-репозиторий: две ревизии");
        add("Graph from", "Граф из");
        add("Head", "Head");
        add("Head: the state after the change", "Head: состояние после изменения");
        add("Level", "Уровень");
        add("List by distance", "Список по расстоянию");
        add("MIT License. Uses the cores of dag2drawio and ddl2dq.",
            "Лицензия MIT. Использует ядра dag2drawio и ddl2dq.");
        add("Markdown copied: paste it into the pull request comment",
            "Markdown скопирован: вставьте его в комментарий к pull request");
        add("No changes in DDL, SQL or DAGs", "Изменений в DDL, SQL и DAG нет");
        add("No program opens .drawio files. Install draw.io Desktop, or open the file at app.diagrams.net:",
            "Нет программы для файлов .drawio. Установите draw.io Desktop или откройте файл на app.diagrams.net:");
        add("Not a git repository: ", "Не git-репозиторий: ");
        add("Not affected", "Не задето");
        add("Nothing at this level.", "На этом уровне ничего нет.");
        add("Nothing downstream in the graph.", "Ниже по графу ничего нет.");
        add("Nothing is affected.", "Ничего не задето.");
        add("Object", "Объект");
        add("Open the impact in draw.io", "Открыть схему в draw.io");
        add("Owners", "Владельцы");
        add("Owners file", "Файл владельцев");
        add("Paths to skip, comma separated, * and ? allowed",
            "Пути, которые пропустить, через запятую; можно * и ?");
        add("Read branches and commits again", "Перечитать ветки и коммиты");
        add("Report language", "Язык отчёта");
        add("Repository", "Репозиторий");
        add("Review: ", "Ревью: ");
        add("SQL and DAGs", "SQL и DAG");
        add("SQL only", "Только SQL");
        add("Safe", "Безопасно");
        add("Safe changes", "Безопасные изменения");
        add("Show", "Показать");
        add("Table or DAG", "Таблица или DAG");
        add("Tables and DAGs reached: %1", "Задето таблиц и DAG: %1");
        add("The blast radius as a diagram", "Радиус поражения в виде схемы");
        add("The blast radius of a pull request for data pipelines: schema changes that break contracts, affected tables, marts and DAGs, reviewers. Works offline, reads files only.",
            "Радиус поражения pull request для пайплайнов данных: изменения схем, которые ломают контракты, задетые таблицы, витрины и DAG, ревьюеры. Работает офлайн, только читает файлы.");
        add("Tree: what is reached from what", "Дерево: что от чего задето");
        add("Two copies of the project with DDL, SQL and DAG code. Drop two folders here.",
            "Две копии проекта с DDL, SQL и кодом DAG. Можно перетащить сюда две папки.");
        add("Two folders", "Две папки");
        add("Warning", "Внимание");
        add("Warnings", "Внимание");
        add("Warnings: %1 (see Log)", "Предупреждений: %1 (см. Журнал)");
        add("Where", "Где");
        add("Working tree (uncommitted)", "Рабочая копия (не закоммичено)");
        add("base: the project before the change", "base: проект до изменения");
        add("breaking", "ломает");
        add("broken links", "битых связей");
        add("changed", "изменено");
        add("draw.io: only the affected nodes", "draw.io: только задетые узлы");
        add("final marts", "витрин");
        add("head: the project with the change", "head: проект с изменением");
        add("no limit", "без ограничения");
        add("not affected", "не задето");
        add("owners.yml or CODEOWNERS: who to ask for review. By default the files of the head are used.",
            "owners.yml или CODEOWNERS: кого звать на ревью. По умолчанию берутся файлы из head.");
        add("safe", "безопасно");
        add("warnings", "внимание");
        add("marts to recalc.", "витрин к пересчёту");
        add("Recalculation", "Пересчёт");
        add("History", "История");
        add("Table and columns", "Таблица и колонки");
        add("Hop", "Шаг");
        add("From", "Из");
        add("How it is computed now", "Как считается теперь");
        add("Branch", "Ветка");
        add("A branch, a tag or a range such as v1.0..main", "Ветка, тег или диапазон, например v1.0..main");
        add("Commits", "Коммиты");
        add("all", "все");
        add("The latest N commits of the branch (first parents: merges of pull requests)", "Последние N коммитов ветки (по первым родителям, то есть merge pull request)");
        add("Analyze history", "Анализ истории");
        add("Filter: table, column or DAG", "Фильтр: таблица, колонка или DAG");
        add("Open report", "Открыть отчёт");
        add("Date", "Дата");
        add("Commit", "Коммит");
        add("Author", "Автор");
        add("Subject", "Описание");
        add("Marts to recalc.", "Пересчёт витрин");
        add("Every commit of the branch is compared with the one before it: when each contract changed, who changed it, and what had to be recalculated.", "Каждый коммит ветки сравнивается с предыдущим: когда менялся каждый контракт, кто его менял и что пришлось пересчитать.");
        add("The history needs a git repository: choose \"Git repository\" in step 1.", "Для истории нужен git-репозиторий: выберите «Git-репозиторий» в шаге 1.");
        add("Columns whose values will change: formulas, filters and parameters that changed, and everything computed from them downstream.", "Колонки, значения которых изменятся: изменённые формулы, фильтры и параметры и всё, что из них считается ниже по графу.");
        add("No column is computed differently: data in the tables stays as it is.", "Ни одна колонка не считается по-другому: данные в таблицах останутся прежними.");
        add("Values of these columns will differ from what the tables hold now.", "Значения этих колонок будут отличаться от того, что сейчас лежит в таблицах.");
        add("Final marts that need a backfill of the history: %1.", "Витрины, которым нужен пересчёт истории (backfill): %1.");
        add("final", "витрина");
        add("all rows", "все строки");
        add("Reading the history of %1...", "Читаю историю %1...");
        add("History of %1...", "История %1...");
        add("History: %1 commits in %2 s", "История: %1 коммитов за %2 с");
        add("%1 commits, %2 with changes in contracts or data, %3 breaking.", "Коммитов: %1, с изменениями контрактов или данных: %2, ломающих: %3.");
        add("Only commits that change \"%1\".", "Только коммиты, которые меняют «%1».");
        add("Broken link", "Битая связь");
        add("Recalculated:", "Пересчитается:");
        add("History written to %1", "История записана в %1");
        return m;
    }();
    return t;
}

}  // namespace

void setLanguage(Lang lang) { gLang = lang; }
Lang language() { return gLang; }

Lang systemLanguage() {
    switch (QLocale::system().language()) {
        case QLocale::Russian:
        case QLocale::Belarusian:
        case QLocale::Ukrainian:
        case QLocale::Kazakh:
        case QLocale::Uzbek:
            return Lang::Ru;
        default:
            return Lang::En;
    }
}

QString L(const char* en) {
    QString key = QString::fromUtf8(en);
    if (gLang == Lang::Ru) {
        auto it = russian().constFind(key);
        if (it != russian().constEnd()) return it.value();
    }
    return key;
}

}  // namespace gui
