#include "MainWindow.h"
#include "LinksDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QTemporaryFile>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>

namespace {

const QList<QPair<QString, QString>> kSteps = {
    {"scan", "Find new files"}, {"covers", "Covers"}, {"details", "Game details"},
    {"upload", "Upload to VikingFile"}, {"linkvault", "LinkVault"}, {"build", "Build site"},
    {"publish", "Publish"}};

QLabel* label(const QString& text, const char* name = nullptr)
{
    auto* l = new QLabel(text);
    if (name)
        l->setObjectName(name);
    return l;
}

QPushButton* button(const QString& text, const char* name = nullptr)
{
    auto* b = new QPushButton(text);
    if (name)
        b->setObjectName(name);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

void repolish(QWidget* w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
}

QString esc(const QString& s) { return s.toHtmlEscaped(); }

}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Backport Archive Uploader %1").arg(UPLOADER_VERSION_LABEL));
    resize(1180, 820);
    setMinimumSize(900, 640);
    setAcceptDrops(true);

    m_runner = new Runner(this);
    connect(m_runner, &Runner::output, this, &MainWindow::log);
    connect(m_runner, &Runner::stepStarted, this, [this](int i, const QString& key, const QString& title) {
        setStepState(key, "run");
        m_stepLabel->setText(m_publishing ? QStringLiteral("Step %1 of %2: %3").arg(i + 1).arg(kSteps.size()).arg(title) : title + "...");
        m_stepDetail->clear();
        m_bar->setRange(0, 0);
    });
    connect(m_runner, &Runner::progress, this, [this](int done, int total, bool part) {
        if (part) {
            m_stepDetail->setText(m_stepDetail->text().section("  ·  part", 0, 0) + QStringLiteral("  ·  part %1 of %2").arg(done).arg(total));
            return;
        }
        m_bar->setRange(0, total);
        m_bar->setValue(done - 1);
    });
    connect(m_runner, &Runner::output, this, [this](const QString& line) {
        int d, t;
        bool part;
        if (Runner::parseProgress(line, &d, &t, &part) && !part)
            m_stepDetail->setText(line.section(']', 1).trimmed());
    });
    connect(m_runner, &Runner::stepFinished, this, [this](int, const QString& key, bool ok) {
        setStepState(key, ok ? "ok" : "fail");
    });
    connect(m_runner, &Runner::finished, this, &MainWindow::onRunnerFinished);

    auto* central = new QWidget;
    auto* v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(buildHeader());
    m_pages = new QStackedWidget;
    m_pages->addWidget(buildUploadPage());
    m_pages->addWidget(buildLibraryPage());
    m_pages->addWidget(buildSettingsPage());
    v->addWidget(m_pages, 1);
    setCentralWidget(central);

    loadSettingsPage();
    if (!ArchiveConfig::isArchiveDir(archiveDir())) {
        showPage(2);
        m_setNote->setText("Choose the archive folder (the one with the tools folder in it), then press Save.");
    } else {
        showPage(0);
        QTimer::singleShot(0, this, [this] { refresh(true); });
    }
}

// ---------------------------------------------------------------- layout

QWidget* MainWindow::buildHeader()
{
    auto* f = new QFrame;
    f->setObjectName("header");
    auto* h = new QHBoxLayout(f);
    h->setContentsMargins(20, 12, 20, 12);
    h->setSpacing(10);
    auto* logo = label("B", "logo");
    logo->setFixedSize(38, 38);
    logo->setAlignment(Qt::AlignCenter);
    h->addWidget(logo);
    h->addWidget(label("Backport", "appTitle"));
    h->addWidget(label("Archive", "appTitle2"));
    h->addSpacing(18);
    const QStringList names = {"Upload", "Library", "Settings"};
    for (int i = 0; i < names.size(); ++i) {
        auto* b = button(names[i], "tab");
        b->setCheckable(true);
        connect(b, &QPushButton::clicked, this, [this, i] { showPage(i); });
        m_tabs << b;
        h->addWidget(b);
    }
    h->addStretch(1);
    m_siteChip = label("Checking...", "chip");
    h->addWidget(m_siteChip);
    m_openSite = button("Open site");
    connect(m_openSite, &QPushButton::clicked, this, [this] {
        if (!m_status.siteUrl.isEmpty())
            QDesktopServices::openUrl(QUrl(m_status.siteUrl));
    });
    h->addWidget(m_openSite);
    return f;
}

QWidget* MainWindow::buildUploadPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(22, 18, 22, 18);
    v->setSpacing(14);

    m_drop = new QFrame;
    m_drop->setObjectName("drop");
    auto* dl = new QHBoxLayout(m_drop);
    dl->setContentsMargins(22, 18, 22, 18);
    dl->setSpacing(16);
    auto* icon = label(QString::fromUtf8("\xE2\x87\xAA"), "dropIcon");  // ⇪
    dl->addWidget(icon);
    auto* dt = new QVBoxLayout;
    dt->setSpacing(3);
    dt->addWidget(label("Drop new backports, DLC folders or test builds here", "dropTitle"));
    auto* hint = label("PS5 files are copied into your archive folders; the name must include the title ID (PPSA12345). "
                       "For a PS4 game, open it on the Library page and drop files there.", "hint");
    hint->setWordWrap(true);
    dt->addWidget(hint);
    dl->addLayout(dt, 1);
    auto* addB = button("Add backports...");
    auto* addD = button("Add DLC folder...");
    auto* addT = button("Add test build...");
    auto* openF = button("Open folder");
    connect(addB, &QPushButton::clicked, this, [this] { pickFiles(DropKind::Backport); });
    connect(addD, &QPushButton::clicked, this, [this] { pickFiles(DropKind::Dlc); });
    connect(addT, &QPushButton::clicked, this, [this] { pickFiles(DropKind::Test); });
    connect(openF, &QPushButton::clicked, this, [this] {
        const QString d = firstDir(DropKind::Backport);
        if (!d.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(d));
    });
    for (auto* b : {addB, addD, addT, openF})
        dl->addWidget(b);
    v->addWidget(m_drop);

    auto* head = new QHBoxLayout;
    head->addWidget(label("WAITING TO GO ONLINE", "section"));
    m_pendingCount = label("", "muted");
    head->addWidget(m_pendingCount);
    head->addStretch(1);
    auto* all = button("Tick all", "link");
    auto* none = button("Untick all", "link");
    auto* again = button("Check again", "link");
    connect(all, &QPushButton::clicked, this, [this] { m_unchecked.clear(); fillPending(); });
    connect(none, &QPushButton::clicked, this, [this] {
        for (const ArchiveGame& g : m_status.games)
            for (const ArchiveItem& i : g.items)
                if (i.state == "new")
                    m_unchecked.insert(i.file);
        fillPending();
    });
    connect(again, &QPushButton::clicked, this, [this] { refresh(true); });
    for (auto* b : {all, none, again})
        head->addWidget(b);
    v->addLayout(head);

    auto* stack = new QStackedWidget;
    m_pending = new QTreeWidget;
    m_pending->setColumnCount(4);
    m_pending->setHeaderLabels({"Game", "Type", "Size", "Status"});
    m_pending->setRootIsDecorated(false);
    m_pending->setIconSize(QSize(46, 46));
    m_pending->setUniformRowHeights(false);
    m_pending->setSelectionMode(QAbstractItemView::NoSelection);
    m_pending->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c = 1; c < 4; ++c)
        m_pending->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    connect(m_pending, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, int col) {
        if (col != 0 || !(it->flags() & Qt::ItemIsUserCheckable))
            return;
        const QString file = it->data(0, Qt::UserRole).toString();
        if (it->checkState(0) == Qt::Checked)
            m_unchecked.remove(file);
        else
            m_unchecked.insert(file);
        updatePublishButton();
    });
    m_pendingEmpty = label("Everything is online. Drop new files above when you have them.", "empty");
    m_pendingEmpty->setAlignment(Qt::AlignCenter);
    stack->addWidget(m_pending);
    stack->addWidget(m_pendingEmpty);
    v->addWidget(stack, 1);

    auto* panel = new QFrame;
    panel->setObjectName("panel");
    auto* pv = new QVBoxLayout(panel);
    pv->setContentsMargins(18, 14, 18, 14);
    pv->setSpacing(10);
    auto* chips = new QHBoxLayout;
    chips->setSpacing(6);
    for (int i = 0; i < kSteps.size(); ++i) {
        auto* c = label(QStringLiteral("%1  %2").arg(i + 1).arg(kSteps[i].second), "stepChip");
        m_stepChips[kSteps[i].first] = c;
        chips->addWidget(c);
        if (i + 1 < kSteps.size()) {
            auto* arrow = label(QString::fromUtf8("\xE2\x80\xBA"), "muted");  // ›
            chips->addWidget(arrow);
        }
    }
    chips->addStretch(1);
    pv->addLayout(chips);
    auto* row = new QHBoxLayout;
    row->setSpacing(12);
    auto* texts = new QVBoxLayout;
    texts->setSpacing(4);
    m_stepLabel = label("Ready.");
    m_stepLabel->setStyleSheet("font-weight: 600;");
    m_stepDetail = label("", "muted");
    m_stepDetail->setMinimumWidth(100);
    m_stepDetail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    texts->addWidget(m_stepLabel);
    texts->addWidget(m_stepDetail);
    m_bar = new QProgressBar;
    m_bar->setTextVisible(false);
    m_bar->setRange(0, 1);
    m_bar->setValue(0);
    texts->addWidget(m_bar);
    row->addLayout(texts, 1);
    m_logBtn = button("Show details");
    m_stopBtn = button("Stop");
    m_stopBtn->setEnabled(false);
    m_publishBtn = button("Upload && publish", "primary");
    connect(m_logBtn, &QPushButton::clicked, this, [this] {
        m_log->setVisible(!m_log->isVisible());
        m_logBtn->setText(m_log->isVisible() ? "Hide details" : "Show details");
    });
    connect(m_stopBtn, &QPushButton::clicked, this, [this] {
        m_stepLabel->setText("Stopping...");
        m_runner->stop();
    });
    connect(m_publishBtn, &QPushButton::clicked, this, &MainWindow::startPublish);
    row->addWidget(m_logBtn);
    row->addWidget(m_stopBtn);
    row->addWidget(m_publishBtn);
    pv->addLayout(row);
    m_log = new QPlainTextEdit;
    m_log->setObjectName("log");
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setMinimumHeight(160);
    m_log->hide();
    pv->addWidget(m_log);
    v->addWidget(panel);
    return page;
}

QWidget* MainWindow::buildLibraryPage()
{
    auto* page = new QWidget;
    auto* h = new QHBoxLayout(page);
    h->setContentsMargins(22, 18, 22, 18);
    h->setSpacing(16);

    auto* left = new QVBoxLayout;
    left->setSpacing(10);
    auto* top = new QHBoxLayout;
    m_search = new QLineEdit;
    m_search->setPlaceholderText("Search title or ID (PPSA, CUSA)...");
    m_search->setClearButtonEnabled(true);
    connect(m_search, &QLineEdit::textChanged, this, [this] { fillLibrary(); });
    top->addWidget(m_search, 1);
    m_ps4Only = new QCheckBox("PS4 only");
    connect(m_ps4Only, &QCheckBox::toggled, this, [this] { fillLibrary(); });
    top->addWidget(m_ps4Only);
    m_libCount = label("", "muted");
    top->addWidget(m_libCount);
    left->addLayout(top);
    m_grid = new QListWidget;
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setIconSize(QSize(128, 128));
    m_grid->setGridSize(QSize(156, 196));
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setMovement(QListView::Static);
    m_grid->setWordWrap(true);
    m_grid->setUniformItemSizes(true);
    m_grid->setSpacing(4);
    connect(m_grid, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* it) {
        if (it)
            showGame(it->data(Qt::UserRole).toString());
    });
    left->addWidget(m_grid, 1);
    h->addLayout(left, 1);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFixedWidth(380);
    m_detail = new QWidget;
    auto* d = new QVBoxLayout(m_detail);
    d->setContentsMargins(4, 0, 8, 0);
    d->setSpacing(10);
    m_dCover = new QLabel;
    m_dCover->setFixedSize(200, 200);
    d->addWidget(m_dCover);
    m_dTitle = label("Pick a game", "appTitle");
    m_dTitle->setWordWrap(true);
    d->addWidget(m_dTitle);
    m_dMeta = label("", "muted");
    m_dMeta->setWordWrap(true);
    d->addWidget(m_dMeta);
    m_dSite = button("Open on the site", "mint");
    m_dSite->hide();
    connect(m_dSite, &QPushButton::clicked, this, [this] {
        if (!m_status.siteUrl.isEmpty() && !m_shownGame.isEmpty())
            QDesktopServices::openUrl(QUrl(m_status.siteUrl + "#" + m_shownGame));
    });
    m_dLinks = button("Add or edit links...", "primary");
    m_dLinks->hide();
    connect(m_dLinks, &QPushButton::clicked, this, [this] { editLinks(); });
    d->addWidget(m_dLinks, 0, Qt::AlignLeft);
    d->addWidget(m_dSite, 0, Qt::AlignLeft);
    m_dFiles = new QLabel;
    m_dFiles->setWordWrap(true);
    m_dFiles->setTextFormat(Qt::RichText);
    m_dFiles->setTextInteractionFlags(Qt::TextBrowserInteraction);
    m_dFiles->setOpenExternalLinks(false);
    connect(m_dFiles, &QLabel::linkActivated, this, [this](const QString& link) {
        if (link.startsWith("copy:")) {
            QApplication::clipboard()->setText(link.mid(5));
            m_dMeta->setText(m_dMeta->text().section(" · Copied", 0, 0) + " · Copied the link");
        } else if (link.startsWith("open:")) {
            QDesktopServices::openUrl(QUrl(link.mid(5)));
        } else if (link.startsWith("file:")) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(link.mid(5)).absolutePath()));
        }
    });
    d->addWidget(m_dFiles);
    d->addStretch(1);
    scroll->setWidget(m_detail);
    h->addWidget(scroll);
    return page;
}

QWidget* MainWindow::buildSettingsPage()
{
    auto* page = new QWidget;
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(22, 18, 22, 18);
    auto* panel = new QFrame;
    panel->setObjectName("panel");
    panel->setMaximumWidth(860);
    auto* v = new QVBoxLayout(panel);
    v->setContentsMargins(24, 20, 24, 20);
    v->setSpacing(12);

    auto pathRow = [this](QLineEdit*& edit, bool file) {
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        edit = new QLineEdit;
        auto* b = button("Browse...");
        QLineEdit* e = edit;
        connect(b, &QPushButton::clicked, this, [this, e, file] {
            const QString p = file ? QFileDialog::getOpenFileName(this, "Choose", e->text(), "Programs (*.exe)")
                                   : QFileDialog::getExistingDirectory(this, "Choose a folder", e->text());
            if (!p.isEmpty())
                e->setText(QDir::toNativeSeparators(p));
        });
        h->addWidget(edit, 1);
        h->addWidget(b);
        return w;
    };

    auto* f1 = new QFormLayout;
    f1->addRow(label("FOLDERS", "section"));
    f1->setLabelAlignment(Qt::AlignRight);
    f1->setHorizontalSpacing(14);
    f1->setVerticalSpacing(8);
    f1->addRow("Archive project", pathRow(m_setArchive, false));
    f1->addRow("Python", pathRow(m_setPython, true));
    f1->addRow("Backports folder", pathRow(m_setBackports, false));
    f1->addRow("DLC folder", pathRow(m_setDlc, false));
    f1->addRow("Testing folder", pathRow(m_setTests, false));
    f1->addItem(new QSpacerItem(0, 10));
    f1->addRow(label("ACCOUNTS", "section"));
    QFormLayout* f2 = f1;
    for (QLineEdit** e : {&m_setPassword, &m_setViking, &m_setLinkvault}) {
        *e = new QLineEdit;
        (*e)->setEchoMode(QLineEdit::Password);
    }
    m_setPassword->setPlaceholderText("8 characters or more");
    m_setViking->setPlaceholderText("VikingFile > your account > user hash");
    m_setLinkvault->setPlaceholderText("LinkVault > API > key (lv_live_...)");
    f2->addRow("Site password", m_setPassword);
    f2->addRow("VikingFile user hash", m_setViking);
    f2->addRow("LinkVault API key", m_setLinkvault);
    auto* show = new QCheckBox("Show");
    connect(show, &QCheckBox::toggled, this, [this](bool on) {
        for (QLineEdit* e : {m_setPassword, m_setViking, m_setLinkvault})
            e->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
    });
    f2->addRow("", show);
    v->addLayout(f1);
    v->addWidget(label("These stay on this PC in private\\config.json and never go to GitHub. A new site password locks "
                       "every device until the new one is entered; press Upload & publish afterwards so the site uses it.",
                       "hint"));
    qobject_cast<QLabel*>(v->itemAt(v->count() - 1)->widget())->setWordWrap(true);

    auto* row = new QHBoxLayout;
    m_setNote = label("", "muted");
    m_setNote->setWordWrap(true);
    row->addWidget(m_setNote, 1);
    auto* save = button("Save", "primary");
    connect(save, &QPushButton::clicked, this, &MainWindow::saveSettings);
    row->addWidget(save);
    v->addSpacing(6);
    v->addLayout(row);
    v->addSpacing(6);
    v->addWidget(label(QStringLiteral("Backport Archive Uploader %1 · runs the tools in the archive project's tools folder.")
                           .arg(UPLOADER_VERSION_LABEL), "hint"));
    outer->addWidget(panel, 0, Qt::AlignTop | Qt::AlignHCenter);
    outer->addStretch(1);
    return page;
}

void MainWindow::showPage(int i)
{
    m_pages->setCurrentIndex(i);
    for (int t = 0; t < m_tabs.size(); ++t)
        m_tabs[t]->setChecked(t == i);
    if (i == 2)
        loadSettingsPage();
}

// ---------------------------------------------------------------- paths

QString MainWindow::archiveDir() const
{
    // A saved folder that is gone (the project moved to another drive) falls back to the usual places.
    const QString d = m_settings.value("archiveDir").toString();
    if (ArchiveConfig::isArchiveDir(d))
        return d;
    const QString usual = ArchiveConfig::defaultArchiveDir();
    return usual.isEmpty() ? d : usual;
}

QString MainWindow::python() const
{
    QString p = m_settings.value("python").toString();
    if (p.isEmpty())
        p = QStandardPaths::findExecutable("python");
    if (p.isEmpty())
        p = QStandardPaths::findExecutable("py");
    return p.isEmpty() ? QStringLiteral("python") : p;
}

QString MainWindow::script(const QString& name) const { return QDir(archiveDir()).filePath("tools/" + name); }

QString MainWindow::firstDir(DropKind k) const
{
    QStringList dirs = k == DropKind::Dlc ? m_status.dlcDirs : k == DropKind::Test ? m_status.testDirs : m_status.backportDirs;
    if (dirs.isEmpty()) {
        const QJsonObject cfg = ArchiveConfig::load(archiveDir());
        const char* key = k == DropKind::Dlc ? "dlc_dirs" : k == DropKind::Test ? "test_dirs" : "backport_dirs";
        for (const QJsonValue& x : cfg.value(key).toArray())
            dirs << x.toString();
    }
    return dirs.isEmpty() ? QString() : dirs.first();
}

// ---------------------------------------------------------------- status

void MainWindow::refresh(bool scanFirst)
{
    if (m_busy || !ArchiveConfig::isArchiveDir(archiveDir()))
        return;
    if (scanFirst) {
        setBusy(true, "Looking for new files...");
        resetSteps();
        m_runner->start({{"scan", "Looking for new files", python(), {"-u", script("scan_backports.py")}}}, archiveDir());
        return;
    }
    loadStatus();
}

void MainWindow::loadStatus(bool quiet)
{
    if (m_statusProc)
        return;
    setBusy(true, quiet ? QString() : QStringLiteral("Reading the archive..."));
    m_statusProc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    m_statusProc->setProcessEnvironment(env);
    m_statusProc->setWorkingDirectory(archiveDir());
    connect(m_statusProc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        const QByteArray out = m_statusProc->readAllStandardOutput();
        const QString err = QString::fromUtf8(m_statusProc->readAllStandardError()).trimmed();
        m_statusProc->deleteLater();
        m_statusProc = nullptr;
        setBusy(false);
        ArchiveStatus s = parseStatus(out);
        if (code != 0 || !s.ok) {
            log(err.isEmpty() ? s.error : err);
            m_stepLabel->setText("Could not read the archive. Press Show details for the reason.");
            m_siteChip->setText("Archive not readable");
            m_siteChip->setProperty("kind", "bad");
            repolish(m_siteChip);
            return;
        }
        m_status = s;
        if (m_stepLabel->text().endsWith("..."))
            m_stepLabel->setText("Ready.");
        applyStatus();
    });
    connect(m_statusProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_statusProc->deleteLater();
        m_statusProc = nullptr;
        setBusy(false);
        m_stepLabel->setText("Python could not be started. Set it on the Settings page.");
    });
    m_statusProc->start(python(), {script("archive_status.py")});
}

void MainWindow::applyStatus()
{
    const int waiting = m_status.count("new") + m_status.count("uploaded") + m_status.count("ready");
    QString kind = "ok", text;
    if (!m_status.passwordSet || !m_status.vikingSet || !m_status.linkvaultSet) {
        kind = "bad";
        text = "Settings incomplete";
    } else if (!m_status.siteReadable) {
        kind = "warn";
        text = "Site list unreadable (password?)";
    } else if (waiting > 0) {
        kind = "warn";
        text = QStringLiteral("%1 file%2 waiting").arg(waiting).arg(waiting == 1 ? "" : "s");
    } else if (m_status.needsPublish()) {
        kind = "warn";
        text = "Changes not published";
    } else {
        text = "Site up to date" + (m_status.built.isEmpty() ? QString() : " · " + m_status.built);
    }
    m_siteChip->setText(text);
    m_siteChip->setProperty("kind", kind);
    repolish(m_siteChip);
    m_openSite->setEnabled(!m_status.siteUrl.isEmpty());
    fillPending();
    fillLibrary();
    if (!m_shownGame.isEmpty())
        showGame(m_shownGame);
}

QPixmap MainWindow::thumb(const QString& path, int size)
{
    const QString key = path + "|" + QString::number(size);
    auto it = m_thumbs.find(key);
    if (it != m_thumbs.end())
        return *it;
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size, size), size * 0.12, size * 0.12);
    p.setClipPath(clip);
    QPixmap src(path);
    if (!path.isEmpty() && !src.isNull()) {
        p.drawPixmap(0, 0, src.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
    } else {
        QLinearGradient g(0, 0, size, size);
        g.setColorAt(0, QColor("#2a2140"));
        g.setColorAt(1, QColor("#3a1c33"));
        p.fillRect(out.rect(), g);
        p.setPen(QColor("#9a94b8"));
        QFont f("Segoe UI", qMax(8, size / 6), QFont::Bold);
        p.setFont(f);
        p.drawText(out.rect(), Qt::AlignCenter, "?");
    }
    p.end();
    m_thumbs.insert(key, out);
    return out;
}

const ArchiveGame* MainWindow::game(const QString& id) const
{
    for (const ArchiveGame& g : m_status.games)
        if (g.id == id)
            return &g;
    return nullptr;
}

void MainWindow::fillPending()
{
    const QSignalBlocker block(m_pending);
    m_pending->clear();
    int rows = 0;
    for (const ArchiveGame& g : m_status.games) {
        for (const ArchiveItem& i : g.items) {
            if (!i.pending())
                continue;
            auto* it = new QTreeWidgetItem;
            QString name = g.title;
            if ((i.kind == "test" || g.ps4()) && !i.label.isEmpty())
                name += " · " + i.label;
            it->setText(0, name + "\n" + i.file);
            it->setToolTip(0, i.localPath.isEmpty() ? i.file : QDir::toNativeSeparators(i.localPath));
            it->setIcon(0, QIcon(thumb(g.thumb, 46)));
            it->setText(1, g.ps4() && i.kind == "test" ? QStringLiteral("PS4 backport tests") : g.ps4() && i.kind == "build" ? QStringLiteral("PS4") : kindText(i.kind, i.tier));
            it->setText(2, humanSize(i.size));
            it->setData(0, Qt::UserRole, i.file);
            QString st = stateText(i.state);
            QColor col("#ffc857");
            if (i.state == "new") {
                it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
                it->setCheckState(0, m_unchecked.contains(i.file) ? Qt::Unchecked : Qt::Checked);
                st = "New: will be uploaded";
                col = QColor("#78f5d0");
            } else if (i.state == "missing") {
                it->setFlags(Qt::ItemIsEnabled);
                st = "File missing: not uploaded";
                col = QColor("#ff8fbf");
            } else {
                it->setFlags(Qt::ItemIsEnabled);
                st = i.state == "uploaded" ? "On VikingFile: vault next" : "In LinkVault: publish next";
            }
            it->setText(3, st);
            it->setForeground(3, col);
            m_pending->addTopLevelItem(it);
            ++rows;
        }
    }
    auto* stack = qobject_cast<QStackedWidget*>(m_pending->parentWidget());
    if (stack)
        stack->setCurrentIndex(rows ? 0 : 1);
    m_pendingCount->setText(rows ? QStringLiteral("·  %1 file%2").arg(rows).arg(rows == 1 ? "" : "s") : QString());
    updatePublishButton();
}

void MainWindow::updatePublishButton()
{
    int upload = 0;
    for (const ArchiveGame& g : m_status.games)
        for (const ArchiveItem& i : g.items)
            if (i.state == "new" && !m_unchecked.contains(i.file))
                ++upload;
    const int other = m_status.count("uploaded") + m_status.count("ready");
    if (upload + other > 0)
        m_publishBtn->setText(QStringLiteral("Upload && publish (%1)").arg(upload + other));
    else
        m_publishBtn->setText(m_status.needsPublish() ? "Publish" : "Check && publish");
    m_publishBtn->setEnabled(!m_busy);
}

void MainWindow::fillLibrary()
{
    const QString q = m_search->text().trimmed();
    const QString keep = m_shownGame;
    const QSignalBlocker block(m_grid);
    m_grid->clear();
    int n = 0;
    for (const ArchiveGame& g : m_status.games) {
        if (m_ps4Only->isChecked() && !g.ps4())
            continue;
        if (!q.isEmpty() && !g.title.contains(q, Qt::CaseInsensitive) && !g.id.contains(q, Qt::CaseInsensitive))
            continue;
        auto* it = new QListWidgetItem(QIcon(thumb(g.thumb, 128)), g.title);
        it->setData(Qt::UserRole, g.id);
        it->setToolTip(g.title + "\n" + g.id);
        it->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        m_grid->addItem(it);
        if (g.id == keep)
            m_grid->setCurrentItem(it);
        ++n;
    }
    m_libCount->setText(QStringLiteral("%1 game%2").arg(n).arg(n == 1 ? "" : "s"));
}

void MainWindow::showGame(const QString& id)
{
    const ArchiveGame* g = game(id);
    if (!g)
        return;
    m_shownGame = id;
    m_dCover->setPixmap(thumb(g->thumb, 200));
    m_dTitle->setText(g->title);
    qint64 total = 0;
    for (const ArchiveItem& i : g->items)
        total += i.size;
    const int files = int(std::count_if(g->items.begin(), g->items.end(), [](const ArchiveItem& i) { return i.state != "listing"; }));
    QStringList meta = {g->id};
    if (!g->region.isEmpty())
        meta << g->region;
    meta << QStringLiteral("%1 file%2").arg(files).arg(files == 1 ? "" : "s") << humanSize(total);
    if (!g->group.isEmpty())
        meta << "shown with " + g->group + " on the site";
    m_dMeta->setText(meta.join(" · "));
    m_dSite->setVisible(!m_status.siteUrl.isEmpty());
    m_dLinks->setVisible(g->ps4());
    QString html;
    for (const ArchiveItem& i : g->items) {
        QString head = kindText(i.kind, i.tier);
        if (i.kind == "test" && !i.label.isEmpty())
            head += " · " + i.label;
        if (g->ps4())
            head = (i.label.isEmpty() ? QStringLiteral("Backport") : i.label) + (i.kind == "test" ? " · PS4 backport tests" : " · PS4");
        if (i.state == "listing") {
            html += QStringLiteral("<div style='margin-bottom:14px'><b>%1</b> &nbsp;<span style='color:#9a94b8'>No link yet</span></div>").arg(esc(head));
            continue;
        }
        const QString col = i.state == "published" ? "#78f5d0" : i.state == "missing" ? "#ff8fbf" : i.state == "hidden" ? "#9a94b8" : "#ffc857";
        html += QStringLiteral("<div style='margin-bottom:14px'><b>%1</b> &nbsp;<span style='color:%2'>%3</span><br>"
                               "<span style='color:#9a94b8'>%4 · %5%6</span><br><span style='color:#6f6a8a; font-size:8.5pt'>%7</span><br>")
                    .arg(esc(head), col, esc(stateText(i.state)), esc(i.version.isEmpty() ? "-" : "v" + i.version),
                         esc(humanSize(i.size)), i.added.isEmpty() ? QString() : esc(" · added " + i.added), esc(i.file));
        QStringList links;
        if (!i.vault.isEmpty())
            links << QStringLiteral("<a href='open:%1' style='color:#78f5d0'>Open LinkVault</a>").arg(esc(i.vault))
                  << QStringLiteral("<a href='copy:%1' style='color:#8fd9ff'>Copy link</a>").arg(esc(i.vault));
        if (i.onDisk)
            links << QStringLiteral("<a href='file:%1' style='color:#8fd9ff'>Show file</a>").arg(esc(i.localPath));
        html += links.join(" &nbsp;·&nbsp; ") + "</div>";
    }
    m_dFiles->setText(html);
}

bool MainWindow::ps4GameOpen() const
{
    const ArchiveGame* g = game(m_shownGame);
    return m_pages->currentIndex() == 1 && g && g->ps4();
}

void MainWindow::editLinks(const QStringList& dropped)
{
    const ArchiveGame* g = game(m_shownGame);
    if (!g || !g->ps4())
        return;
    if (m_busy) {
        QMessageBox::information(this, "Busy", "Wait until the current job is finished, then edit the links.");
        return;
    }
    LinksDialog dlg(*g, python(), script("ps4_entry.py"), this);
    if (!dropped.isEmpty())
        QTimer::singleShot(0, &dlg, [&dlg, dropped] { dlg.addDropped(dropped); });
    dlg.exec();
    if (!dlg.changed() && !dlg.stopped())
        return;
    showPage(0);
    m_stepLabel->setText(dlg.stopped() ? "Stopped. The last change may not be saved: check the game's links on the Library page."
                                       : "Links saved. Press Upload & publish to put them on the site.");
    loadStatus(true);
}

void MainWindow::saveShots(const QString& dir)
{
    // Wait until the start-up check and status read are done, then grab each page.
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, dir, timer] {
        if (m_busy || m_statusProc || m_status.games.isEmpty())
            return;
        timer->stop();
        QDir().mkpath(dir);
        showPage(0);
        QTimer::singleShot(300, this, [this, dir] {
            grab().save(QDir(dir).filePath("1-upload.png"));
            showPage(1);
            if (m_grid->count() > 3)
                m_grid->setCurrentRow(3);
            // UPLOADER_SHOTS_GAME=CUSA12345: show that game and its links window too.
            const QString id = qEnvironmentVariable("UPLOADER_SHOTS_GAME");
            LinksDialog* dlg = nullptr;
            if (const ArchiveGame* g = game(id)) {
                m_ps4Only->setChecked(g->ps4());
                showGame(id);
                fillLibrary();
                dlg = new LinksDialog(*g, python(), script("ps4_entry.py"), this);
                dlg->show();
            }
            QTimer::singleShot(dlg ? 2500 : 600, this, [this, dir, dlg] {
                if (dlg) {
                    dlg->grab().save(QDir(dir).filePath("2b-links.png"));
                    dlg->hide();
                }
                grab().save(QDir(dir).filePath("2-library.png"));
                showPage(2);
                QTimer::singleShot(300, this, [this, dir] {
                    grab().save(QDir(dir).filePath("3-settings.png"));
                    if (m_log->isHidden())
                        m_logBtn->click();
                    showPage(0);
                    QTimer::singleShot(300, this, [this, dir] {
                        grab().save(QDir(dir).filePath("4-upload-log.png"));
                        if (qEnvironmentVariable("UPLOADER_SHOTS_PUBLISH") != "1") {
                            QApplication::quit();
                            return;
                        }
                        // Press the big button, then picture the result once everything has settled.
                        connect(m_runner, &Runner::finished, this, [this, dir] {
                            auto* wait = new QTimer(this);
                            connect(wait, &QTimer::timeout, this, [this, dir, wait] {
                                if (m_busy || m_statusProc)
                                    return;
                                wait->stop();
                                grab().save(QDir(dir).filePath("5-after-publish.png"));
                                QFile f(QDir(dir).filePath("5-log.txt"));
                                if (f.open(QIODevice::WriteOnly))
                                    f.write(m_log->toPlainText().toUtf8());
                                QApplication::quit();
                            });
                            wait->start(300);
                        });
                        startPublish();
                        QTimer::singleShot(2500, this, [this, dir] { grab().save(QDir(dir).filePath("4b-running.png")); });
                    });
                });
            });
        });
    });
    timer->start(500);
}

// ---------------------------------------------------------------- adding files

void MainWindow::addPathsLater(const QStringList& paths)
{
    QTimer::singleShot(300, this, [this, paths] {
        showPage(0);
        addPaths(paths);
    });
}

void MainWindow::pickFiles(DropKind kind)
{
    QStringList paths;
    if (kind == DropKind::Dlc) {
        const QString d = QFileDialog::getExistingDirectory(this, "Choose a DLC folder, e.g. The Chant (PPSA03618 01.005.000)");
        if (!d.isEmpty())
            paths << d;
    } else {
        paths = QFileDialog::getOpenFileNames(this, kind == DropKind::Test ? "Choose test build ZIPs" : "Choose backport ZIPs",
                                              QString(), "ZIP files (*.zip)");
    }
    if (!paths.isEmpty())
        addPaths(paths, kind);
}

void MainWindow::addPaths(const QStringList& paths, DropKind forced)
{
    if (m_busy) {
        QMessageBox::information(this, "Busy", "Wait until the current job is finished, then add the files again.");
        return;
    }
    QList<QPair<QString, QString>> jobs;  // source, destination folder
    QStringList skipped;
    QMap<QString, QStringList> ps4;  // files for the links window of these PS4 games
    for (const QString& p : paths) {
        const QString name = QFileInfo(p).fileName();
        if (!hasTitleId(p)) {
            const QString cusa = ps4Id(p);
            if (!cusa.isEmpty() && game(cusa))
                ps4[cusa] << QDir::toNativeSeparators(p);
            else
                skipped << name + (cusa.isEmpty() ? " (no PPSA or CUSA title ID in the name; for a PS4 file, open its game on the Library page and drop it there)"
                                                  : " (" + cusa + " has no listing yet)");
            continue;
        }
        DropKind k = forced != DropKind::Unknown ? forced : guessKind(p);
        if (k == DropKind::Unknown) {
            QMessageBox box(this);
            box.setWindowTitle("What is this?");
            box.setText(QStringLiteral("<b>%1</b><br><br>Is this a backport, a DLC pack or a test build?").arg(esc(name)));
            auto* b = box.addButton("Backport", QMessageBox::AcceptRole);
            auto* d = box.addButton("DLC pack", QMessageBox::AcceptRole);
            auto* t = box.addButton("Test build", QMessageBox::AcceptRole);
            box.addButton("Skip", QMessageBox::RejectRole);
            box.exec();
            k = box.clickedButton() == b ? DropKind::Backport : box.clickedButton() == d ? DropKind::Dlc
              : box.clickedButton() == t ? DropKind::Test : DropKind::Unknown;
            if (k == DropKind::Unknown) {
                skipped << name + " (skipped)";
                continue;
            }
        }
        if (k == DropKind::Backport && QFileInfo(p).isDir()) {
            skipped << name + " (a backport must be a ZIP file)";
            continue;
        }
        const QString dest = firstDir(k);
        if (dest.isEmpty()) {
            skipped << name + " (no " + dropKindName(k) + " folder set in Settings)";
            continue;
        }
        jobs.append({p, dest});
    }
    if (!skipped.isEmpty())
        QMessageBox::warning(this, "Some files were not added", skipped.join("\n"));
    for (auto it = ps4.cbegin(); it != ps4.cend(); ++it) {
        showGame(it.key());
        editLinks(it.value());
        while (m_statusProc)  // the list is read again before the next game or the copying below
            QApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }
    if (jobs.isEmpty())
        return;

    setBusy(true, QStringLiteral("Copying %1 item%2 into the archive folders...").arg(jobs.size()).arg(jobs.size() == 1 ? "" : "s"));
    for (const auto& j : jobs)
        log(QStringLiteral("Copy %1 -> %2").arg(QDir::toNativeSeparators(j.first), QDir::toNativeSeparators(j.second)));
    auto* watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher] {
        const QStringList errors = watcher->result();
        watcher->deleteLater();
        setBusy(false);
        if (!errors.isEmpty())
            QMessageBox::warning(this, "Copy problem", errors.join("\n"));
        refresh(true);
    });
    watcher->setFuture(QtConcurrent::run([jobs] {
        QStringList errors;
        for (const auto& j : jobs) {
            QString err;
            if (copyInto(j.first, j.second, &err).isEmpty())
                errors << err;
        }
        return errors;
    }));
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls() && !m_busy) {
        e->acceptProposedAction();
        m_drop->setProperty("hot", true);
        repolish(m_drop);
        if (!ps4GameOpen())
            showPage(0);
    }
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent*)
{
    m_drop->setProperty("hot", false);
    repolish(m_drop);
}

void MainWindow::dropEvent(QDropEvent* e)
{
    m_drop->setProperty("hot", false);
    repolish(m_drop);
    QStringList paths;
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    e->acceptProposedAction();
    if (!paths.isEmpty())
        QTimer::singleShot(0, this, [this, paths] {
            QStringList mine, others;
            for (const QString& p : paths)
                (ps4GameOpen() && belongsTo(p, m_shownGame) ? mine : others) << p;
            if (!mine.isEmpty())
                editLinks(mine);
            while (m_statusProc && !others.isEmpty())  // the list is read again first
                QApplication::processEvents(QEventLoop::WaitForMoreEvents);
            if (!others.isEmpty()) {
                showPage(0);
                addPaths(others);
            }
        });
}

// ---------------------------------------------------------------- the big button

void MainWindow::startPublish()
{
    if (m_busy)
        return;
    if (!m_status.passwordSet || !m_status.vikingSet || !m_status.linkvaultSet) {
        QMessageBox::information(this, "Settings needed",
                                 "Fill in the site password, VikingFile user hash and LinkVault API key on the Settings page first.");
        showPage(2);
        return;
    }
    QStringList selected, titles;
    for (const ArchiveGame& g : m_status.games)
        for (const ArchiveItem& i : g.items)
            if ((i.state == "new" && !m_unchecked.contains(i.file)) || i.state == "uploaded" || i.state == "ready") {
                if (i.state == "new")
                    selected << i.file;
                if (!titles.contains(g.title))
                    titles << g.title;
            }
    // The upload step only takes the ticked files.
    QTemporaryFile tmp(QDir::temp().filePath("backport-upload-XXXXXX.txt"));
    tmp.setAutoRemove(false);
    if (!tmp.open()) {
        QMessageBox::warning(this, "Problem", "Could not write a temporary file.");
        return;
    }
    tmp.write(selected.join('\n').toUtf8());
    tmp.close();
    m_onlyFile = tmp.fileName();

    QString message = titles.isEmpty() ? QString() : "Add " + titles.mid(0, 4).join(", ");
    if (titles.size() > 4)
        message += QStringLiteral(" and %1 more").arg(titles.size() - 4);
    const QString py = python();
    QList<Step> steps = {
        {"scan", "Find new files", py, {"-u", script("scan_backports.py")}},
        {"covers", "Covers", py, {"-u", script("fetch_covers.py")}, true},
        {"details", "Game details", py, {"-u", script("fetch_details.py")}, true},
        {"upload", "Upload to VikingFile", py, {"-u", script("upload_viking.py"), "--only", m_onlyFile}},
        {"linkvault", "LinkVault", py, {"-u", script("linkvault_sync.py")}},
        {"build", "Build site", py, {"-u", script("build_site.py")}},
        {"publish", "Publish", py, {"-u", script("publish_site.py"), "--message", message}},
    };
    m_published = selected.size() + m_status.count("uploaded") + m_status.count("ready");
    m_publishing = true;
    resetSteps();
    m_log->clear();
    log(QStringLiteral("Uploading %1 ticked file%2.").arg(selected.size()).arg(selected.size() == 1 ? "" : "s"));
    setBusy(true, "Starting...");
    m_stopBtn->setEnabled(true);
    m_runner->start(steps, archiveDir());
}

void MainWindow::onRunnerFinished(bool ok, bool stopped)
{
    const bool wasPublishing = m_publishing;
    m_publishing = false;
    m_stopBtn->setEnabled(false);
    if (!m_onlyFile.isEmpty()) {
        QFile::remove(m_onlyFile);
        m_onlyFile.clear();
    }
    setBusy(false);
    m_bar->setRange(0, 1);
    m_bar->setValue(ok && wasPublishing ? 1 : 0);
    if (wasPublishing) {
        if (stopped) {
            m_stepLabel->setText("Stopped. Press Upload & publish again to carry on where it stopped.");
        } else if (ok) {
            m_stepLabel->setText("Done. Everything ticked is online.");
            m_stepDetail->setText(m_status.siteUrl);
        } else {
            m_stepLabel->setText("Something went wrong. The details below say what; press Upload & publish to try again.");
            if (!m_log->isVisible())
                m_logBtn->click();
        }
    } else {
        m_stepLabel->setText(ok ? "Ready." : "Could not look for new files. Press Show details for the reason.");
        m_stepDetail->clear();
    }
    loadStatus(true);
}

void MainWindow::setBusy(bool busy, const QString& what)
{
    m_busy = busy;
    if (busy && !what.isEmpty() && !m_publishing) {
        m_stepLabel->setText(what);
        m_bar->setRange(0, 0);
    }
    if (!busy && !m_runner->running() && !m_statusProc) {
        m_bar->setRange(0, 1);
    }
    m_publishBtn->setEnabled(!busy);
    m_drop->setEnabled(!busy);
}

void MainWindow::resetSteps()
{
    for (auto* c : m_stepChips) {
        c->setProperty("st", "");
        repolish(c);
    }
}

void MainWindow::setStepState(const QString& key, const QString& st)
{
    if (!m_publishing && key == "scan" && st != "fail")
        return;  // the quick check at start-up does not light up the steps
    if (auto* c = m_stepChips.value(key)) {
        c->setProperty("st", st);
        repolish(c);
    }
}

void MainWindow::log(const QString& line)
{
    m_log->appendPlainText(line);
}

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (m_runner->running()) {
        const auto r = QMessageBox::question(this, "Still working",
                                             "An upload is still running. Stop it and close? It carries on where it stopped next time.");
        if (r != QMessageBox::Yes) {
            e->ignore();
            return;
        }
        m_runner->stop();
    }
    e->accept();
}

// ---------------------------------------------------------------- settings

void MainWindow::loadSettingsPage()
{
    m_setArchive->setText(QDir::toNativeSeparators(archiveDir()));
    m_setPython->setText(QDir::toNativeSeparators(python()));
    QString err;
    const QJsonObject cfg = ArchiveConfig::isArchiveDir(archiveDir()) ? ArchiveConfig::load(archiveDir(), &err) : QJsonObject();
    auto first = [&](const char* key) {
        const QJsonArray a = cfg.value(key).toArray();
        return a.isEmpty() ? QString() : QDir::toNativeSeparators(a.first().toString());
    };
    auto orStatus = [](const QString& v, const QStringList& dirs) {
        return !v.isEmpty() || dirs.isEmpty() ? v : QDir::toNativeSeparators(dirs.first());
    };
    m_setBackports->setText(orStatus(first("backport_dirs"), m_status.backportDirs));
    m_setDlc->setText(orStatus(first("dlc_dirs"), m_status.dlcDirs));
    m_setTests->setText(orStatus(first("test_dirs"), m_status.testDirs));
    m_setPassword->setText(cfg.value("site_password").toString());
    m_setViking->setText(cfg.value("viking_user_hash").toString());
    m_setLinkvault->setText(cfg.value("linkvault_api_key").toString());
    m_setNote->setText(err);
}

void MainWindow::saveSettings()
{
    const QString dir = QDir::fromNativeSeparators(m_setArchive->text().trimmed());
    if (!ArchiveConfig::isArchiveDir(dir)) {
        m_setNote->setText("That folder has no tools\\build_site.py. Choose the archive project folder.");
        return;
    }
    const QString pw = m_setPassword->text();
    if (!pw.isEmpty() && pw.size() < 8) {
        m_setNote->setText("The site password needs 8 characters or more.");
        return;
    }
    m_settings.setValue("archiveDir", dir);
    m_settings.setValue("python", m_setPython->text().trimmed());
    QJsonObject cfg = ArchiveConfig::load(dir);
    const bool pwChanged = cfg.value("site_password").toString() != pw;
    auto setFirst = [&](const char* key, const QString& value) {
        QJsonArray a = cfg.value(key).toArray();
        const QString v = value.trimmed();
        if (v.isEmpty())
            return;
        if (a.isEmpty())
            a.append(v);
        else
            a[0] = v;
        cfg[key] = a;
    };
    setFirst("backport_dirs", m_setBackports->text());
    setFirst("dlc_dirs", m_setDlc->text());
    setFirst("test_dirs", m_setTests->text());
    cfg["site_password"] = pw;
    cfg["viking_user_hash"] = m_setViking->text().trimmed();
    cfg["linkvault_api_key"] = m_setLinkvault->text().trimmed();
    QString err;
    if (!ArchiveConfig::save(dir, cfg, &err)) {
        m_setNote->setText("Could not save: " + err);
        return;
    }
    m_setNote->setText(pwChanged && !pw.isEmpty() ? "Saved. Press Upload & publish so the site uses the new password."
                                                  : "Saved.");
    refresh(true);
}
