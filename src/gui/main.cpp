// SPDX-License-Identifier: MIT
// dag2impact desktop application (Qt Widgets).
#include <QApplication>
#include <QDir>
#include <QIcon>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <cstdio>

#include "i18n.hpp"
#include "mainwindow.hpp"
#include "snapshot.hpp"
#include "theme.hpp"

namespace {

// Removes "--name value" from args and returns the value ("" if absent).
QString takeOption(QStringList& args, const QString& name) {
    int pos = args.indexOf(name);
    if (pos < 0 || pos + 1 >= args.size()) return QString();
    QString value = args.at(pos + 1);
    args.removeAt(pos + 1);
    args.removeAt(pos);
    return value;
}

}  // namespace

int main(int argc, char** argv) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    QApplication app(argc, argv);
    QApplication::setOrganizationName("dag2impact");
    QApplication::setApplicationName("dag2impact");
    QApplication::setApplicationVersion(QString::fromUtf8(imp::kVersion));
    QApplication::setWindowIcon(QIcon(":/dag2impact/app.png"));

    QStringList args = QApplication::arguments();
    args.removeFirst();
    // Options that may stand anywhere.
    QString langArg = takeOption(args, "--lang");
    QString themeArg = takeOption(args, "--theme");
    QString base = takeOption(args, "--base");
    QString head = takeOption(args, "--head");
    QString repo = takeOption(args, "--repo");
    const bool selfTest = !args.isEmpty() && args.first() == "--self-test";
    if (selfTest) {
        // Start from the default settings, not from the ones the user saved.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::temp().filePath("dag2impact-self-test"));
        QSettings().clear();
    }

    QSettings settings;
    gui::applyTheme(static_cast<gui::ThemeMode>(qBound(0, settings.value("theme", 0).toInt(), 2)));
    QString lang = settings.value("language").toString();
    if (lang == "ru") gui::setLanguage(gui::Lang::Ru);
    else if (lang == "en") gui::setLanguage(gui::Lang::En);
    else gui::setLanguage(gui::systemLanguage());
    if (themeArg == "dark") gui::applyTheme(gui::ThemeMode::Dark);
    else if (themeArg == "light") gui::applyTheme(gui::ThemeMode::Light);
    if (!langArg.isEmpty()) gui::setLanguage(langArg == "ru" ? gui::Lang::Ru : gui::Lang::En);

    if (!args.isEmpty() && (args.first() == "--version" || args.first() == "-v")) {
        std::printf("dag2impact %s\n", imp::kVersion);
        return 0;
    }
    // dag2impact-gui --self-test <output> (--base DIR --head DIR | --repo DIR --base REV [--head REV])
    //                [--screenshot PNG]
    if (selfTest) {
        args.removeFirst();
        QString shot = takeOption(args, "--screenshot");
        if (args.size() != 1 || base.isEmpty() || (repo.isEmpty() && head.isEmpty())) {
            std::fprintf(stderr,
                         "usage: dag2impact-gui --self-test <output> --base DIR --head DIR [--screenshot PNG]\n"
                         "       dag2impact-gui --self-test <output> --repo DIR --base REV [--head REV]\n");
            return 2;
        }
        gui::MainWindow w;
        if (repo.isEmpty()) w.setFolders(base, head);
        else w.setRepository(repo, base, head.isEmpty() ? QString("HEAD") : head);
        int rc = w.selfTest(args.first());
        if (rc == 0 && !shot.isEmpty()) rc = w.screenshot(shot);
        return rc;
    }

    gui::MainWindow w;
    w.show();
    // States from the command line, or a folder (for example from the Explorer context menu).
    if (!repo.isEmpty()) {
        w.setRepository(repo, base, head);
    } else if (!base.isEmpty() && !head.isEmpty()) {
        w.setFolders(base, head);
    } else if (args.size() == 2 && !args[0].startsWith("--") && !args[1].startsWith("--")) {
        w.setFolders(args[0], args[1]);
    } else if (args.size() == 1 && imp::isGitRepo(args[0].toUtf8().toStdString())) {
        w.setRepository(args[0], QString(), QString());
    } else {
        return QApplication::exec();
    }
    QTimer::singleShot(200, &w, [&w]() { w.startRun(); });
    return QApplication::exec();
}
