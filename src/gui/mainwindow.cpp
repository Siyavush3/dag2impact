// SPDX-License-Identifier: MIT
#include "mainwindow.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QTabWidget>
#include <QTextBrowser>
#include <QThread>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <set>

#include "diagramview.hpp"
#include "pathview.hpp"
#include "drawio.hpp"
#include "i18n.hpp"
#include "theme.hpp"
#include "util.hpp"

namespace gui {

namespace {

const char* const kRepoUrl = "https://github.com/Siyavush3/dag2impact";
const char* const kWorktree = "WORKTREE";

QString qs(const std::string& s) { return QString::fromUtf8(s.c_str(), static_cast<int>(s.size())); }
std::string us(const QString& s) { return s.toUtf8().toStdString(); }

// `code` in the core texts -> <code>code</code>, the rest escaped.
QString codeHtml(const std::string& text) {
    QStringList parts = qs(text).split('`');
    QString out;
    for (int i = 0; i < parts.size(); ++i) {
        QString p = parts[i].toHtmlEscaped();
        out += (i % 2 == 1 && i + 1 < parts.size()) ? "<code>" + p + "</code>" : p;
    }
    return out;
}

QString plain(const std::string& text) { return qs(text).remove('`'); }

QColor levelColor(imp::Level l) {
    const bool dark = themeIsDark();
    switch (l) {
        case imp::Level::Breaking: return dark ? QColor("#ff7b72") : QColor("#cf222e");
        case imp::Level::Warning: return dark ? QColor("#e3b341") : QColor("#9a6700");
        default: return dark ? QColor("#56d364") : QColor("#1a7f37");
    }
}

QColor levelBackground(imp::Level l) {
    const bool dark = themeIsDark();
    switch (l) {
        case imp::Level::Breaking: return dark ? QColor("#3c1618") : QColor("#ffebe9");
        case imp::Level::Warning: return dark ? QColor("#3b2a00") : QColor("#fff8c5");
        default: return dark ? QColor("#0f3d1e") : QColor("#dafbe1");
    }
}

QColor hopColor(const imp::Analysis& a, const imp::Impacted& im) {
    if (im.hop == 0) return levelColor(imp::ownLevel(a, im));
    if (im.hop == 1) return themeIsDark() ? QColor("#ffa657") : QColor("#bc4c00");
    return themeIsDark() ? QColor("#e3b341") : QColor("#9a6700");
}

// "1 hop", "3 hops"; "1 шаг", "3 шага", "5 шагов".
QString hopsText(int n) {
    if (language() != Lang::Ru) return n == 1 ? QString("1 hop") : QString("%1 hops").arg(n);
    int m10 = n % 10, m100 = n % 100;
    const char* w = (m10 == 1 && m100 != 11)                           ? "шаг"
                    : (m10 >= 2 && m10 <= 4 && (m100 < 12 || m100 > 14)) ? "шага"
                                                                         : "шагов";
    return QString::number(n) + " " + QString::fromUtf8(w);
}

// Value of a revision combo box: the data of the chosen item, or the typed text.
QString revOf(const QComboBox* c) {
    QString text = c->currentText().trimmed();
    int i = c->findText(text);
    if (i >= 0 && c->itemData(i).isValid()) return c->itemData(i).toString();
    return text;
}

void setRev(QComboBox* c, const QString& rev) {
    for (int i = 0; i < c->count(); ++i) {
        if (c->itemData(i).toString() == rev || c->itemText(i) == rev) {
            c->setCurrentIndex(i);
            return;
        }
    }
    c->setEditText(rev);
}

}  // namespace

// ---------------------------------------------------------------------------
// Worker
// ---------------------------------------------------------------------------
std::shared_ptr<RunOutput> runImpact(const imp::RunOptions& opt, const std::string& folder) {
    auto out = std::make_shared<RunOutput>();
    out->options = opt;
    QElapsedTimer timer;
    timer.start();
    auto logFn = [&out](const std::string& line) { out->log.push_back(line); };
    try {
        if (!imp::analyzeRun(opt, out->result, out->error, logFn)) return out;
        imp::renderReports(opt, out->result);
        if (!folder.empty()) {
            if (!imp::writeReports(out->result, folder, out->result.written, out->error)) return out;
            out->folder = folder;
        }
        out->ok = true;
    } catch (const std::exception& e) {
        out->error = std::string("internal error: ") + e.what();
    }
    out->seconds = static_cast<double>(timer.elapsed()) / 1000.0;
    return out;
}

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------
MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setAcceptDrops(true);
    buildUi();
    buildMenus();
    loadSettings();
    retranslate();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
        if (theme_ == 0) setTheme(0);
    });
#endif
    updateSourceUi();
}

MainWindow::~MainWindow() {
    if (worker_) worker_->wait();
    if (histWorker_) histWorker_->wait();
}

void MainWindow::buildUi() {
    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(6, 6, 6, 6);
    mainSplit_ = new QSplitter(Qt::Horizontal, central);
    root->addWidget(mainSplit_);
    setCentralWidget(central);

    // ---- Left: inputs and options
    auto* left = new QWidget;
    left->setObjectName("leftPane");
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 4, 0);

    srcBox_ = new QGroupBox;
    auto* sv = new QVBoxLayout(srcBox_);
    srcKind_ = new QComboBox;
    srcKind_->addItems({"", ""});
    sv->addWidget(srcKind_);
    srcStack_ = new QStackedWidget;
    // Two folders
    auto* fw = new QWidget;
    auto* fg = new QGridLayout(fw);
    fg->setContentsMargins(0, 0, 0, 0);
    baseDirLabel_ = new QLabel;
    baseDir_ = new QLineEdit;
    baseDirBtn_ = new QToolButton;
    baseDirBtn_->setText("...");
    headDirLabel_ = new QLabel;
    headDir_ = new QLineEdit;
    headDirBtn_ = new QToolButton;
    headDirBtn_->setText("...");
    foldersHint_ = new QLabel;
    foldersHint_->setObjectName("hint");
    foldersHint_->setWordWrap(true);
    fg->addWidget(baseDirLabel_, 0, 0);
    fg->addWidget(baseDir_, 0, 1);
    fg->addWidget(baseDirBtn_, 0, 2);
    fg->addWidget(headDirLabel_, 1, 0);
    fg->addWidget(headDir_, 1, 1);
    fg->addWidget(headDirBtn_, 1, 2);
    fg->addWidget(foldersHint_, 2, 0, 1, 3);
    fg->setColumnStretch(1, 1);
    srcStack_->addWidget(fw);
    // Git repository
    auto* gw = new QWidget;
    auto* gg = new QGridLayout(gw);
    gg->setContentsMargins(0, 0, 0, 0);
    repoLabel_ = new QLabel;
    repo_ = new QLineEdit;
    repoBtn_ = new QToolButton;
    repoBtn_->setText("...");
    baseRevLabel_ = new QLabel;
    baseRev_ = new QComboBox;
    baseRev_->setEditable(true);
    baseRev_->setInsertPolicy(QComboBox::NoInsert);
    headRevLabel_ = new QLabel;
    headRev_ = new QComboBox;
    headRev_->setEditable(true);
    headRev_->setInsertPolicy(QComboBox::NoInsert);
    refreshBtn_ = new QToolButton;
    refreshBtn_->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    repoHint_ = new QLabel;
    repoHint_->setObjectName("hint");
    repoHint_->setWordWrap(true);
    gg->addWidget(repoLabel_, 0, 0);
    gg->addWidget(repo_, 0, 1);
    gg->addWidget(repoBtn_, 0, 2);
    gg->addWidget(baseRevLabel_, 1, 0);
    gg->addWidget(baseRev_, 1, 1);
    gg->addWidget(refreshBtn_, 1, 2);
    gg->addWidget(headRevLabel_, 2, 0);
    gg->addWidget(headRev_, 2, 1);
    gg->addWidget(repoHint_, 3, 0, 1, 3);
    gg->setColumnStretch(1, 1);
    srcStack_->addWidget(gw);
    sv->addWidget(srcStack_);
    lv->addWidget(srcBox_);

    optBox_ = new QGroupBox;
    auto* og = new QGridLayout(optBox_);
    ownersLabel_ = new QLabel;
    owners_ = new QLineEdit;
    owners_->setPlaceholderText("owners.yml / CODEOWNERS");
    ownersBtn_ = new QToolButton;
    ownersBtn_->setText("...");
    modeLabel_ = new QLabel;
    mode_ = new QComboBox;
    mode_->addItems({"", "", ""});
    dialectLabel_ = new QLabel;
    dialect_ = new QComboBox;
    dialect_->addItems({"", "ClickHouse", "PostgreSQL", "Greenplum"});
    depthLabel_ = new QLabel;
    depth_ = new QSpinBox;
    depth_->setRange(0, 50);
    excludeLabel_ = new QLabel;
    exclude_ = new QLineEdit;
    exclude_->setPlaceholderText("tests/*, *_backup.sql");
    og->addWidget(ownersLabel_, 0, 0);
    og->addWidget(owners_, 0, 1);
    og->addWidget(ownersBtn_, 0, 2);
    og->addWidget(modeLabel_, 1, 0);
    og->addWidget(mode_, 1, 1, 1, 2);
    og->addWidget(dialectLabel_, 2, 0);
    og->addWidget(dialect_, 2, 1, 1, 2);
    og->addWidget(depthLabel_, 3, 0);
    og->addWidget(depth_, 3, 1, 1, 2);
    og->addWidget(excludeLabel_, 4, 0);
    og->addWidget(exclude_, 4, 1, 1, 2);
    og->setColumnStretch(1, 1);
    lv->addWidget(optBox_);

    outBox_ = new QGroupBox;
    auto* ov = new QGridLayout(outBox_);
    fmtMd_ = new QCheckBox("Markdown");
    fmtJson_ = new QCheckBox("JSON");
    fmtHtml_ = new QCheckBox("HTML");
    fmtDrawio_ = new QCheckBox("draw.io");
    auto* fr = new QHBoxLayout;
    for (auto* c : {fmtMd_, fmtJson_, fmtHtml_, fmtDrawio_}) {
        c->setChecked(true);
        fr->addWidget(c);
    }
    fr->addStretch();
    ov->addLayout(fr, 0, 0, 1, 3);
    impactOnly_ = new QCheckBox;
    ov->addWidget(impactOnly_, 1, 0, 1, 3);
    mdLangLabel_ = new QLabel;
    mdLang_ = new QComboBox;
    mdLang_->addItems({"English", QString::fromUtf8("Русский")});
    ov->addWidget(mdLangLabel_, 2, 0);
    ov->addWidget(mdLang_, 2, 1, 1, 2);
    outputLabel_ = new QLabel;
    output_ = new QLineEdit;
    outputBtn_ = new QToolButton;
    outputBtn_->setText("...");
    ov->addWidget(outputLabel_, 3, 0);
    ov->addWidget(output_, 3, 1);
    ov->addWidget(outputBtn_, 3, 2);
    ov->setColumnStretch(1, 1);
    lv->addWidget(outBox_);

    runBtn_ = new QPushButton;
    runBtn_->setObjectName("primary");
    runBtn_->setCursor(Qt::PointingHandCursor);
    runBtn_->setDefault(true);
    lv->addWidget(runBtn_);
    lv->addStretch();

    leftScroll_ = new QScrollArea;
    leftScroll_->setWidget(left);
    leftScroll_->setWidgetResizable(true);
    leftScroll_->setFrameShape(QFrame::NoFrame);
    leftScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftScroll_->setMinimumWidth(360);
    mainSplit_->addWidget(leftScroll_);

    // ---- Right: results
    auto* right = new QWidget;
    auto* rvb = new QVBoxLayout(right);
    rvb->setContentsMargins(4, 0, 0, 0);
    verdict_ = new QLabel;
    verdict_->setObjectName("verdict");
    verdict_->setWordWrap(true);
    rvb->addWidget(verdict_);
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    for (int i = 0; i < kStats; ++i) {
        statFrame_[i] = new QFrame;
        statFrame_[i]->setObjectName("stat");
        auto* fv = new QVBoxLayout(statFrame_[i]);
        fv->setContentsMargins(14, 8, 14, 8);
        fv->setSpacing(0);
        statNum_[i] = new QLabel(QString::fromUtf8("—"));
        statNum_[i]->setObjectName("statNum");
        statLbl_[i] = new QLabel;
        statLbl_[i]->setObjectName("statLbl");
        fv->addWidget(statNum_[i]);
        fv->addWidget(statLbl_[i]);
        top->addWidget(statFrame_[i]);
    }
    top->addStretch(1);
    auto* topButtons = new QVBoxLayout;
    copyMdBtn_ = new QPushButton;
    copyMdBtn_->setObjectName("primary");
    copyMdBtn_->setEnabled(false);
    drawioBtn_ = new QPushButton;
    drawioBtn_->setEnabled(false);
    folderBtn_ = new QPushButton;
    folderBtn_->setEnabled(false);
    topButtons->addWidget(copyMdBtn_);
    topButtons->addWidget(drawioBtn_);
    topButtons->addWidget(folderBtn_);
    top->addLayout(topButtons);
    rvb->addLayout(top);
    summary_ = new QLabel;
    summary_->setObjectName("summaryNote");
    summary_->setWordWrap(true);
    rvb->addWidget(summary_);

    tabs_ = new QTabWidget;
    tabs_->setDocumentMode(true);

    // Error path: the MR, the changed files, the tables and DAGs below them, the final marts.
    auto* pathSplit = new QSplitter(Qt::Horizontal);
    auto* pathPage = new QWidget;
    auto* pv = new QVBoxLayout(pathPage);
    pv->setContentsMargins(0, 6, 0, 0);
    auto* pbar = new QHBoxLayout;
    pathProblems_ = new QCheckBox;
    pathSearch_ = new QLineEdit;
    pathSearch_->setClearButtonEnabled(true);
    pathSearch_->setMinimumWidth(170);
    pathSearch_->setMaximumWidth(240);
    pathLegend_ = new QLabel;
    pathLegend_->setTextFormat(Qt::RichText);
    pathAll_ = new QToolButton;
    pathZoomOut_ = new QToolButton;
    pathZoomOut_->setText(QString::fromUtf8("−"));
    pathZoomIn_ = new QToolButton;
    pathZoomIn_->setText("+");
    pathFit_ = new QToolButton;
    pbar->addWidget(pathProblems_);
    pbar->addWidget(pathSearch_);
    pbar->addStretch(1);
    for (auto* b : {pathAll_, pathZoomOut_, pathZoomIn_, pathFit_}) pbar->addWidget(b);
    pv->addLayout(pbar);
    pv->addWidget(pathLegend_);
    path_ = new PathView;
    pv->addWidget(path_, 1);
    pathDetails_ = new QTextBrowser;
    pathDetails_->setOpenLinks(false);
    pathDetails_->setMinimumWidth(250);
    pathSplit->addWidget(pathPage);
    pathSplit->addWidget(pathDetails_);
    pathSplit->setStretchFactor(0, 4);
    pathSplit->setStretchFactor(1, 1);
    pathSplit->setSizes({700, 290});
    tabs_->addTab(pathSplit, "");

    // Changes
    auto* changesPage = new QWidget;
    auto* cv = new QVBoxLayout(changesPage);
    cv->setContentsMargins(0, 6, 0, 0);
    auto* fl = new QHBoxLayout;
    filterLabel_ = new QLabel;
    levelFilter_ = new QComboBox;
    levelFilter_->addItems({"", "", "", "", ""});
    fl->addWidget(filterLabel_);
    fl->addWidget(levelFilter_);
    fl->addStretch(1);
    cv->addLayout(fl);
    auto* changesSplit = new QSplitter(Qt::Vertical);
    changes_ = new QTreeWidget;
    changes_->setRootIsDecorated(false);
    changes_->setAlternatingRowColors(true);
    changes_->setUniformRowHeights(true);
    changes_->setColumnCount(4);
    changes_->header()->setStretchLastSection(false);
    changes_->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    changeDetails_ = new QTextBrowser;
    changeDetails_->setOpenLinks(false);
    changesSplit->addWidget(changes_);
    changesSplit->addWidget(changeDetails_);
    changesSplit->setStretchFactor(0, 3);
    changesSplit->setStretchFactor(1, 2);
    cv->addWidget(changesSplit, 1);
    tabs_->addTab(changesPage, "");

    // Blast radius
    auto* radiusSplit = new QSplitter(Qt::Horizontal);
    auto* rl = new QWidget;
    auto* rlv = new QVBoxLayout(rl);
    rlv->setContentsMargins(0, 6, 0, 0);
    radiusView_ = new QComboBox;
    radiusView_->addItems({"", ""});
    rlv->addWidget(radiusView_);
    auto* radiusInner = new QSplitter(Qt::Vertical);
    radius_ = new QTreeWidget;
    radius_->setColumnCount(3);
    radius_->setUniformRowHeights(true);
    radius_->header()->setStretchLastSection(true);
    entityDetails_ = new QTextBrowser;
    entityDetails_->setOpenLinks(false);
    radiusInner->addWidget(radius_);
    radiusInner->addWidget(entityDetails_);
    radiusInner->setStretchFactor(0, 3);
    radiusInner->setStretchFactor(1, 2);
    rlv->addWidget(radiusInner, 1);
    radiusSplit->addWidget(rl);
    auto* rr = new QWidget;
    auto* rrv = new QVBoxLayout(rr);
    rrv->setContentsMargins(0, 6, 0, 0);
    auto* zb = new QHBoxLayout;
    legend_ = new QLabel;
    legend_->setTextFormat(Qt::RichText);
    zb->addWidget(legend_, 1);
    zoomOutBtn_ = new QToolButton;
    zoomOutBtn_->setText(QString::fromUtf8("−"));
    zoomInBtn_ = new QToolButton;
    zoomInBtn_->setText("+");
    zoomFitBtn_ = new QToolButton;
    for (auto* b : {zoomOutBtn_, zoomInBtn_, zoomFitBtn_}) zb->addWidget(b);
    rrv->addLayout(zb);
    diagram_ = new DiagramView;
    rrv->addWidget(diagram_, 1);
    radiusSplit->addWidget(rr);
    radiusSplit->setStretchFactor(0, 2);
    radiusSplit->setStretchFactor(1, 3);
    radiusSplit->setSizes({380, 560});
    tabs_->addTab(radiusSplit, "");

    // Recalculation
    auto* recalcPage = new QWidget;
    auto* rcv = new QVBoxLayout(recalcPage);
    rcv->setContentsMargins(0, 6, 0, 0);
    recalcHint_ = new QLabel;
    recalcHint_->setWordWrap(true);
    recalcHint_->setObjectName("summaryNote");
    rcv->addWidget(recalcHint_);
    recalc_ = new QTreeWidget;
    recalc_->setColumnCount(4);
    recalc_->setUniformRowHeights(true);
    recalc_->setAlternatingRowColors(true);
    recalc_->header()->setStretchLastSection(true);
    rcv->addWidget(recalc_, 1);
    tabs_->addTab(recalcPage, "");

    // Report
    report_ = new QTextBrowser;
    report_->setOpenLinks(false);
    tabs_->addTab(report_, "");

    // History
    auto* histPage = new QWidget;
    auto* hv = new QVBoxLayout(histPage);
    hv->setContentsMargins(0, 6, 0, 0);
    auto* hb = new QHBoxLayout;
    histRangeLabel_ = new QLabel;
    histRange_ = new QComboBox;
    histRange_->setEditable(true);
    histRange_->setMinimumWidth(160);
    histMaxLabel_ = new QLabel;
    histMax_ = new QSpinBox;
    histMax_->setRange(0, 100000);
    histMax_->setValue(50);
    histBtn_ = new QPushButton;
    histBtn_->setObjectName("primary");
    histFilter_ = new QLineEdit;
    histFilter_->setClearButtonEnabled(true);
    histReportBtn_ = new QPushButton;
    histReportBtn_->setEnabled(false);
    hb->addWidget(histRangeLabel_);
    hb->addWidget(histRange_);
    hb->addWidget(histMaxLabel_);
    hb->addWidget(histMax_);
    hb->addWidget(histBtn_);
    hb->addWidget(histFilter_, 1);
    hb->addWidget(histReportBtn_);
    hv->addLayout(hb);
    histHint_ = new QLabel;
    histHint_->setWordWrap(true);
    histHint_->setObjectName("summaryNote");
    hv->addWidget(histHint_);
    auto* histSplit = new QSplitter(Qt::Vertical);
    history_ = new QTreeWidget;
    history_->setRootIsDecorated(false);
    history_->setAlternatingRowColors(true);
    history_->setUniformRowHeights(true);
    history_->setColumnCount(7);
    history_->header()->setStretchLastSection(false);
    history_->header()->setSectionResizeMode(4, QHeaderView::Stretch);
    histDetails_ = new QTextBrowser;
    histDetails_->setOpenLinks(false);
    histSplit->addWidget(history_);
    histSplit->addWidget(histDetails_);
    histSplit->setStretchFactor(0, 3);
    histSplit->setStretchFactor(1, 2);
    hv->addWidget(histSplit, 1);
    tabs_->addTab(histPage, "");

    // Log
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    log_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    tabs_->addTab(log_, "");

    rvb->addWidget(tabs_, 1);
    mainSplit_->addWidget(right);
    mainSplit_->setStretchFactor(0, 0);
    mainSplit_->setStretchFactor(1, 1);
    mainSplit_->setSizes({390, 960});

    status_ = new QLabel;
    statusBar()->addWidget(status_, 1);

    // ---- Signals
    connect(srcKind_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        updateSourceUi();
        suggestOutput();
    });
    connect(baseDirBtn_, &QToolButton::clicked, this, [this]() { pickDir(baseDir_, "Base: the state before the change"); });
    connect(headDirBtn_, &QToolButton::clicked, this, [this]() {
        pickDir(headDir_, "Head: the state after the change");
        suggestOutput();
    });
    connect(headDir_, &QLineEdit::editingFinished, this, [this]() { suggestOutput(); });
    connect(repoBtn_, &QToolButton::clicked, this, [this]() {
        pickDir(repo_, "Git repository");
        refreshRefs();
        suggestOutput();
    });
    connect(repo_, &QLineEdit::editingFinished, this, [this]() {
        refreshRefs();
        suggestOutput();
    });
    connect(refreshBtn_, &QToolButton::clicked, this, [this]() { refreshRefs(); });
    connect(ownersBtn_, &QToolButton::clicked, this, [this]() { pickOwners(); });
    connect(outputBtn_, &QToolButton::clicked, this, [this]() { pickOutput(); });
    connect(output_, &QLineEdit::textEdited, this, [this](const QString&) { outputAuto_ = false; });
    connect(runBtn_, &QPushButton::clicked, this, [this]() { startRun(); });
    connect(copyMdBtn_, &QPushButton::clicked, this, [this]() { copyMarkdown(); });
    connect(drawioBtn_, &QPushButton::clicked, this, [this]() { openDrawio(); });
    connect(folderBtn_, &QPushButton::clicked, this, [this]() { openOutputFolder(); });
    connect(levelFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { fillChanges(); });
    connect(histBtn_, &QPushButton::clicked, this, [this]() { startHistory(); });
    connect(histReportBtn_, &QPushButton::clicked, this, [this]() { openHistoryReport(); });
    connect(histFilter_, &QLineEdit::textChanged, this, [this](const QString&) { fillHistory(); });
    connect(history_, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item, QTreeWidgetItem*) { showHistoryStep(item); });
    connect(histDetails_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        QString t = url.toString();
        if (t.startsWith("obj:")) histFilter_->setText(t.mid(4));
    });
    connect(changes_, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* item, QTreeWidgetItem*) { showChange(item); });
    connect(radiusView_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { fillRadius(); });
    connect(radius_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item, QTreeWidgetItem*) {
        if (!item) return;
        QString id = item->data(0, Qt::UserRole).toString();
        if (id.isEmpty()) return;
        showEntity(id);
        diagram_->selectNode(id);
    });
    diagram_->onSelectionChanged = [this](const QString& id) {
        if (id.isEmpty()) return;
        showEntity(id);
    };
    connect(zoomInBtn_, &QToolButton::clicked, this, [this]() { diagram_->zoomIn(); });
    connect(zoomOutBtn_, &QToolButton::clicked, this, [this]() { diagram_->zoomOut(); });
    connect(zoomFitBtn_, &QToolButton::clicked, this, [this]() { diagram_->zoomToFit(); });
    auto openLink = [this](const QUrl& url) {
        if (url.scheme().startsWith("http")) QDesktopServices::openUrl(url);
    };
    connect(report_, &QTextBrowser::anchorClicked, this, openLink);
    connect(changeDetails_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        QString id = url.toString();
        if (id.startsWith("path:")) {
            openPath(us(id.mid(5)));
            return;
        }
        if (!id.startsWith("ent:")) return;
        tabs_->setCurrentIndex(2);
        diagram_->selectNode(id.mid(4));
        showEntity(id.mid(4));
    });
    connect(changes_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item || !last_ || !last_->ok) return;
        const imp::Analysis& a = last_->result.analysis;
        const int data = item->data(0, Qt::UserRole).toInt();
        if (data < 0) openPath(a.broken[static_cast<size_t>(-1 - data)].table);
        else openPath(a.changes[static_cast<size_t>(data)].object);
    });
    path_->onSelectionChanged = [this](int i) { showPathNode(i); };
    connect(pathProblems_, &QCheckBox::toggled, this, [this](bool) { fillPath(); });
    connect(pathSearch_, &QLineEdit::returnPressed, this, [this]() { path_->search(pathSearch_->text()); });
    connect(pathSearch_, &QLineEdit::textEdited, this, [this](const QString& t) {
        if (t.trimmed().size() >= 2) path_->search(t);
    });
    connect(pathAll_, &QToolButton::clicked, this, [this]() {
        path_->selectNode(-1, false);
        path_->zoomToReadable();
    });
    connect(pathZoomIn_, &QToolButton::clicked, this, [this]() { path_->zoomIn(); });
    connect(pathZoomOut_, &QToolButton::clicked, this, [this]() { path_->zoomOut(); });
    connect(pathFit_, &QToolButton::clicked, this, [this]() { path_->zoomToFit(); });
    connect(pathDetails_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        QString t = url.toString();
        if (t.startsWith("pn:")) path_->selectNode(t.mid(3).toInt());
        else if (t == "all") path_->selectNode(-1, false);
    });
}

void MainWindow::buildMenus() {
    fileMenu_ = menuBar()->addMenu("");
    actRun_ = fileMenu_->addAction("", this, [this]() { startRun(); });
    actRun_->setShortcuts({QKeySequence(Qt::Key_F5), QKeySequence(Qt::CTRL | Qt::Key_R)});
    actCopyMd_ = fileMenu_->addAction("", this, [this]() { copyMarkdown(); });
    actCopyMd_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    actCopyMd_->setEnabled(false);
    actDrawio_ = fileMenu_->addAction("", this, [this]() { openDrawio(); });
    actDrawio_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
    actDrawio_->setEnabled(false);
    actOpenFolder_ = fileMenu_->addAction("", this, [this]() { openOutputFolder(); });
    actOpenFolder_->setEnabled(false);
    fileMenu_->addSeparator();
    actQuit_ = fileMenu_->addAction("", this, [this]() { close(); });
    actQuit_->setShortcut(QKeySequence::Quit);

    langMenu_ = menuBar()->addMenu("");
    auto* group = new QActionGroup(this);
    actEn_ = langMenu_->addAction("English");
    actRu_ = langMenu_->addAction(QString::fromUtf8("Русский"));
    for (auto* a : {actEn_, actRu_}) {
        a->setCheckable(true);
        group->addAction(a);
    }
    connect(actEn_, &QAction::triggered, this, [this]() { setLanguage(0); });
    connect(actRu_, &QAction::triggered, this, [this]() { setLanguage(1); });

    themeMenu_ = menuBar()->addMenu("");
    auto* tgroup = new QActionGroup(this);
    actThemeSystem_ = themeMenu_->addAction("");
    actThemeLight_ = themeMenu_->addAction("");
    actThemeDark_ = themeMenu_->addAction("");
    int mode = 0;
    for (auto* a : {actThemeSystem_, actThemeLight_, actThemeDark_}) {
        a->setCheckable(true);
        tgroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, mode]() { setTheme(mode); });
        ++mode;
    }

    helpMenu_ = menuBar()->addMenu("");
    actDocs_ = helpMenu_->addAction("", this, []() {
        QString page = language() == Lang::Ru ? "/blob/main/README.ru.md" : "#readme";
        QDesktopServices::openUrl(QUrl(QString(kRepoUrl) + page));
    });
    actDocs_->setShortcut(QKeySequence::HelpContents);
    actIssue_ = helpMenu_->addAction("", this, []() { QDesktopServices::openUrl(QUrl(QString(kRepoUrl) + "/issues")); });
    helpMenu_->addSeparator();
    actAbout_ = helpMenu_->addAction("", this, [this]() { showAbout(); });
}

void MainWindow::retranslate() {
    setWindowTitle("dag2impact");
    fileMenu_->setTitle(L("&File"));
    langMenu_->setTitle(L("&Language"));
    themeMenu_->setTitle(L("&Theme"));
    helpMenu_->setTitle(L("&Help"));
    actRun_->setText(L("Analyze"));
    actCopyMd_->setText(L("Copy Markdown for the PR"));
    actDrawio_->setText(L("Open the impact in draw.io"));
    actOpenFolder_->setText(L("Open output folder"));
    actQuit_->setText(L("Exit"));
    actThemeSystem_->setText(L("As in the system"));
    actThemeLight_->setText(L("Light"));
    actThemeDark_->setText(L("Dark"));
    actThemeSystem_->setChecked(theme_ == 0);
    actThemeLight_->setChecked(theme_ == 1);
    actThemeDark_->setChecked(theme_ == 2);
    actDocs_->setText(L("Documentation"));
    actIssue_->setText(L("Report a problem"));
    actAbout_->setText(L("About dag2impact"));
    actEn_->setChecked(language() == Lang::En);
    actRu_->setChecked(language() == Lang::Ru);

    srcBox_->setTitle(L("1. What to compare"));
    srcKind_->setItemText(0, L("Two folders"));
    srcKind_->setItemText(1, L("Git repository: two revisions"));
    baseDirLabel_->setText(L("Before"));
    headDirLabel_->setText(L("After"));
    baseDir_->setPlaceholderText(L("base: the project before the change"));
    headDir_->setPlaceholderText(L("head: the project with the change"));
    foldersHint_->setText(L("Two copies of the project with DDL, SQL and DAG code. Drop two folders here."));
    repoLabel_->setText(L("Repository"));
    baseRevLabel_->setText(L("Base"));
    headRevLabel_->setText(L("Head"));
    refreshBtn_->setToolTip(L("Read branches and commits again"));
    repoHint_->setText(L("Files are read with git, without checkout. Head can be the working tree with "
                         "uncommitted changes."));
    int wt = headRev_->findData(kWorktree);
    if (wt >= 0) headRev_->setItemText(wt, L("Working tree (uncommitted)"));

    optBox_->setTitle(L("2. Analysis"));
    ownersLabel_->setText(L("Owners"));
    owners_->setToolTip(L("owners.yml or CODEOWNERS: who to ask for review. By default the files of the head are used."));
    modeLabel_->setText(L("Graph from"));
    mode_->setItemText(0, L("SQL and DAGs"));
    mode_->setItemText(1, L("SQL only"));
    mode_->setItemText(2, L("DAGs only"));
    dialectLabel_->setText(L("Dialect"));
    dialect_->setItemText(0, L("detect automatically"));
    depthLabel_->setText(L("Depth"));
    depth_->setSpecialValueText(L("no limit"));
    depth_->setSuffix(L(" hops"));
    excludeLabel_->setText(L("Skip"));
    exclude_->setToolTip(L("Paths to skip, comma separated, * and ? allowed"));

    outBox_->setTitle(L("3. Output"));
    fmtMd_->setToolTip(L("Comment for the pull request"));
    fmtJson_->setToolTip(L("For CI gates"));
    fmtHtml_->setToolTip(L("Report to read in a browser"));
    fmtDrawio_->setToolTip(L("The blast radius as a diagram"));
    impactOnly_->setText(L("draw.io: only the affected nodes"));
    mdLangLabel_->setText(L("Report language"));
    outputLabel_->setText(L("Folder"));
    runBtn_->setText(L("Analyze"));
    runBtn_->setToolTip("F5");

    copyMdBtn_->setText(L("Copy Markdown for the PR"));
    drawioBtn_->setText(L("Open in draw.io"));
    folderBtn_->setText(L("Open folder"));
    const char* statNames[] = {"breaking", "warnings", "safe", "broken links", "final marts", "DAGs", "marts to recalc."};
    for (int i = 0; i < kStats; ++i) statLbl_[i]->setText(L(statNames[i]));
    tabs_->setTabText(0, L("Error path"));
    tabs_->setTabText(1, L("Changes"));
    tabs_->setTabText(2, L("Blast radius"));
    tabs_->setTabText(3, L("Recalculation"));
    tabs_->setTabText(4, L("Report"));
    tabs_->setTabText(5, L("History"));
    tabs_->setTabText(6, L("Log"));
    pathProblems_->setText(L("Only problems"));
    pathProblems_->setToolTip(L("Hide safe changes and what only they reach"));
    pathSearch_->setPlaceholderText(L("Find a table or DAG"));
    pathAll_->setText(L("Show all"));
    pathFit_->setText(L("Fit"));
    {
        const bool dark = themeIsDark();
        auto chip = [](const QString& bg, const QString& fg, const QString& border, const QString& text) {
            return QString("<span style=\"background:%1; color:%2; border:1px solid %3;\">&nbsp;%4&nbsp;</span>")
                .arg(bg, fg, border, text.toHtmlEscaped());
        };
        const QString fg = dark ? "#e6edf3" : "#1f2328";
        pathLegend_->setText(chip(dark ? "#3c1618" : "#ffebe9", fg, dark ? "#ff7b72" : "#cf222e", L("changed: breaking")) + " " +
                             chip(dark ? "#3b2a00" : "#fff8c5", fg, dark ? "#e3b341" : "#9a6700", L("changed: attention")) + " " +
                             chip(dark ? "#3d1d00" : "#fff1e5", fg, dark ? "#ffa657" : "#bc4c00", L("at risk below")) + " " +
                             "<span style=\"color:" + QString(dark ? "#ff7b72" : "#cf222e") + "; font-weight:600;\">" +
                             QString::fromUtf8("× ") + L("fails").toHtmlEscaped() + "</span>" +
                             "&nbsp;&nbsp;<span style=\"color:" + themeMuted().name() + ";\">" +
                             L("A thick border is a final mart. A click on a card keeps only its path.").toHtmlEscaped() +
                             "</span>");
        pathLegend_->setToolTip(L("A thick border is a final mart. A click on a card keeps only its path."));
    }
    recalc_->setHeaderLabels({L("Table and columns"), L("Hop"), L("From"), L("How it is computed now")});
    histRangeLabel_->setText(L("Branch"));
    histRange_->setToolTip(L("A branch, a tag or a range such as v1.0..main"));
    histMaxLabel_->setText(L("Commits"));
    histMax_->setSpecialValueText(L("all"));
    histMax_->setToolTip(L("The latest N commits of the branch (first parents: merges of pull requests)"));
    histBtn_->setText(L("Analyze history"));
    histFilter_->setPlaceholderText(L("Filter: table, column or DAG"));
    histReportBtn_->setText(L("Open report"));
    history_->setHeaderLabels({L("Level"), L("Date"), L("Commit"), L("Author"), L("Subject"), L("Changes"),
                               L("Marts to recalc.")});
    fillRecalc();
    if (lastHistory_ && lastHistory_->ok) fillHistory();
    else
        histHint_->setText(srcKind_->currentIndex() == 1
                               ? L("Every commit of the branch is compared with the one before it: when each "
                                   "contract changed, who changed it, and what had to be recalculated.")
                               : L("The history needs a git repository: choose \"Git repository\" in step 1."));
    filterLabel_->setText(L("Show"));
    levelFilter_->setItemText(0, L("All changes"));
    levelFilter_->setItemText(1, L("Breaking"));
    levelFilter_->setItemText(2, L("Breaking and warnings"));
    levelFilter_->setItemText(3, L("Warnings"));
    levelFilter_->setItemText(4, L("Safe"));
    changes_->setHeaderLabels({L("Level"), L("Object"), L("Change"), L("Where")});
    radiusView_->setItemText(0, L("Tree: what is reached from what"));
    radiusView_->setItemText(1, L("List by distance"));
    radius_->setHeaderLabels({L("Table or DAG"), L("Distance"), L("Owners")});
    zoomFitBtn_->setText(L("Fit"));
    legend_->setText(QString("<span style=\"background:#F8CECC;color:#000\">&nbsp;%1&nbsp;</span> "
                             "<span style=\"background:#FFE6CC;color:#000\">&nbsp;%2&nbsp;</span> "
                             "<span style=\"background:#FFF2CC;color:#000\">&nbsp;%3&nbsp;</span> "
                             "<span style=\"background:#F5F5F5;color:#777\">&nbsp;%4&nbsp;</span>")
                         .arg(L("changed"), L("1 hop"), L("2+ hops"), L("not affected")));

    if (last_ && last_->ok) {
        onFinished(last_);
    } else {
        verdict_->setVisible(false);
        summary_->setText(L("Choose two states of the project and press \"Analyze\"."));
        fillStats();
        const QString accent = themeAccent().name();
        report_->setHtml("<html><body style=\"margin: 28px 34px;\"><div style=\"font-size: 11pt;\">" +
                         QString(L("<h3>dag2impact</h3>"
                                   "<p>The blast radius of a pull request for data pipelines.</p>"
                                   "<ol><li>Choose the project before and after the change: two folders, or a git "
                                   "repository with two branches or commits.</li>"
                                   "<li>Press <b>Analyze</b>. DDL, SQL and Airflow DAGs are read without running "
                                   "anything.</li>"
                                   "<li>See which changes break contracts, which tables, marts and DAGs are "
                                   "downstream, and who to ask for review.</li></ol>"
                                   "<p>Copy the Markdown into the pull request, or open the impact in draw.io.</p>"))
                             .replace("<h3>", "<h3 style=\"font-size: 18pt; color: " + accent + ";\">") +
                         "</div></body></html>");
        changeDetails_->clear();
        entityDetails_->clear();
        path_->clearGraph();
        pathDetails_->clear();
    }
    if (status_->text().isEmpty() || !last_) status_->setText(L("Ready"));
}

void MainWindow::updateSourceUi() {
    srcStack_->setCurrentIndex(srcKind_->currentIndex());
    const bool git = srcKind_->currentIndex() == 1;
    histBtn_->setEnabled(git && !histWorker_);
    histRange_->setEnabled(git);
    histMax_->setEnabled(git);
    if (!lastHistory_)
        histHint_->setText(git ? L("Every commit of the branch is compared with the one before it: when each contract "
                                   "changed, who changed it, and what had to be recalculated.")
                               : L("The history needs a git repository: choose \"Git repository\" in step 1."));
}

void MainWindow::refreshRefs() {
    QString repo = QDir::fromNativeSeparators(repo_->text().trimmed());
    if (repo.isEmpty() || !imp::isGitRepo(us(repo))) {
        if (!repo.isEmpty()) status_->setText(L("Not a git repository: ") + QDir::toNativeSeparators(repo));
        return;
    }
    QString keepBase = revOf(baseRev_), keepHead = revOf(headRev_);
    imp::GitRefs refs = imp::listGitRefs(us(repo));
    baseRev_->clear();
    headRev_->clear();
    headRev_->addItem("HEAD", "HEAD");
    headRev_->addItem(L("Working tree (uncommitted)"), kWorktree);
    for (const auto& b : refs.branches) {
        baseRev_->addItem(qs(b), qs(b));
        headRev_->addItem(qs(b), qs(b));
    }
    for (const auto& t : refs.tags) {
        baseRev_->addItem(qs(t), qs(t));
        headRev_->addItem(qs(t), qs(t));
    }
    for (const auto& c : refs.commits) {
        QString text = qs(c.first) + QString::fromUtf8("  —  ") + qs(c.second).left(60);
        baseRev_->addItem(text, qs(c.first));
        headRev_->addItem(text, qs(c.first));
    }
    if (keepBase.isEmpty()) {
        for (const char* name : {"origin/main", "origin/master", "main", "master"}) {
            if (baseRev_->findData(name) >= 0) {
                keepBase = name;
                break;
            }
        }
        if (keepBase.isEmpty() && refs.commits.size() > 1) keepBase = qs(refs.commits[1].first);
    }
    if (keepHead.isEmpty()) keepHead = "HEAD";
    setRev(baseRev_, keepBase);
    setRev(headRev_, keepHead);
    QString keepRange = histRange_->currentText();
    histRange_->clear();
    histRange_->addItem("HEAD", "HEAD");
    for (const auto& b : refs.branches) histRange_->addItem(qs(b), qs(b));
    if (!refs.current.empty() && refs.current != "HEAD") {
        int at = histRange_->findData(qs(refs.current));
        if (at > 0) keepRange = keepRange.isEmpty() || keepRange == "HEAD" ? qs(refs.current) : keepRange;
    }
    if (!keepRange.isEmpty()) histRange_->setCurrentText(keepRange);
    status_->setText(L("Branches: %1, tags: %2").arg(refs.branches.size()).arg(refs.tags.size()));
}

void MainWindow::suggestOutput() {
    if (!outputAuto_ && !output_->text().isEmpty()) return;
    QString base = srcKind_->currentIndex() == 0 ? headDir_->text().trimmed() : repo_->text().trimmed();
    if (base.isEmpty()) return;
    output_->setText(QDir::toNativeSeparators(QDir(QDir::fromNativeSeparators(base)).filePath("impact")));
    outputAuto_ = true;
}

void MainWindow::pickDir(QLineEdit* edit, const char* title) {
    QString start = edit->text().isEmpty() ? lastDir_ : edit->text();
    QString dir = QFileDialog::getExistingDirectory(this, L(title), start);
    if (dir.isEmpty()) return;
    edit->setText(QDir::toNativeSeparators(dir));
    lastDir_ = QFileInfo(dir).absolutePath();
}

void MainWindow::pickOwners() {
    QString f = QFileDialog::getOpenFileName(this, L("Owners file"), owners_->text().isEmpty() ? lastDir_ : owners_->text(),
                                             L("Owners") + " (*.yml *.yaml CODEOWNERS);;" + L("All files") + " (*)");
    if (!f.isEmpty()) owners_->setText(QDir::toNativeSeparators(f));
}

void MainWindow::pickOutput() {
    QString dir = QFileDialog::getExistingDirectory(this, L("Output folder"),
                                                    output_->text().isEmpty() ? lastDir_ : output_->text());
    if (dir.isEmpty()) return;
    output_->setText(QDir::toNativeSeparators(dir));
    outputAuto_ = false;
}

void MainWindow::openOutputFolder() {
    if (!lastFolder_.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(lastFolder_));
}

void MainWindow::setFolders(const QString& base, const QString& head) {
    srcKind_->setCurrentIndex(0);
    baseDir_->setText(QDir::toNativeSeparators(base));
    headDir_->setText(QDir::toNativeSeparators(head));
    updateSourceUi();
    suggestOutput();
}

void MainWindow::setRepository(const QString& repo, const QString& baseRev, const QString& headRev) {
    srcKind_->setCurrentIndex(1);
    repo_->setText(QDir::toNativeSeparators(repo));
    updateSourceUi();
    refreshRefs();
    if (!baseRev.isEmpty()) setRev(baseRev_, baseRev);
    if (!headRev.isEmpty()) setRev(headRev_, headRev);
    suggestOutput();
}

bool MainWindow::collectOptions(imp::RunOptions& opt, QString& error) {
    if (srcKind_->currentIndex() == 0) {
        QString b = QDir::fromNativeSeparators(baseDir_->text().trimmed());
        QString h = QDir::fromNativeSeparators(headDir_->text().trimmed());
        if (b.isEmpty() || h.isEmpty()) {
            error = L("Choose both folders: before and after the change.");
            return false;
        }
        if (!QFileInfo(b).isDir() || !QFileInfo(h).isDir()) {
            error = L("Folder not found: ") + QDir::toNativeSeparators(QFileInfo(b).isDir() ? h : b);
            return false;
        }
        opt.baseDir = us(b);
        opt.headDir = us(h);
    } else {
        QString r = QDir::fromNativeSeparators(repo_->text().trimmed());
        if (r.isEmpty()) {
            error = L("Choose the git repository.");
            return false;
        }
        opt.repo = us(r);
        opt.baseRev = us(revOf(baseRev_));
        opt.headRev = us(revOf(headRev_));
        if (opt.baseRev.empty()) {
            error = L("Choose the base revision: a branch, tag or commit.");
            return false;
        }
        if (opt.headRev.empty()) opt.headRev = "HEAD";
    }
    QString owners = owners_->text().trimmed();
    if (!owners.isEmpty()) opt.ownersFile = us(QDir::fromNativeSeparators(owners));
    opt.impact.mode = mode_->currentIndex() == 1 ? d2d::Mode::Sql : mode_->currentIndex() == 2 ? d2d::Mode::Dag
                                                                                               : d2d::Mode::All;
    const dq::Dialect dialects[] = {dq::Dialect::Unknown, dq::Dialect::ClickHouse, dq::Dialect::Postgres,
                                    dq::Dialect::Greenplum};
    opt.impact.dialect = dialects[std::max(0, std::min(3, dialect_->currentIndex()))];
    opt.impact.maxDepth = depth_->value();
    for (const auto& p : exclude_->text().split(',', Qt::SkipEmptyParts)) {
        if (!p.trimmed().isEmpty()) opt.excludes.push_back(us(p.trimmed()));
    }
    opt.formats.clear();
    if (fmtMd_->isChecked()) opt.formats.push_back("md");
    if (fmtJson_->isChecked()) opt.formats.push_back("json");
    if (fmtHtml_->isChecked()) opt.formats.push_back("html");
    if (fmtDrawio_->isChecked()) opt.formats.push_back("drawio");
    opt.impactOnly = impactOnly_->isChecked();
    opt.lang = mdLang_->currentIndex() == 1 ? "ru" : "en";
    QString out = output_->text().trimmed();
    opt.output = opt.formats.empty() || out.isEmpty() ? std::string() : us(QDir::fromNativeSeparators(out));
    return true;
}

void MainWindow::setBusy(bool busy) {
    runBtn_->setEnabled(!busy);
    actRun_->setEnabled(!busy);
    if (busy) {
        QApplication::setOverrideCursor(Qt::BusyCursor);
        status_->setText(L("Working..."));
    } else {
        QApplication::restoreOverrideCursor();
    }
}

void MainWindow::startRun() {
    if (worker_) return;
    imp::RunOptions opt;
    QString error;
    if (!collectOptions(opt, error)) {
        QMessageBox::information(this, "dag2impact", error);
        return;
    }
    saveSettings();
    setBusy(true);
    log(L("Analyzing..."));
    auto holder = std::make_shared<std::shared_ptr<RunOutput>>();
    std::string folder = opt.output;
    worker_ = QThread::create([opt, folder, holder]() { *holder = runImpact(opt, folder); });
    connect(worker_, &QThread::finished, this, [this, holder]() {
        worker_->deleteLater();
        worker_ = nullptr;
        setBusy(false);
        onFinished(*holder);
    });
    worker_->start();
}

QString MainWindow::levelLabel(imp::Level l) const {
    switch (l) {
        case imp::Level::Breaking: return L("Breaking");
        case imp::Level::Warning: return L("Warning");
        default: return L("Safe");
    }
}

void MainWindow::onFinished(std::shared_ptr<RunOutput> out) {
    if (!out) return;
    const bool fresh = out != last_;
    if (fresh) {
        for (const auto& l : out->log) log(qs(l));
        if (out->ok) {
            for (const auto& w : out->result.analysis.warnings) log(L("warning: ") + qs(w));
        }
    }
    if (!out->ok) {
        if (fresh) {
            log(L("error: ") + qs(out->error));
            status_->setText(L("Error"));
            tabs_->setCurrentIndex(6);
            QMessageBox::warning(this, "dag2impact", qs(out->error));
        }
        return;
    }
    last_ = out;
    lastFolder_ = qs(out->folder);
    folderBtn_->setEnabled(!lastFolder_.isEmpty());
    actOpenFolder_->setEnabled(!lastFolder_.isEmpty());
    copyMdBtn_->setEnabled(true);
    actCopyMd_->setEnabled(true);
    drawioBtn_->setEnabled(true);
    actDrawio_->setEnabled(true);

    const imp::Analysis& a = out->result.analysis;
    // Verdict banner
    imp::Level v = a.changes.empty() ? imp::Level::Safe : a.verdict;
    QString text = a.changes.empty() ? L("No changes in DDL, SQL or DAGs")
                   : v == imp::Level::Breaking ? L("Breaking changes: contracts of tables or DAGs are broken")
                   : v == imp::Level::Warning  ? L("Changes that need attention")
                                               : L("Safe changes");
    verdict_->setText("<span style=\"font-size: 14pt; font-weight: 600;\">" + text.toHtmlEscaped() +
                      "</span>&nbsp;&nbsp;<span>" + qs(out->result.baseName).toHtmlEscaped() + QString::fromUtf8(" → ") +
                      qs(out->result.headName).toHtmlEscaped() + "</span>");
    verdict_->setStyleSheet(QString("QLabel#verdict { background: %1; color: %2; border-left: 5px solid %2; "
                                    "border-radius: 4px; padding: 8px 12px; }")
                                .arg(levelBackground(v).name(), levelColor(v).name()));
    verdict_->setVisible(true);
    fillStats();

    QStringList notes;
    notes << L("Changed files: %1").arg(a.changedFiles.size());
    notes << L("Tables and DAGs reached: %1").arg(a.impacted.size());
    if (!a.reviewers.empty()) {
        QStringList who;
        for (const auto& r : a.reviewers) who << qs(r.owner);
        notes << L("Review: ") + who.join(", ");
    }
    if (!lastFolder_.isEmpty()) notes << L("Files: %1").arg(QDir::toNativeSeparators(lastFolder_));
    if (!a.warnings.empty()) notes << L("Warnings: %1 (see Log)").arg(a.warnings.size());
    summary_->setText(notes.join(QString::fromUtf8("   ·   ")));

    fillChanges();
    fillPath();
    fillRadius();
    fillRecalc();
    renderReport();
    if (fresh) {
        tabs_->setCurrentIndex(0);
        QString where = lastFolder_.isEmpty() ? QString() : " " + L("to") + " " + QDir::toNativeSeparators(lastFolder_);
        log(L("Done in %1 s: %2 files written").arg(out->seconds, 0, 'f', 2).arg(out->result.written.size()) + where);
        status_->setText(L("Done: %1").arg(levelLabel(v)) + where);
    }
}

void MainWindow::fillStats() {
    const bool have = last_ && last_->ok;
    int values[kStats] = {0, 0, 0, 0, 0, 0, 0};
    if (have) {
        const auto& a = last_->result.analysis;
        values[0] = a.count(imp::Level::Breaking);
        values[1] = a.count(imp::Level::Warning);
        values[2] = a.count(imp::Level::Safe);
        values[3] = static_cast<int>(a.broken.size());
        values[4] = a.affectedFinals();
        values[5] = a.affectedDags();
        values[6] = a.recalcFinals();
    }
    const imp::Level colors[] = {imp::Level::Breaking, imp::Level::Warning, imp::Level::Safe, imp::Level::Breaking};
    for (int i = 0; i < kStats; ++i) {
        statNum_[i]->setText(have ? QString::number(values[i]) : QString::fromUtf8("—"));
        QString style;
        if (have && i < 4 && values[i] > 0) style = "color: " + levelColor(colors[i]).name() + ";";
        if (have && i == 6 && values[i] > 0) style = "color: " + levelColor(imp::Level::Warning).name() + ";";
        statNum_[i]->setStyleSheet(style);
    }
}

void MainWindow::fillChanges() {
    changes_->clear();
    if (!last_ || !last_->ok) return;
    const imp::Analysis& a = last_->result.analysis;
    const std::string lang = language() == Lang::Ru ? "ru" : "en";
    const int f = levelFilter_->currentIndex();
    auto shown = [f](imp::Level l) {
        switch (f) {
            case 1: return l == imp::Level::Breaking;
            case 2: return l != imp::Level::Safe;
            case 3: return l == imp::Level::Warning;
            case 4: return l == imp::Level::Safe;
            default: return true;
        }
    };
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    auto addRow = [&](imp::Level l, const QString& obj, const QString& what, const QString& where, int data) {
        auto* item = new QTreeWidgetItem(QStringList() << levelLabel(l) << obj << what << where);
        item->setData(0, Qt::UserRole, data);
        item->setForeground(0, levelColor(l));
        QFont bold = item->font(0);
        bold.setBold(true);
        item->setFont(0, bold);
        item->setFont(1, mono);
        item->setToolTip(2, what);
        changes_->addTopLevelItem(item);
    };
    // Broken links first: they are the reason to stop the merge.
    if (shown(imp::Level::Breaking)) {
        for (size_t i = 0; i < a.broken.size(); ++i) {
            const auto& b = a.broken[i];
            addRow(imp::Level::Breaking, qs(a.label(b.table)), L("Broken link: ") + plain(imp::brokenText(b, a, lang)),
                   b.uses.empty() ? QString() : qs(b.uses[0].file), -1 - static_cast<int>(i));
        }
    }
    std::vector<size_t> order(a.changes.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t x, size_t y) { return a.changes[x].level > a.changes[y].level; });
    for (size_t i : order) {
        const auto& c = a.changes[i];
        if (!shown(c.level)) continue;
        QString obj = qs(imp::changeObject(a, c));
        if (d2d::startsWith(c.object, "dag:")) obj = "DAG " + obj;
        QString what = plain(imp::describeChange(c, lang));
        if (!c.note.empty()) what += QString::fromUtf8(" — ") + qs(imp::explain(c.note, lang));
        addRow(c.level, obj, what, qs(c.file), static_cast<int>(i));
    }
    changes_->resizeColumnToContents(0);
    changes_->resizeColumnToContents(1);
    changes_->setColumnWidth(1, std::min(changes_->columnWidth(1), 240));
    changes_->resizeColumnToContents(3);
    changes_->setColumnWidth(3, std::min(changes_->columnWidth(3), 300));
    if (changes_->topLevelItemCount() > 0) {
        changes_->setCurrentItem(changes_->topLevelItem(0));
    } else {
        changeDetails_->setHtml("<p>" + L("Nothing at this level.") + "</p>");
    }
}

void MainWindow::showChange(QTreeWidgetItem* item) {
    if (!item || !last_ || !last_->ok) return;
    const imp::Analysis& a = last_->result.analysis;
    const std::string lang = language() == Lang::Ru ? "ru" : "en";
    const int data = item->data(0, Qt::UserRole).toInt();
    const QString muted = themeMuted().name();
    QString html = "<html><body style=\"margin: 6px 8px;\">";
    std::vector<std::string> objects;
    if (data < 0) {
        const auto& b = a.broken[static_cast<size_t>(-1 - data)];
        html += "<p><b style=\"color:" + levelColor(imp::Level::Breaking).name() + "\">" + L("Broken link") + "</b></p>";
        html += "<p>" + codeHtml(imp::brokenText(b, a, lang)) + "</p>";
        for (const auto& u : b.uses) {
            html += "<p style=\"color:" + muted + "\"><code>" + qs(u.file).toHtmlEscaped() + "</code><br><code>" +
                    qs(u.text).toHtmlEscaped() + "</code></p>";
        }
        objects.push_back(b.table);
        for (const auto& r : b.readers) objects.push_back(r);
    } else {
        const auto& c = a.changes[static_cast<size_t>(data)];
        html += "<p><b style=\"color:" + levelColor(c.level).name() + "\">" + levelLabel(c.level) + "</b>&nbsp;&nbsp;";
        html += d2d::startsWith(c.object, "file:") ? QString() : "<code>" + qs(a.label(c.object)).toHtmlEscaped() + "</code>";
        html += "</p><p>" + codeHtml(imp::describeChange(c, lang)) + "</p>";
        if (!c.note.empty()) html += "<p style=\"color:" + muted + "\">" + qs(imp::explain(c.note, lang)).toHtmlEscaped() + "</p>";
        if (!c.file.empty()) html += "<p>" + L("Where") + ": <code>" + qs(c.file).toHtmlEscaped() + "</code></p>";
        if (d2d::startsWith(c.object, "file:")) {
            for (const auto& t : d2d::split(c.table, ',')) objects.push_back(imp::tableId(d2d::toLower(d2d::trim(t))));
        } else {
            objects.push_back(c.object);
        }
    }
    {
        std::string target = data < 0 ? a.broken[static_cast<size_t>(-1 - data)].table : a.changes[static_cast<size_t>(data)].object;
        html += "<p><a href=\"path:" + qs(target).toHtmlEscaped() + "\"><b>" + L("Show the path on the graph") +
                QString::fromUtf8(" →</b></a></p>");
    }
    // Downstream of the objects of this change.
    QStringList down;
    for (const auto& im : a.impacted) {
        if (im.hop == 0) continue;
        bool mine = false;
        for (const auto& o : objects) mine = mine || std::find(im.causes.begin(), im.causes.end(), o) != im.causes.end();
        if (!mine) continue;
        const imp::Entity* e = a.entity(im.id);
        QString kind = e && e->kind == "dag" ? "DAG" : e ? qs(imp::roleText(e->role, lang)) : QString();
        down << "<a href=\"ent:" + qs(im.id).toHtmlEscaped() + "\"><code>" + qs(a.label(im.id)).toHtmlEscaped() +
                    "</code></a> <span style=\"color:" + muted + "\">" + kind.toHtmlEscaped() + ", " +
                    hopsText(im.hop) + "</span>";
    }
    if (!down.isEmpty()) {
        html += "<p><b>" + L("Downstream") + "</b> (" + QString::number(down.size()) + ")<br>" + down.join("<br>") + "</p>";
    } else {
        html += "<p style=\"color:" + muted + "\">" + L("Nothing downstream in the graph.") + "</p>";
    }
    std::set<std::string> owners;
    for (const auto& o : objects) {
        auto it = a.ownersOf.find(o);
        if (it != a.ownersOf.end()) owners.insert(it->second.begin(), it->second.end());
    }
    if (!owners.empty()) {
        QStringList w;
        for (const auto& o : owners) w << qs(o).toHtmlEscaped();
        html += "<p>" + L("Owners") + ": " + w.join(", ") + "</p>";
    }
    changeDetails_->setHtml(html + "</body></html>");
}

void MainWindow::fillPath() {
    if (!last_ || !last_->ok) {
        path_->clearGraph();
        pathDetails_->clear();
        return;
    }
    const imp::Analysis& a = last_->result.analysis;
    const std::string lang = language() == Lang::Ru ? "ru" : "en";
    imp::PathOptions po;
    po.safeSeeds = !pathProblems_->isChecked();
    path_->setGraph(imp::impactPath(a, lang, po), lang);
    if (path_->selected() < 0) showPathNode(-1);
}

void MainWindow::openPath(const std::string& id) {
    tabs_->setCurrentIndex(0);
    if (path_->selectId(id)) return;
    // Hidden by "Only problems": show everything and try again.
    if (pathProblems_->isChecked()) {
        pathProblems_->setChecked(false);
        path_->selectId(id);
    }
}

void MainWindow::showPathNode(int index) {
    const imp::PathGraph& g = path_->graph();
    if (!last_ || !last_->ok || g.nodes.empty()) {
        pathDetails_->clear();
        return;
    }
    const std::string lang = language() == Lang::Ru ? "ru" : "en";
    const QString muted = themeMuted().name();
    auto link = [&](int i) {
        const imp::PathNode& n = g.nodes[static_cast<size_t>(i)];
        QString t = n.kind == "mr" ? QString("MR") : qs(n.title).toHtmlEscaped();
        if (n.kind == "dag") t = "DAG " + t;
        QString style = n.state == "fails" || (n.state == "changed" && n.level == imp::Level::Breaking)
                            ? " style=\"color:" + levelColor(imp::Level::Breaking).name() + "\""
                            : QString();
        QString a = "<a href=\"pn:" + QString::number(i) + "\"" + style + "><code>" + t + "</code></a>";
        if (n.final) a = "<b>" + a + "</b>";
        if (n.state == "fails") a += QString::fromUtf8(" ×");
        return a;
    };
    auto toneCss = [&](int tone) {
        if (tone == 3) return levelColor(imp::Level::Breaking).name();
        if (tone == 2) return levelColor(imp::Level::Warning).name();
        if (tone == 1) return levelColor(imp::Level::Safe).name();
        if (tone == 4) return muted;
        return QString();
    };
    QString html = "<html><body style=\"margin: 6px 8px;\">";
    if (index < 0 || static_cast<size_t>(index) >= g.nodes.size()) {
        html += "<p><b>" + L("Path from the MR") + "</b></p><p style=\"color:" + muted + "\">" +
                L("Columns from left to right: the MR, the files it changes, the tables and DAGs they change, and "
                  "everything below them down to the final marts. Click a card to keep only its path.") +
                "</p>";
        auto chains = imp::pathChains(g, 15);
        QStringList rows;
        for (const auto& ch : chains) {
            if (ch.size() < 3) continue;
            QStringList parts;
            for (int i : ch) {
                if (g.nodes[static_cast<size_t>(i)].kind != "mr") parts << link(i);
            }
            rows << parts.join(QString::fromUtf8(" → "));
        }
        if (!rows.isEmpty()) {
            html += "<p><b>" + L("Ways to the final marts") + "</b></p><p>" + rows.join("<br><br>") + "</p>";
        } else {
            html += "<p style=\"color:" + muted + "\">" + L("The changes reach no final mart.") + "</p>";
        }
        pathDetails_->setHtml(html + "</body></html>");
        return;
    }
    const imp::PathNode& n = g.nodes[static_cast<size_t>(index)];
    html += "<p><code><b style=\"font-size: 11pt;\">" + (n.kind == "mr" ? QString("MR") : qs(n.title).toHtmlEscaped()) +
            "</b></code></p>";
    if (!n.sub.empty()) html += "<p style=\"color:" + muted + "\">" + qs(n.sub).toHtmlEscaped() + "</p>";
    QString state;
    QColor sc = levelColor(n.level);
    if (n.state == "fails") state = L("Will fail at run time"), sc = levelColor(imp::Level::Breaking);
    else if (n.state == "changed") state = L("Changed in the MR") + ": " + levelLabel(n.level);
    else if (n.state == "reached") state = L("At risk: %1 from the change").arg(hopsText(n.hop));
    else if (n.state == "file") state = L("Changed file");
    if (!state.isEmpty()) html += "<p><b style=\"color:" + sc.name() + "\">" + state.toHtmlEscaped() + "</b></p>";
    if (!n.lines.empty()) {
        QStringList lines;
        for (const auto& l : n.lines) {
            QString c = toneCss(l.tone);
            lines << (c.isEmpty() ? QString() : "<span style=\"color:" + c + "\">") + qs(l.text).toHtmlEscaped() +
                         (c.isEmpty() ? QString() : "</span>");
        }
        html += "<p>" + lines.join("<br>") + "</p>";
    }
    if (n.kind != "mr") {
        auto chain = imp::pathTo(g, index);
        QStringList parts;
        for (int i : chain) parts << link(i);
        html += "<p><b>" + L("Path from the MR") + "</b><br>" + parts.join(QString::fromUtf8(" → ")) + "</p>";
    }
    // Below: every node reached from this one, the final marts first.
    std::vector<char> down(g.nodes.size(), 0);
    std::vector<int> queue{index};
    down[static_cast<size_t>(index)] = 1;
    for (size_t q = 0; q < queue.size(); ++q) {
        for (const auto& e : g.edges) {
            if (e.from == queue[q] && !down[static_cast<size_t>(e.to)]) {
                down[static_cast<size_t>(e.to)] = 1;
                queue.push_back(e.to);
            }
        }
    }
    QStringList marts, others;
    for (size_t i = 1; i < queue.size(); ++i) {
        const imp::PathNode& m = g.nodes[static_cast<size_t>(queue[i])];
        if (m.kind == "file") continue;
        (m.final ? marts : others) << link(queue[i]);
    }
    if (!marts.isEmpty()) html += "<p><b>" + L("Final marts below") + "</b> (" + QString::number(marts.size()) + ")<br>" + marts.join("<br>") + "</p>";
    if (!others.isEmpty())
        html += "<p><b>" + L("Also below") + "</b> (" + QString::number(others.size()) + ")<br>" + others.join(", ") + "</p>";
    if (marts.isEmpty() && others.isEmpty() && n.kind != "mr" && n.kind != "file")
        html += "<p style=\"color:" + muted + "\">" + L("Nothing below it in the graph.") + "</p>";
    if (!n.owners.empty()) {
        QStringList w;
        for (const auto& o : n.owners) w << qs(o).toHtmlEscaped();
        html += "<p>" + L("Owners") + ": " + w.join(", ") + "</p>";
    }
    if (!n.files.empty() && n.kind != "file") {
        QStringList files;
        for (size_t i = 0; i < n.files.size() && i < 6; ++i) files << "<code>" + qs(n.files[i]).toHtmlEscaped() + "</code>";
        html += "<p style=\"color:" + muted + "\">" + files.join("<br>") + "</p>";
    } else if (n.kind == "file" && !n.files.empty()) {
        html += "<p style=\"color:" + muted + "\"><code>" + qs(n.files[0]).toHtmlEscaped() + "</code></p>";
    }
    html += "<p><a href=\"all\">" + L("Show the whole graph") + "</a></p>";
    pathDetails_->setHtml(html + "</body></html>");
}

void MainWindow::fillRadius() {
    radius_->clear();
    diagram_->clearGraph();
    if (!last_ || !last_->ok) return;
    const imp::Analysis& a = last_->result.analysis;
    const std::string lang = language() == Lang::Ru ? "ru" : "en";
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    auto makeItem = [&](const imp::Impacted& im) {
        const imp::Entity* e = a.entity(im.id);
        QString name = qs(a.label(im.id));
        QString kind;
        if (e && e->kind == "dag") kind = "DAG" + (e->schedule.empty() ? QString() : "  " + qs(e->schedule));
        else if (e && !e->role.empty()) kind = qs(imp::roleText(e->role, lang));
        QString dist = im.hop == 0 ? L("changed") : hopsText(im.hop);
        auto ow = a.ownersOf.find(im.id);
        QString owners;
        if (ow != a.ownersOf.end()) {
            QStringList w;
            for (const auto& o : ow->second) w << qs(o);
            owners = w.join(" ");
        }
        auto* item = new QTreeWidgetItem(QStringList() << name + (kind.isEmpty() ? QString() : "   " + kind) << dist << owners);
        item->setData(0, Qt::UserRole, qs(im.id));
        item->setForeground(1, hopColor(a, im));
        QFont f = mono;
        if (e && e->role == "final") f.setBold(true);
        item->setFont(0, f);
        QFont b = item->font(1);
        b.setBold(im.hop == 0);
        item->setFont(1, b);
        return item;
    };
    if (radiusView_->currentIndex() == 0) {
        std::map<std::string, std::vector<const imp::Impacted*>> kids;
        for (const auto& im : a.impacted) {
            if (im.hop > 0) kids[im.via].push_back(&im);
        }
        std::function<void(QTreeWidgetItem*, const imp::Impacted&, int)> add = [&](QTreeWidgetItem* parent,
                                                                                    const imp::Impacted& im, int depth) {
            QTreeWidgetItem* item = makeItem(im);
            if (parent) parent->addChild(item);
            else radius_->addTopLevelItem(item);
            if (depth > 60) return;
            auto it = kids.find(im.id);
            if (it == kids.end()) return;
            for (const auto* k : it->second) add(item, *k, depth + 1);
        };
        std::vector<const imp::Impacted*> roots;
        for (const auto& im : a.impacted) {
            if (im.hop == 0) roots.push_back(&im);
        }
        std::stable_sort(roots.begin(), roots.end(), [&](const imp::Impacted* x, const imp::Impacted* y) {
            return imp::ownLevel(a, *x) > imp::ownLevel(a, *y);
        });
        for (const auto* r : roots) add(nullptr, *r, 0);
        radius_->setRootIsDecorated(true);
        radius_->expandAll();
    } else {
        std::map<int, QTreeWidgetItem*> groups;
        for (const auto& im : a.impacted) {
            QTreeWidgetItem*& g = groups[im.hop];
            if (!g) {
                g = new QTreeWidgetItem(QStringList() << (im.hop == 0 ? L("Changed") : hopsText(im.hop) + (language() == Lang::Ru ? QString::fromUtf8(" ниже") : QString(" away"))));
                QFont f = g->font(0);
                f.setBold(true);
                g->setFont(0, f);
                g->setForeground(0, hopColor(a, im));
                radius_->addTopLevelItem(g);
            }
            g->addChild(makeItem(im));
        }
        for (auto& kv : groups) kv.second->setText(1, QString::number(kv.second->childCount()));
        radius_->setRootIsDecorated(true);
        radius_->expandAll();
    }
    radius_->resizeColumnToContents(0);
    radius_->resizeColumnToContents(1);

    // Diagram: the same colors as the draw.io file.
    d2d::Graph g = imp::impactGraph(a, lang);
    QHash<QString, NodeColors> colors;
    for (const auto& n : g.nodes()) {
        const imp::Impacted* im = a.impact(n.id);
        if (!im) continue;
        imp::ZoneColor z = imp::zoneColor(im);
        NodeColors c;
        c.fill = QColor(qs(z.fill));
        c.stroke = QColor(qs(z.stroke));
        c.text = QColor(qs(z.font));
        c.strong = im->hop == 0;
        colors.insert(qs(n.id), c);
    }
    imp::ZoneColor none = imp::zoneColor(nullptr);
    NodeColors others;
    others.fill = QColor(qs(none.fill));
    others.stroke = QColor(qs(none.stroke));
    others.text = QColor(qs(none.font));
    diagram_->setNodeColors(colors, others);
    if (!g.nodes().empty()) diagram_->showGraph(g, true);
    if (!a.impacted.empty()) {
        showEntity(qs(a.impacted.front().id));
    } else {
        entityDetails_->setHtml("<p>" + L("Nothing is affected.") + "</p>");
    }
}

void MainWindow::showEntity(const QString& qid) {
    if (!last_ || !last_->ok) return;
    const imp::Analysis& a = last_->result.analysis;
    const std::string lang = language() == Lang::Ru ? "ru" : "en";
    const std::string id = us(qid);
    const imp::Entity* e = a.entity(id);
    const imp::Impacted* im = a.impact(id);
    const QString muted = themeMuted().name();
    QString html = "<html><body style=\"margin: 6px 8px;\"><p><code><b>" + qs(a.label(id)).toHtmlEscaped() + "</b></code>";
    if (e && e->kind == "dag") html += "&nbsp; DAG" + (e->schedule.empty() ? QString() : " <code>" + qs(e->schedule).toHtmlEscaped() + "</code>");
    else if (e && !e->role.empty()) html += "&nbsp; " + qs(imp::roleText(e->role, lang)).toHtmlEscaped();
    html += "</p>";
    if (im) {
        if (im->hop == 0) {
            html += "<p><b style=\"color:" + levelColor(imp::ownLevel(a, *im)).name() + "\">" + L("Changed") + "</b></p>";
        } else {
            // The path back to a changed entity.
            QStringList path;
            const imp::Impacted* cur = im;
            int guard = 0;
            while (cur && guard++ < 50) {
                path.prepend("<code>" + qs(a.label(cur->id)).toHtmlEscaped() + "</code>");
                cur = cur->via.empty() ? nullptr : a.impact(cur->via);
            }
            html += "<p><b style=\"color:" + hopColor(a, *im).name() + "\">" + hopsText(im->hop) + "</b>&nbsp; " +
                    path.join(QString::fromUtf8(" → ")) + "</p>";
        }
        if (!im->causes.empty()) {
            QStringList causes;
            for (const auto& c : im->causes) causes << "<code>" + qs(a.label(c)).toHtmlEscaped() + "</code>";
            html += "<p style=\"color:" + muted + "\">" + L("Because of") + ": " + causes.join(", ") + "</p>";
        }
    } else {
        html += "<p style=\"color:" + muted + "\">" + L("Not affected") + "</p>";
    }
    QStringList own;
    for (const auto& c : a.changes) {
        if (c.object == id) own << codeHtml(imp::describeChange(c, lang));
    }
    if (!own.isEmpty()) html += "<p>" + own.join("<br>") + "</p>";
    auto ow = a.ownersOf.find(id);
    if (ow != a.ownersOf.end()) {
        QStringList w;
        for (const auto& o : ow->second) w << qs(o).toHtmlEscaped();
        html += "<p>" + L("Owners") + ": " + w.join(", ") + "</p>";
    }
    if (e && !e->files.empty()) {
        QStringList files;
        for (size_t i = 0; i < e->files.size() && i < 6; ++i) files << "<code>" + qs(e->files[i]).toHtmlEscaped() + "</code>";
        html += "<p style=\"color:" + muted + "\">" + files.join("<br>") + "</p>";
    }
    entityDetails_->setHtml(html + "</body></html>");
}

void MainWindow::fillRecalc() {
    recalc_->clear();
    if (!last_ || !last_->ok) {
        recalcHint_->setText(L("Columns whose values will change: formulas, filters and parameters that changed, "
                               "and everything computed from them downstream."));
        return;
    }
    const imp::Analysis& a = last_->result.analysis;
    auto rec = imp::recalcByTable(a);
    if (rec.empty()) {
        recalcHint_->setText(L("No column is computed differently: data in the tables stays as it is."));
        return;
    }
    QStringList finals;
    for (const auto& t : rec) {
        if (t.final) finals << qs(a.label(t.table));
    }
    recalcHint_->setText(
        L("Values of these columns will differ from what the tables hold now.") +
        (finals.isEmpty() ? QString()
                          : " " + L("Final marts that need a backfill of the history: %1.").arg(finals.join(", "))));
    for (const auto& t : rec) {
        auto* top = new QTreeWidgetItem(recalc_);
        QString name = qs(a.label(t.table));
        if (t.final) name += "  ·  " + L("final");
        top->setText(0, name);
        top->setText(1, t.hop == 0 ? L("changed") : QString::number(t.hop));
        QStringList via;
        for (const auto& v : t.via) via << qs(v);
        top->setText(2, via.join(", "));
        QStringList cols;
        if (t.allRows) cols << L("all rows");
        for (const auto& c : t.columns) cols << qs(c);
        top->setText(3, cols.join(", "));
        top->setData(0, Qt::UserRole, qs(t.table));
        QFont f = top->font(0);
        f.setBold(true);
        top->setFont(0, f);
        QColor c = t.hop == 0 ? levelColor(imp::Level::Warning) : themeIsDark() ? QColor("#ffa657") : QColor("#bc4c00");
        top->setForeground(1, c);
        for (const imp::Recalc* r : t.items) {
            auto* it = new QTreeWidgetItem(top);
            it->setText(0, r->column.empty() ? L("all rows") : qs(r->column));
            it->setText(1, r->hop == 0 ? L("changed") : QString::number(r->hop));
            it->setText(2, qs(r->via));
            it->setText(3, plain(r->expr) + (r->file.empty() ? QString() : "   (" + qs(r->file) + ")"));
            it->setToolTip(3, qs(r->expr));
        }
        top->setExpanded(rec.size() <= 12);
    }
    for (int c = 0; c < 3; ++c) recalc_->resizeColumnToContents(c);
}

std::shared_ptr<HistoryOutput> runHistoryAnalysis(const imp::RunOptions& opt, const std::string& range, int maxCommits) {
    auto out = std::make_shared<HistoryOutput>();
    out->options = opt;
    out->range = range;
    QElapsedTimer timer;
    timer.start();
    auto logFn = [&out](const std::string& line) { out->log.push_back(line); };
    try {
        imp::RunOptions ro = opt;
        ro.output = "-";  // nothing written: the app shows it
        imp::HistoryRun hr;
        if (imp::runHistory(ro, range, maxCommits, hr, out->error, logFn) == imp::kExitOk) {
            out->history = std::move(hr.history);
            out->ok = true;
        }
    } catch (const std::exception& e) {
        out->error = std::string("internal error: ") + e.what();
    }
    out->seconds = static_cast<double>(timer.elapsed()) / 1000.0;
    return out;
}

void MainWindow::startHistory() {
    if (histWorker_) return;
    if (srcKind_->currentIndex() != 1) {
        QMessageBox::information(this, "dag2impact", L("The history needs a git repository: choose \"Git repository\" in step 1."));
        return;
    }
    QString r = QDir::fromNativeSeparators(repo_->text().trimmed());
    if (r.isEmpty()) {
        QMessageBox::information(this, "dag2impact", L("Choose the git repository."));
        return;
    }
    imp::RunOptions opt;
    QString error;
    if (!collectOptions(opt, error)) {
        // Base is not needed for the history.
        opt = imp::RunOptions();
    }
    opt.repo = us(r);
    QString owners = owners_->text().trimmed();
    if (!owners.isEmpty()) opt.ownersFile = us(QDir::fromNativeSeparators(owners));
    opt.impact.maxDepth = depth_->value();
    opt.lang = language() == Lang::Ru ? "ru" : "en";
    QString range = histRange_->currentText().trimmed();
    int idx = histRange_->findText(range);
    if (idx >= 0 && !histRange_->itemData(idx).toString().isEmpty()) range = histRange_->itemData(idx).toString();
    if (range.isEmpty()) range = "HEAD";
    int maxCommits = histMax_->value();
    saveSettings();
    histBtn_->setEnabled(false);
    QApplication::setOverrideCursor(Qt::BusyCursor);
    status_->setText(L("Reading the history of %1...").arg(range));
    log(L("History of %1...").arg(range));
    auto holder = std::make_shared<std::shared_ptr<HistoryOutput>>();
    std::string rs = us(range);
    histWorker_ = QThread::create([opt, rs, maxCommits, holder]() { *holder = runHistoryAnalysis(opt, rs, maxCommits); });
    connect(histWorker_, &QThread::finished, this, [this, holder]() {
        histWorker_->deleteLater();
        histWorker_ = nullptr;
        histBtn_->setEnabled(true);
        QApplication::restoreOverrideCursor();
        onHistory(*holder);
    });
    histWorker_->start();
}

void MainWindow::onHistory(std::shared_ptr<HistoryOutput> out) {
    if (!out) return;
    for (const auto& l : out->log) log(qs(l));
    if (!out->ok) {
        log(L("error: ") + qs(out->error));
        status_->setText(L("Error"));
        QMessageBox::warning(this, "dag2impact", qs(out->error));
        return;
    }
    lastHistory_ = out;
    histReportBtn_->setEnabled(true);
    fillHistory();
    tabs_->setCurrentIndex(5);
    const auto& h = out->history;
    status_->setText(L("History: %1 commits in %2 s").arg(h.steps.size()).arg(out->seconds, 0, 'f', 1));
}

void MainWindow::fillHistory() {
    history_->clear();
    histDetails_->clear();
    if (!lastHistory_ || !lastHistory_->ok) return;
    const imp::HistoryResult& h = lastHistory_->history;
    const QString filter = histFilter_->text().trimmed().toLower();
    int withChanges = 0;
    for (const auto& s : h.steps) withChanges += s.analyzed && !s.analysis.changes.empty();
    histHint_->setText(L("%1 commits, %2 with changes in contracts or data, %3 breaking.")
                           .arg(h.steps.size())
                           .arg(withChanges)
                           .arg(h.stepsWith(imp::Level::Breaking)) +
                       (filter.isEmpty() ? QString() : "  " + L("Only commits that change \"%1\".").arg(filter)));
    // Newest first.
    for (size_t k = h.steps.size(); k-- > 0;) {
        const imp::HistoryStep& s = h.steps[k];
        const imp::Analysis& a = s.analysis;
        if (!s.analyzed || a.changes.empty()) continue;
        if (!filter.isEmpty()) {
            bool hit = false;
            for (const auto& c : a.changes) {
                QString obj = qs(a.label(c.object) + (c.column.empty() ? "" : "." + c.column)).toLower();
                hit = hit || obj.contains(filter) || qs(c.file).toLower().contains(filter);
            }
            if (!hit) continue;
        }
        auto* it = new QTreeWidgetItem(history_);
        it->setText(0, levelLabel(a.verdict));
        it->setForeground(0, levelColor(a.verdict));
        it->setText(1, qs(s.commit.date));
        it->setText(2, qs(s.commit.shortId));
        it->setText(3, qs(s.commit.author));
        it->setText(4, qs(s.commit.subject));
        it->setToolTip(4, qs(s.commit.subject));
        it->setText(5, QString::fromUtf8("%1 / %2 / %3")
                           .arg(a.count(imp::Level::Breaking))
                           .arg(a.count(imp::Level::Warning))
                           .arg(a.count(imp::Level::Safe)));
        it->setText(6, a.recalcFinals() ? QString::number(a.recalcFinals()) : QString());
        it->setData(0, Qt::UserRole, static_cast<qulonglong>(k));
    }
    for (int c : {0, 1, 2, 3, 5, 6}) history_->resizeColumnToContents(c);
    if (history_->topLevelItemCount() > 0) history_->setCurrentItem(history_->topLevelItem(0));
}

void MainWindow::showHistoryStep(QTreeWidgetItem* item) {
    if (!item || !lastHistory_) return;
    const imp::HistoryResult& h = lastHistory_->history;
    size_t k = static_cast<size_t>(item->data(0, Qt::UserRole).toULongLong());
    if (k >= h.steps.size()) return;
    const imp::HistoryStep& s = h.steps[k];
    const imp::Analysis& a = s.analysis;
    const std::string lang = language() == Lang::Ru ? "ru" : "en";
    QString html = "<p><b>" + qs(s.commit.subject).toHtmlEscaped() + "</b><br><span style=\"color: " +
                   themeMuted().name() + ";\">" + qs(s.commit.date) + " · <code>" + qs(s.commit.shortId) + "</code> · " +
                   qs(s.commit.author).toHtmlEscaped() + "</span></p><table cellspacing=\"0\" cellpadding=\"3\">";
    std::vector<const imp::Change*> list;
    for (const auto& c : a.changes) list.push_back(&c);
    std::stable_sort(list.begin(), list.end(), [](const imp::Change* x, const imp::Change* y) { return x->level > y->level; });
    for (const imp::Change* c : list) {
        std::string obj = imp::changeObject(a, *c);
        std::string key = d2d::startsWith(c->object, "file:") ? obj : a.label(c->object) + (c->column.empty() ? "" : "." + c->column);
        html += "<tr><td><span style=\"color: " + levelColor(c->level).name() + "; font-weight: 600;\">" +
                levelLabel(c->level) + "</span></td><td><a href=\"obj:" + qs(key).toHtmlEscaped() + "\"><code>" +
                qs(obj).toHtmlEscaped() + "</code></a></td><td>" + codeHtml(imp::describeChange(*c, lang)) +
                "</td><td><span style=\"color: " + themeMuted().name() + ";\"><code>" + qs(c->file).toHtmlEscaped() +
                "</code></span></td></tr>";
    }
    for (const auto& b : a.broken) {
        html += "<tr><td><span style=\"color: " + levelColor(imp::Level::Breaking).name() + "; font-weight: 600;\">" +
                L("Broken link") + "</span></td><td colspan=\"3\">" + codeHtml(imp::brokenText(b, a, lang)) + "</td></tr>";
    }
    html += "</table>";
    auto rec = imp::recalcByTable(a);
    if (!rec.empty()) {
        QStringList names;
        for (const auto& t : rec) {
            QString n = "<code>" + qs(a.label(t.table)).toHtmlEscaped() + "</code>";
            if (t.allRows) n += " (" + L("all rows") + ")";
            else if (!t.columns.empty()) {
                QStringList cs;
                for (const auto& c : t.columns) cs << qs(c).toHtmlEscaped();
                n += " (" + cs.join(", ") + ")";
            }
            names << n;
        }
        html += "<p><b>" + L("Recalculated:") + "</b> " + names.join(", ") + "</p>";
    }
    // The life of the filtered object.
    const QString filter = histFilter_->text().trimmed().toLower();
    if (!filter.isEmpty()) {
        for (const auto& kv : imp::historyTimeline(h)) {
            if (!qs(kv.first).toLower().contains(filter)) continue;
            html += "<p><b><code>" + qs(kv.first).toHtmlEscaped() + "</code></b><br>";
            for (const auto& e : kv.second) {
                const imp::HistoryStep& st = h.steps[e.step];
                const imp::Change& c = st.analysis.changes[e.change];
                html += "<span style=\"color: " + levelColor(c.level).name() + ";\">&#9679;</span> " + qs(st.commit.date) +
                        " <code>" + qs(st.commit.shortId) + "</code> " + codeHtml(imp::describeChange(c, lang)) + "<br>";
            }
            html += "</p>";
        }
    }
    histDetails_->setHtml(html);
}

void MainWindow::openHistoryReport() {
    if (!lastHistory_ || !lastHistory_->ok) return;
    imp::ReportOptions ro;
    ro.lang = mdLang_->currentIndex() == 1 ? "ru" : "en";
    ro.version = imp::kVersion;
    QString folder = output_->text().trimmed();
    if (folder.isEmpty()) folder = QDir::tempPath();
    QDir().mkpath(folder);
    QString file = QDir(QDir::fromNativeSeparators(folder)).filePath("history.html");
    bool ok = d2d::writeTextFile(d2d::pathFromUtf8(us(file)), imp::renderHistoryHtml(lastHistory_->history, ro));
    ok = ok && d2d::writeTextFile(d2d::pathFromUtf8(us(QDir(QDir::fromNativeSeparators(folder)).filePath("history.md"))),
                                  imp::renderHistoryMarkdown(lastHistory_->history, ro));
    ok = ok && d2d::writeTextFile(d2d::pathFromUtf8(us(QDir(QDir::fromNativeSeparators(folder)).filePath("history.json"))),
                                  imp::renderHistoryJson(lastHistory_->history, ro));
    if (!ok) {
        QMessageBox::warning(this, "dag2impact", L("Cannot write the file:") + "\n" + QDir::toNativeSeparators(file));
        return;
    }
    log(L("History written to %1").arg(QDir::toNativeSeparators(folder)));
    QDesktopServices::openUrl(QUrl::fromLocalFile(file));
}

void MainWindow::renderReport() {
    if (!last_ || !last_->ok) return;
    imp::ReportOptions ro = last_->result.report;
    ro.lang = language() == Lang::Ru ? "ru" : "en";
    int pos = report_->verticalScrollBar()->value();
    report_->setHtml(qs(imp::renderHtml(last_->result.analysis, ro, themeIsDark() ? "dark" : "light", false, false)));
    report_->verticalScrollBar()->setValue(pos);
}

void MainWindow::copyMarkdown() {
    if (!last_ || !last_->ok) return;
    imp::ReportOptions ro = last_->result.report;
    ro.lang = mdLang_->currentIndex() == 1 ? "ru" : "en";
    QApplication::clipboard()->setText(qs(imp::renderMarkdown(last_->result.analysis, ro)));
    status_->setText(L("Markdown copied: paste it into the pull request comment"));
}

void MainWindow::openDrawio() {
    if (!last_ || !last_->ok) return;
    QString file;
    if (!lastFolder_.isEmpty() && QFileInfo::exists(QDir(lastFolder_).filePath("impact.drawio"))) {
        file = QDir(lastFolder_).filePath("impact.drawio");
    } else {
        file = QDir(QDir::tempPath()).filePath("dag2impact-impact.drawio");
        std::string xml = imp::renderImpactDrawio(last_->result.analysis, impactOnly_->isChecked(),
                                                  mdLang_->currentIndex() == 1 ? "ru" : "en");
        if (!d2d::writeTextFile(d2d::pathFromUtf8(us(file)), xml)) {
            QMessageBox::warning(this, "dag2impact", L("Cannot write the file:") + "\n" + QDir::toNativeSeparators(file));
            return;
        }
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(file))) {
        QMessageBox::information(this, "dag2impact",
                                 L("No program opens .drawio files. Install draw.io Desktop, or open the file at "
                                   "app.diagrams.net:") +
                                     "\n" + QDir::toNativeSeparators(file));
    }
}

void MainWindow::log(const QString& line) {
    log_->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss") + "  " + line);
}

void MainWindow::showAbout() {
    QMessageBox::about(this, L("About dag2impact"),
                       QString("<h3>dag2impact %1</h3><p>%2</p><p><a href=\"%3\">%3</a></p><p>%4</p>")
                           .arg(qs(imp::kVersion),
                                L("The blast radius of a pull request for data pipelines: schema changes that "
                                  "break contracts, affected tables, marts and DAGs, reviewers. Works offline, "
                                  "reads files only."),
                                kRepoUrl, L("MIT License. Uses the cores of dag2drawio and ddl2dq.")));
}

void MainWindow::setTheme(int mode) {
    theme_ = std::min(2, std::max(0, mode));
    QSettings().setValue("theme", theme_);
    applyTheme(static_cast<ThemeMode>(theme_));
    retranslate();
}

void MainWindow::setLanguage(int lang) {
    gui::setLanguage(lang == 1 ? Lang::Ru : Lang::En);
    QSettings().setValue("language", lang == 1 ? "ru" : "en");
    retranslate();
}

// ---------------------------------------------------------------------------
// Drag and drop, settings, close
// ---------------------------------------------------------------------------
void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event) {
    QStringList dirs;
    for (const auto& url : event->mimeData()->urls()) {
        if (!url.isLocalFile()) continue;
        QFileInfo fi(url.toLocalFile());
        if (fi.isDir()) dirs << fi.absoluteFilePath();
        else if (fi.isFile() && (fi.suffix() == "yml" || fi.suffix() == "yaml" || fi.fileName() == "CODEOWNERS"))
            owners_->setText(QDir::toNativeSeparators(fi.absoluteFilePath()));
    }
    if (dirs.size() >= 2) {
        setFolders(dirs[0], dirs[1]);
    } else if (dirs.size() == 1) {
        if (imp::isGitRepo(us(dirs[0])) && baseDir_->text().isEmpty()) {
            setRepository(dirs[0], QString(), QString());
        } else if (baseDir_->text().isEmpty() || srcKind_->currentIndex() == 1) {
            srcKind_->setCurrentIndex(0);
            baseDir_->setText(QDir::toNativeSeparators(dirs[0]));
        } else {
            headDir_->setText(QDir::toNativeSeparators(dirs[0]));
            suggestOutput();
        }
    }
    event->acceptProposedAction();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (worker_) worker_->wait();
    saveSettings();
    event->accept();
}

void MainWindow::loadSettings() {
    QSettings s;
    theme_ = std::min(2, std::max(0, s.value("theme", 0).toInt()));
    restoreGeometry(s.value("geometry").toByteArray());
    if (s.contains("split")) mainSplit_->restoreState(s.value("split").toByteArray());
    srcKind_->setCurrentIndex(std::min(1, std::max(0, s.value("source", 0).toInt())));
    baseDir_->setText(s.value("baseDir").toString());
    headDir_->setText(s.value("headDir").toString());
    repo_->setText(s.value("repo").toString());
    owners_->setText(s.value("owners").toString());
    mode_->setCurrentIndex(std::min(2, std::max(0, s.value("mode", 0).toInt())));
    dialect_->setCurrentIndex(std::min(3, std::max(0, s.value("dialect", 0).toInt())));
    depth_->setValue(s.value("depth", 0).toInt());
    exclude_->setText(s.value("exclude").toString());
    QStringList formats = s.value("formats", QStringList{"md", "json", "html", "drawio"}).toStringList();
    fmtMd_->setChecked(formats.contains("md"));
    fmtJson_->setChecked(formats.contains("json"));
    fmtHtml_->setChecked(formats.contains("html"));
    fmtDrawio_->setChecked(formats.contains("drawio"));
    impactOnly_->setChecked(s.value("impactOnly", false).toBool());
    int mdLang = s.value("mdLang", -1).toInt();
    mdLang_->setCurrentIndex(mdLang >= 0 ? std::min(1, mdLang) : (language() == Lang::Ru ? 1 : 0));
    lastDir_ = s.value("lastDir").toString();
    outputAuto_ = s.value("outputAuto", true).toBool();
    output_->setText(s.value("output").toString());
    if (srcKind_->currentIndex() == 1 && !repo_->text().isEmpty()) {
        refreshRefs();
        setRev(baseRev_, s.value("baseRev").toString());
        setRev(headRev_, s.value("headRev", "HEAD").toString());
    }
}

void MainWindow::saveSettings() {
    QSettings s;
    s.setValue("geometry", saveGeometry());
    s.setValue("split", mainSplit_->saveState());
    s.setValue("source", srcKind_->currentIndex());
    s.setValue("baseDir", baseDir_->text());
    s.setValue("headDir", headDir_->text());
    s.setValue("repo", repo_->text());
    s.setValue("baseRev", revOf(baseRev_));
    s.setValue("headRev", revOf(headRev_));
    s.setValue("owners", owners_->text());
    s.setValue("mode", mode_->currentIndex());
    s.setValue("dialect", dialect_->currentIndex());
    s.setValue("depth", depth_->value());
    s.setValue("exclude", exclude_->text());
    QStringList formats;
    if (fmtMd_->isChecked()) formats << "md";
    if (fmtJson_->isChecked()) formats << "json";
    if (fmtHtml_->isChecked()) formats << "html";
    if (fmtDrawio_->isChecked()) formats << "drawio";
    s.setValue("formats", formats);
    s.setValue("impactOnly", impactOnly_->isChecked());
    s.setValue("mdLang", mdLang_->currentIndex());
    s.setValue("lastDir", lastDir_);
    s.setValue("outputAuto", outputAuto_);
    s.setValue("output", output_->text());
}

// ---------------------------------------------------------------------------
// Automatic test
// ---------------------------------------------------------------------------
int MainWindow::selfTest(const QString& output) {
    output_->setText(output);
    outputAuto_ = false;
    imp::RunOptions opt;
    QString error;
    if (!collectOptions(opt, error)) {
        std::fprintf(stderr, "self-test: %s\n", us(error).c_str());
        return 2;
    }
    auto out = runImpact(opt, opt.output);
    onFinished(out);
    if (!out->ok) {
        std::fprintf(stderr, "self-test: %s\n", out->error.c_str());
        return 1;
    }
    // Every view must have content; switch the language to check both translations.
    bool ok = changes_->topLevelItemCount() > 0 && radius_->topLevelItemCount() > 0 && diagram_->hasGraph() &&
              path_->hasGraph() && !pathDetails_->toPlainText().isEmpty() &&
              !report_->toPlainText().isEmpty() && !changeDetails_->toPlainText().isEmpty() &&
              !out->result.written.empty() &&
              (out->result.analysis.recalc.empty() || recalc_->topLevelItemCount() > 0);
    const Lang was = language();
    setLanguage(was == Lang::Ru ? 0 : 1);
    ok = ok && changes_->topLevelItemCount() > 0 && !report_->toPlainText().isEmpty() && path_->hasGraph();
    for (int i = 0; i < static_cast<int>(path_->graph().nodes.size()); ++i) path_->selectNode(i, false);
    ok = ok && !pathDetails_->toPlainText().isEmpty();
    path_->selectNode(-1, false);
    pathProblems_->setChecked(true);
    ok = ok && path_->hasGraph();
    pathProblems_->setChecked(false);
    radiusView_->setCurrentIndex(1);
    ok = ok && radius_->topLevelItemCount() > 0;
    radiusView_->setCurrentIndex(0);
    for (int f = 0; f < levelFilter_->count(); ++f) levelFilter_->setCurrentIndex(f);
    levelFilter_->setCurrentIndex(0);
    setLanguage(was == Lang::Ru ? 1 : 0);
    std::printf("self-test: %d changes, %d affected, %d files, %s\n", changes_->topLevelItemCount(),
                static_cast<int>(out->result.analysis.impacted.size()), static_cast<int>(out->result.written.size()),
                ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}

int MainWindow::screenshot(const QString& png) {
    resize(1400, 840);
    mainSplit_->setSizes({380, 1020});
    show();
    QApplication::processEvents();
    bool ok = true;
    const QString base = png.endsWith(".png") ? png.left(png.size() - 4) : png;
    const QString names[] = {base + "-path.png", base + "-changes.png", base + "-radius.png", base + "-recalc.png",
                             base + "-report.png"};
    for (int tab = 0; tab < 5; ++tab) {
        tabs_->setCurrentIndex(tab);
        QApplication::processEvents();
        if (tab == 0) {
            // The path of the worst final mart, as a user would click it.
            auto chains = imp::pathChains(path_->graph(), 1);
            ok = path_->toImage(3000).save(base + "-path-full.png") && ok;
            path_->zoomToReadable();
            path_->selectNode(chains.empty() ? -1 : chains[0].back(), false);
            QApplication::processEvents();
        }
        if (tab == 2) {
            diagram_->zoomToFit();
            QApplication::processEvents();
        }
        ok = grab().save(names[tab]) && ok;
    }
    // The history of the repository, in the git mode.
    if (srcKind_->currentIndex() == 1) {
        imp::RunOptions opt;
        opt.repo = us(QDir::fromNativeSeparators(repo_->text().trimmed()));
        opt.lang = language() == Lang::Ru ? "ru" : "en";
        onHistory(runHistoryAnalysis(opt, "HEAD", histMax_->value()));
        if (history_->topLevelItemCount() > 1) history_->setCurrentItem(history_->topLevelItem(1));
        tabs_->setCurrentIndex(5);
        QApplication::processEvents();
        ok = grab().save(base + "-history.png") && ok;
    }
    return ok ? 0 : 1;
}

}  // namespace gui
