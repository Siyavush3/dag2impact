// SPDX-License-Identifier: MIT
// Main window of the dag2impact desktop app.
#pragma once

#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <memory>
#include <string>
#include <vector>

#include "path.hpp"
#include "runner.hpp"

class QAction;
class QCheckBox;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QSplitter;
class QStackedWidget;
class QTabWidget;
class QTextBrowser;
class QThread;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace gui {

class DiagramView;
class PathView;

// Result of one run, made in a worker thread.
struct RunOutput {
    bool ok = false;
    std::string error;
    imp::RunOptions options;
    imp::RunResult result;
    std::vector<std::string> log;
    std::string folder;  // where the files were written ("" if not written)
    double seconds = 0;
};

// Reads both states, analyzes and (when `folder` is not empty) writes the reports. Safe in any thread.
std::shared_ptr<RunOutput> runImpact(const imp::RunOptions& opt, const std::string& folder);

// The history of a branch, made in a worker thread.
struct HistoryOutput {
    bool ok = false;
    std::string error;
    imp::RunOptions options;
    std::string range;
    imp::HistoryResult history;
    std::vector<std::string> log;
    double seconds = 0;
};
std::shared_ptr<HistoryOutput> runHistoryAnalysis(const imp::RunOptions& opt, const std::string& range, int maxCommits);

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    // Two folders: base and head. A git repository instead when `repo` is not empty.
    void setFolders(const QString& base, const QString& head);
    void setRepository(const QString& repo, const QString& baseRev, const QString& headRev);
    void startRun();

    // Runs synchronously, fills the window and writes to `output`. Used by the automatic GUI test.
    // Returns 0 on success.
    int selfTest(const QString& output);

    // Saves pictures of the window after selfTest: PNG with the Changes tab, "-radius" and "-report"
    // variants for the other tabs. Returns 0 on success.
    int screenshot(const QString& png);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void buildUi();
    void buildMenus();
    void retranslate();
    void loadSettings();
    void saveSettings();
    void setLanguage(int lang);
    void setTheme(int mode);

    bool collectOptions(imp::RunOptions& opt, QString& error);
    void updateSourceUi();
    void refreshRefs();
    void suggestOutput();
    void pickDir(QLineEdit* edit, const char* title);
    void pickOwners();
    void pickOutput();
    void openOutputFolder();
    void openDrawio();
    void copyMarkdown();
    void showAbout();

    void onFinished(std::shared_ptr<RunOutput> out);
    void fillStats();
    void fillChanges();
    void fillRadius();
    void fillPath();
    void showPathNode(int index);
    void openPath(const std::string& id);
    void renderReport();
    void showChange(QTreeWidgetItem* item);
    void showEntity(const QString& id);
    void fillRecalc();
    void startHistory();
    void onHistory(std::shared_ptr<HistoryOutput> out);
    void fillHistory();
    void showHistoryStep(QTreeWidgetItem* item);
    void openHistoryReport();
    void log(const QString& line);
    void setBusy(bool busy);
    QString levelLabel(imp::Level l) const;

    // 1. What to compare
    QGroupBox* srcBox_ = nullptr;
    QComboBox* srcKind_ = nullptr;
    QStackedWidget* srcStack_ = nullptr;
    QLabel* baseDirLabel_ = nullptr;
    QLineEdit* baseDir_ = nullptr;
    QToolButton* baseDirBtn_ = nullptr;
    QLabel* headDirLabel_ = nullptr;
    QLineEdit* headDir_ = nullptr;
    QToolButton* headDirBtn_ = nullptr;
    QLabel* foldersHint_ = nullptr;
    QLabel* repoLabel_ = nullptr;
    QLineEdit* repo_ = nullptr;
    QToolButton* repoBtn_ = nullptr;
    QLabel* baseRevLabel_ = nullptr;
    QComboBox* baseRev_ = nullptr;
    QLabel* headRevLabel_ = nullptr;
    QComboBox* headRev_ = nullptr;
    QToolButton* refreshBtn_ = nullptr;
    QLabel* repoHint_ = nullptr;
    // 2. Analysis
    QGroupBox* optBox_ = nullptr;
    QLabel* ownersLabel_ = nullptr;
    QLineEdit* owners_ = nullptr;
    QToolButton* ownersBtn_ = nullptr;
    QLabel* modeLabel_ = nullptr;
    QComboBox* mode_ = nullptr;
    QLabel* dialectLabel_ = nullptr;
    QComboBox* dialect_ = nullptr;
    QLabel* depthLabel_ = nullptr;
    QSpinBox* depth_ = nullptr;
    QLabel* excludeLabel_ = nullptr;
    QLineEdit* exclude_ = nullptr;
    // 3. Output
    QGroupBox* outBox_ = nullptr;
    QCheckBox* fmtMd_ = nullptr;
    QCheckBox* fmtJson_ = nullptr;
    QCheckBox* fmtHtml_ = nullptr;
    QCheckBox* fmtDrawio_ = nullptr;
    QCheckBox* impactOnly_ = nullptr;
    QLabel* mdLangLabel_ = nullptr;
    QComboBox* mdLang_ = nullptr;
    QLabel* outputLabel_ = nullptr;
    QLineEdit* output_ = nullptr;
    QToolButton* outputBtn_ = nullptr;
    QPushButton* runBtn_ = nullptr;
    // Right side
    QScrollArea* leftScroll_ = nullptr;
    QLabel* verdict_ = nullptr;
    QLabel* summary_ = nullptr;
    static const int kStats = 7;
    QFrame* statFrame_[kStats] = {};
    QLabel* statNum_[kStats] = {};
    QLabel* statLbl_[kStats] = {};
    QPushButton* copyMdBtn_ = nullptr;
    QPushButton* drawioBtn_ = nullptr;
    QPushButton* folderBtn_ = nullptr;
    QTabWidget* tabs_ = nullptr;
    // Error path
    PathView* path_ = nullptr;
    QTextBrowser* pathDetails_ = nullptr;
    QCheckBox* pathProblems_ = nullptr;
    QLineEdit* pathSearch_ = nullptr;
    QLabel* pathLegend_ = nullptr;
    QToolButton* pathAll_ = nullptr;
    QToolButton* pathZoomIn_ = nullptr;
    QToolButton* pathZoomOut_ = nullptr;
    QToolButton* pathFit_ = nullptr;
    QComboBox* levelFilter_ = nullptr;
    QLabel* filterLabel_ = nullptr;
    QTreeWidget* changes_ = nullptr;
    QTextBrowser* changeDetails_ = nullptr;
    QTreeWidget* radius_ = nullptr;
    QComboBox* radiusView_ = nullptr;
    DiagramView* diagram_ = nullptr;
    QToolButton* zoomInBtn_ = nullptr;
    QToolButton* zoomOutBtn_ = nullptr;
    QToolButton* zoomFitBtn_ = nullptr;
    QLabel* legend_ = nullptr;
    QTextBrowser* entityDetails_ = nullptr;
    QTextBrowser* report_ = nullptr;
    // Recalculation
    QLabel* recalcHint_ = nullptr;
    QTreeWidget* recalc_ = nullptr;
    // History
    QLabel* histRangeLabel_ = nullptr;
    QComboBox* histRange_ = nullptr;
    QLabel* histMaxLabel_ = nullptr;
    QSpinBox* histMax_ = nullptr;
    QPushButton* histBtn_ = nullptr;
    QLineEdit* histFilter_ = nullptr;
    QPushButton* histReportBtn_ = nullptr;
    QLabel* histHint_ = nullptr;
    QTreeWidget* history_ = nullptr;
    QTextBrowser* histDetails_ = nullptr;
    QThread* histWorker_ = nullptr;
    std::shared_ptr<HistoryOutput> lastHistory_;
    QPlainTextEdit* log_ = nullptr;
    QLabel* status_ = nullptr;
    QSplitter* mainSplit_ = nullptr;
    // Menus
    QMenu* fileMenu_ = nullptr;
    QMenu* langMenu_ = nullptr;
    QMenu* themeMenu_ = nullptr;
    QMenu* helpMenu_ = nullptr;
    QAction* actRun_ = nullptr;
    QAction* actCopyMd_ = nullptr;
    QAction* actDrawio_ = nullptr;
    QAction* actOpenFolder_ = nullptr;
    QAction* actQuit_ = nullptr;
    QAction* actEn_ = nullptr;
    QAction* actRu_ = nullptr;
    QAction* actThemeSystem_ = nullptr;
    QAction* actThemeLight_ = nullptr;
    QAction* actThemeDark_ = nullptr;
    QAction* actDocs_ = nullptr;
    QAction* actIssue_ = nullptr;
    QAction* actAbout_ = nullptr;

    QThread* worker_ = nullptr;
    std::shared_ptr<RunOutput> last_;
    QString lastFolder_;
    QString lastDir_;
    bool outputAuto_ = true;
    int theme_ = 0;
};

}  // namespace gui
