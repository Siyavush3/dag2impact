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
