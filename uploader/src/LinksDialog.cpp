#include "LinksDialog.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {
constexpr int IndexRole = Qt::UserRole;
const QStringList TabKeys = {"tests", "ps4"}, TabNames = {"PS4 backport tests", "PS4"};
const QString UntestedHint = QStringLiteral("Leave the firmware empty if nobody has tested it. The site then says Released, not Confirmed.");
const QString OriginalHint = QStringLiteral("shows its version and a Send test result button, without a download. Full base game and update packages "
                                            "are not accepted, because everyone with the site password could download them.");

QLabel* text(const QString& s, const char* name)
{
    auto* l = new QLabel(s);
    l->setObjectName(name);
    l->setWordWrap(true);
    return l;
}

QComboBox* consoles()
{
    auto* c = new QComboBox;
    c->addItems({"PS4", "PS4 Pro", "PS5"});
    return c;
}

QLineEdit* firmware()
{
    auto* e = new QLineEdit;
    e->setPlaceholderText("Firmware, for example 5.05");
    e->setMaxLength(5);
    e->setValidator(new QRegularExpressionValidator(QRegularExpression("\\d{1,2}\\.\\d{2}"), e));
    return e;
}
}  // namespace

LinksDialog::LinksDialog(const ArchiveGame& game, const QString& python, const QString& script, QWidget* parent)
    : QDialog(parent), m_id(game.id), m_python(python), m_script(script)
{
    setWindowTitle(QStringLiteral("Links for %1 (%2)").arg(game.title, game.id));
    resize(780, 600);
    setAcceptDrops(true);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(12);
    v->addWidget(text(game.title, "appTitle"));

    auto* top = new QHBoxLayout;
    top->setSpacing(6);
    m_tabs = new QButtonGroup(this);
    for (int i = 0; i < TabNames.size(); ++i) {
        auto* b = new QPushButton(TabNames[i]);
        b->setObjectName("tab");
        b->setCheckable(true);
        b->setAutoDefault(false);
        m_tabs->addButton(b, i);
        top->addWidget(b);
    }
    m_tabs->button(0)->setChecked(true);
    top->addStretch(1);
    v->addLayout(top);
    v->addWidget(text("Tick a row to enable it. This tab of the site shows only the ticked rows.", "hint"));

    m_list = new QTreeWidget;
    m_list->setColumnCount(4);
    m_list->setHeaderLabels({"Enable on the site", "Link or file", "Size", "Works on"});
    m_list->setRootIsDecorated(false);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    v->addWidget(m_list, 1);
    auto* edit = new QHBoxLayout;
    m_move = new QPushButton;
    m_move->setObjectName("moveLink");
    m_rename = new QPushButton("Rename...");
    m_remove = new QPushButton("Remove link");
    edit->addWidget(m_move);
    edit->addWidget(m_rename);
    edit->addWidget(m_remove);
    edit->addStretch(1);
    v->addLayout(edit);

    v->addWidget(text("ADD A LINK", "section"));
    auto* g = new QGridLayout;
    g->setHorizontalSpacing(10);
    g->setVerticalSpacing(8);
    m_name = new QComboBox;
    m_name->setEditable(true);
    m_name->setInsertPolicy(QComboBox::NoInsert);
    m_name->setCompleter(nullptr);  // "Back" is a name of its own, not the start of "Backport"
    m_name->addItems({"Backport", "Update and backport"});
    m_name->setCurrentIndex(-1);
    m_name->lineEdit()->setPlaceholderText("Pick a row, or type any other name, for example DLC test");
    m_name->lineEdit()->setMaxLength(60);
    m_name->lineEdit()->setObjectName("linkName");
    m_what = new QLineEdit;
    m_what->setPlaceholderText("Paste a VikingFile link, or drop a file on this window");
    m_what->setObjectName("linkWhat");
    m_console = consoles();
    m_fw = firmware();
    m_fw->setObjectName("linkFw");
    m_name->setAcceptDrops(false);
    for (QLineEdit* e : {m_name->lineEdit(), m_what, m_fw})
        e->setAcceptDrops(false);  // the window takes the drop, or the box would get "file:///..."
    m_browse = new QPushButton("Choose file...");
    m_add = new QPushButton("Add");
    m_add->setObjectName("mint");
    g->addWidget(new QLabel("Name"), 0, 0);
    g->addWidget(m_name, 0, 1, 1, 2);
    g->addWidget(new QLabel("Link or file"), 1, 0);
    g->addWidget(m_what, 1, 1);
    g->addWidget(m_browse, 1, 2);
    m_works = new QWidget;
    auto* works = new QHBoxLayout(m_works);
    works->setContentsMargins(0, 0, 0, 0);
    works->setSpacing(10);
    works->addWidget(new QLabel("Works on"));
    works->addWidget(m_console);
    works->addWidget(m_fw, 1);
    m_works->setToolTip(UntestedHint);
    g->addWidget(m_works, 2, 1, 1, 2);
    g->setColumnStretch(1, 1);
    v->addLayout(g);

    m_note = text("Nothing goes online until you press Upload & publish.", "linkNote");
    m_note->setTextFormat(Qt::PlainText);
    v->addWidget(m_note);
    auto* bottom = new QHBoxLayout;
    bottom->addStretch(1);
    bottom->addWidget(m_add);
    m_done = new QPushButton("Done");
    bottom->addWidget(m_done);
    v->addLayout(bottom);
    for (QPushButton* b : {m_browse, m_move, m_rename, m_remove, m_done})
        b->setAutoDefault(false);
    m_add->setDefault(true);

    connect(m_tabs, &QButtonGroup::idClicked, this, [this] {
        m_fw->clear();
        showTab();
        suggestName();
        updateButtons();
        say(tab() == "ps4" ? UntestedHint : QString("Links here wait for a test. Move one to PS4 when it works."), "");
    });
    connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, int column) {
        if (column == 0)
            ticked(it);
    });
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, [this] {
        const GameRow* r = selected();
        if (r && r->kind != "link")
            say(r->name + " " + OriginalHint, "");
        updateButtons();
    });
    // Clicking a row that waits for its link picks it for the box below. Clicking a tick box only ticks:
    // with a file already chosen, it must not send that file to another row.
    connect(m_list, &QTreeWidget::itemPressed, this, [this] { m_justTicked = false; });
    connect(m_list, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) {
        const GameRow& r = m_rows[it->data(0, IndexRole).toInt()];
        if (!std::exchange(m_justTicked, false) && r.kind == "link" && !r.linked)
            suggestName(r.name, true);
    });
    connect(m_name, &QComboBox::editTextChanged, this, &LinksDialog::updateButtons);
    connect(m_what, &QLineEdit::textChanged, this, &LinksDialog::updateButtons);
    connect(m_fw, &QLineEdit::textChanged, this, &LinksDialog::updateButtons);
    connect(m_move, &QPushButton::clicked, this, &LinksDialog::moveSelected);
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getOpenFileName(this, "Choose the file to upload");
        if (!p.isEmpty())
            m_what->setText(QDir::toNativeSeparators(p));
    });
    connect(m_add, &QPushButton::clicked, this, &LinksDialog::attach);
    // "--" ends the options, so a name may start with a dash.
    connect(m_rename, &QPushButton::clicked, this, [this] {
        const QString file = selected()->file, old = selected()->name;
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Rename link", "New name", QLineEdit::Normal, old, &ok).trimmed();
        if (ok && !name.isEmpty() && name != old)
            run({"rename", "--tab", tab(), "--", m_id, file, name}, Job::Change);
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        const QString file = selected()->file, name = selected()->name;
        if (QMessageBox::question(this, "Remove link", QStringLiteral("Take the link off \"%1\"?\n\nIts test results go too. The file itself is not deleted.").arg(name))
            == QMessageBox::Yes)
            run({"remove", "--tab", tab(), "--", m_id, file}, Job::Change);
    });
    connect(m_done, &QPushButton::clicked, this, &LinksDialog::reject);
    updateButtons();
    run({"links", "--", m_id}, Job::Read);
}

QString LinksDialog::tab() const { return TabKeys[m_tabs->checkedId()]; }

const GameRow* LinksDialog::row(const QString& name) const
{
    for (const GameRow& r : m_rows)
        if (r.tab == tab() && r.name.compare(name, Qt::CaseInsensitive) == 0)
            return &r;
    return nullptr;
}

const GameRow* LinksDialog::selected() const
{
    const auto sel = m_list->selectedItems();
    return sel.isEmpty() ? nullptr : &m_rows[sel.first()->data(0, IndexRole).toInt()];
}

QStringList LinksDialog::testedArgs(const QLineEdit* fw, const QComboBox* console)
{
    const QString v = fw->text().trimmed();
    return v.isEmpty() ? QStringList{} : QStringList{"--fw", v, "--console", console->currentText()};
}

void LinksDialog::attach()
{
    const QString name = m_name->currentText().simplified();
    QStringList args = {"link", "--tab", tab()};
    if (tab() == "ps4")
        args << testedArgs(m_fw, m_console);
    if (const GameRow* r = row(name); r && r->linked) {
        if (QMessageBox::question(this, "Replace link",
                                  QStringLiteral("\"%1\" already has a link:\n%2\n\nReplace it? Its test results go too.").arg(r->name, r->file))
            != QMessageBox::Yes)
            return;
        args << "--replace";
    }
    run(args + QStringList{"--", m_id, name, m_what->text().trimmed()}, Job::Attach);
}

// To PS4: asks what it works on. Back to the tests: only a check, for a link that was moved by mistake.
void LinksDialog::moveSelected()
{
    const QString file = selected()->file, name = selected()->name;
    if (tab() == "ps4") {
        if (QMessageBox::question(this, "Move link",
                                  QStringLiteral("Move \"%1\" back to PS4 backport tests?\n\nIts \"works\" reports are taken off.").arg(name))
            == QMessageBox::Yes)
            run({"move", "--to", "tests", "--", m_id, file}, Job::Change);
        return;
    }
    QDialog d(this);
    d.setWindowTitle("Move to PS4");
    d.setMinimumWidth(440);
    auto* v = new QVBoxLayout(&d);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(12);
    v->addWidget(text(QStringLiteral("What does \"%1\" work on?").arg(name), "section"));
    auto* line = new QHBoxLayout;
    QComboBox* console = consoles();
    QLineEdit* fw = firmware();
    line->addWidget(console);
    line->addWidget(fw, 1);
    v->addLayout(line);
    v->addWidget(text(UntestedHint, "hint"));
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton* ok = box->button(QDialogButtonBox::Ok);
    ok->setText("Move to PS4");
    v->addWidget(box);
    connect(fw, &QLineEdit::textChanged, &d, [=] { ok->setEnabled(fw->text().isEmpty() || fw->hasAcceptableInput()); });
    connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    fw->setFocus();
    if (d.exec() == QDialog::Accepted)
        run(QStringList{"move", "--to", "ps4"} + testedArgs(fw, console) + QStringList{"--", m_id, file}, Job::Change);
}

// Each tick is saved at once. The boxes stay usable meanwhile: later ticks wait in m_ticks.
void LinksDialog::ticked(QTreeWidgetItem* it)
{
    GameRow& r = m_rows[it->data(0, IndexRole).toInt()];
    r.shown = it->checkState(0) == Qt::Checked;
    QStringList args = {"tick", "--tab", r.tab};
    if (!r.shown)
        args << "--off";
    args << "--" << m_id << (r.file.isEmpty() ? r.name : r.file);
    m_justTicked = true;
    if (r.kind == "link" && !r.linked) {
        if (!r.shown)
            r.file.clear();  // the empty row is gone; ticked again it is a new one
        if (r.shown || r.name == m_name->currentText().trimmed())
            suggestName(r.shown ? r.name : QString());
    }
    if (m_proc)
        m_ticks << args;
    else
        run(args, Job::Tick);
}

// Fills in the name of a row that waits for its link. A name of the user's own stays, and once a file or link
// is in the box only a click or a drop on another row (picked) changes where it goes.
void LinksDialog::suggestName(const QString& name, bool picked)
{
    const QString now = m_name->currentText().trimmed();
    if (!now.isEmpty() && ((!picked && !m_what->text().trimmed().isEmpty()) || (now != m_suggested && !row(now))))
        return;
    m_suggested = name;
    for (const GameRow& r : m_rows)
        if (m_suggested.isEmpty() && r.tab == tab() && r.kind == "link" && r.shown && !r.linked)
            m_suggested = r.name;
    m_name->setEditText(m_suggested);
}

void LinksDialog::updateButtons()
{
    const bool idle = !m_proc, ticking = m_proc && m_job == Job::Tick;
    const bool ps4 = tab() == "ps4";
    m_works->setVisible(ps4);
    m_list->setColumnHidden(3, !ps4);
    m_add->setEnabled(idle && !m_name->currentText().trimmed().isEmpty() && !m_what->text().trimmed().isEmpty()
                      && (!ps4 || m_fw->text().isEmpty() || m_fw->hasAcceptableInput()));
    const GameRow* r = selected();
    m_move->setText(ps4 ? "Move to PS4 backport tests" : "Move to PS4...");
    for (QPushButton* b : {m_move, m_rename, m_remove})
        b->setEnabled(idle && r && r->linked);
    m_done->setEnabled(idle || ticking);
    // Nothing typed while a link is being added, or it would be cleared with the finished one.
    for (QWidget* w : {static_cast<QWidget*>(m_list), static_cast<QWidget*>(m_name), static_cast<QWidget*>(m_what),
                       static_cast<QWidget*>(m_browse), m_works})
        w->setEnabled(idle || ticking);
    for (QAbstractButton* b : m_tabs->buttons())
        b->setEnabled(idle || ticking);
}

void LinksDialog::say(const QString& s, const char* kind)
{
    m_note->setText(s);
    m_note->setStyleSheet(qstrcmp(kind, "bad") == 0 ? "color: #ff8fbf;" : qstrcmp(kind, "ok") == 0 ? "color: #78f5d0;" : "");
}

void LinksDialog::showTab(const QString& keep)
{
    {
        const QSignalBlocker block(m_list);
        m_list->clear();
        bool hasBase = false;
        for (int i = 0; i < m_rows.size(); ++i) {
            const GameRow& r = m_rows[i];
            if (r.tab != tab())
                continue;
            hasBase |= r.kind == "base" && !r.version.isEmpty();
            const bool none = r.kind == "update" && r.version.isEmpty() && hasBase && !r.shown;
            const QString what = r.linked ? r.file : r.kind == "link" ? QStringLiteral("No link yet")
                : none ? QStringLiteral("This game has no separate update")
                : r.version.isEmpty() ? QStringLiteral("No download") : QStringLiteral("Version %1, no download").arg(r.version);
            auto* it = new QTreeWidgetItem({r.name, what, r.linked ? humanSize(r.size) : QString(), r.works});
            it->setToolTip(1, what);
            it->setFlags(none ? Qt::NoItemFlags : Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            it->setCheckState(0, r.shown ? Qt::Checked : Qt::Unchecked);
            it->setData(0, IndexRole, i);
            for (int c = none ? 0 : 1; c < 3 && !r.linked; ++c)
                it->setForeground(c, QColor("#6f6a8a"));
            m_list->addTopLevelItem(it);
            if (!keep.isEmpty() && keep == key(&r))
                m_list->setCurrentItem(it);
        }
        // Qt leaves out the style's padding, which would cut the end off "Update and backport".
        m_list->resizeColumnToContents(0);
        m_list->setColumnWidth(0, qMin(m_list->columnWidth(0) + 24, 330));
    }
    updateButtons();
}

void LinksDialog::run(const QStringList& args, Job job)
{
    if (m_proc)
        return;
    m_job = job;
    if (job != Job::Read)
        say(job == Job::Attach ? "Checking the file..." : "Saving...", "");
    m_proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    m_proc->setProcessEnvironment(env);
    auto drop = [this] {
        m_proc->deleteLater();
        m_proc = nullptr;
    };
    connect(m_proc, &QProcess::finished, this, [this, drop, job](int code, QProcess::ExitStatus) {
        const QByteArray out = m_proc->readAllStandardOutput();
        const QString err = QString::fromUtf8(m_proc->readAllStandardError()).trimmed();
        drop();
        QString message;
        QList<GameRow> rows;
        const bool ok = code == 0 && parseLinks(out, &rows, &message);
        if (ok && m_ticks.isEmpty()) {  // else the list would lose the ticks that still wait
            const QString keep = key(selected());
            m_rows = rows;
            if (job == Job::Read && !m_changed)
                for (const GameRow& r : m_rows)  // confirmed before its link was there: most likely that is added now
                    if (r.tab == "ps4" && r.shown && !r.linked && !r.works.isEmpty())
                        m_tabs->button(1)->setChecked(true);
            showTab(keep);
            // Only an empty box is filled here: a tick that was saved must not change what the user picked.
            const QString now = m_name->currentText().trimmed();
            const GameRow* r = row(now);
            if (now.isEmpty() || (now == m_suggested && r && r->linked))
                suggestName();
        }
        finished(job, ok, ok ? message : toolError(err));
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this, drop](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        drop();
        m_ticks.clear();
        m_closing = false;
        say("Python could not be started. Set it on the Settings page.", "bad");
        updateButtons();
    });
    updateButtons();
    m_proc->start(m_python, QStringList{m_script} + args);
}

void LinksDialog::finished(Job job, bool ok, const QString& message)
{
    updateButtons();
    if (!ok) {
        const bool tick = job == Job::Tick;
        m_ticks.clear();
        m_closing = false;
        if (tick)
            run({"links", "--", m_id}, Job::Read);  // the boxes show what was clicked, not what is saved
        say(message, "bad");
        return;
    }
    m_changed |= job != Job::Read;
    if (!m_ticks.isEmpty()) {
        run(m_ticks.takeFirst(), Job::Tick);
        return;
    }
    if (m_closing) {
        m_closing = false;
        reject();
        return;
    }
    const GameRow* r = row(m_name->currentText().trimmed());
    if (job == Job::Tick && r && r->shown && !r->linked)
        say(QStringLiteral("%1. Until \"%2\" has a link, the site says Link coming soon there.").arg(message, r->name), "ok");
    else if (job != Job::Read)
        say(message, "ok");
    if (job == Job::Attach) {
        m_what->clear();
        m_fw->clear();
        m_name->setEditText({});
        suggestName();
        nextDropped();
    }
}

void LinksDialog::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void LinksDialog::dropEvent(QDropEvent* e)
{
    QStringList what;
    for (const QUrl& u : e->mimeData()->urls())
        what << (u.isLocalFile() ? QDir::toNativeSeparators(u.toLocalFile()) : u.toString());
    e->acceptProposedAction();
    // Dropped on a row: it is meant for that row.
    const QPoint p = m_list->viewport()->mapFrom(this, e->position().toPoint());
    if (auto* it = m_list->viewport()->rect().contains(p) ? m_list->itemAt(p) : nullptr) {
        const GameRow r = m_rows[it->data(0, IndexRole).toInt()];
        if (r.kind != "link") {
            say(r.name + " " + OriginalHint, "bad");
            return;
        }
        addDropped(what, r.name);
        return;
    }
    addDropped(what);
}

void LinksDialog::addDropped(const QStringList& what, const QString& row)
{
    QStringList folders;
    QString name = row;
    for (const QString& w : what) {
        if (QFileInfo(w).isDir())
            folders << QFileInfo(w).fileName();
        else
            m_queue.append({w, std::exchange(name, QString())});
    }
    if (!folders.isEmpty())
        QMessageBox::information(this, "Folders", "Put a folder in a ZIP first, then drop the ZIP:\n" + folders.join("\n"));
    if (!m_queue.isEmpty() && !m_what->text().trimmed().isEmpty())
        say(QStringLiteral("%1 waits for its turn. Press Add for the one in the box first.").arg(QFileInfo(m_queue.last().first).fileName()), "");
    nextDropped();
}

// Puts the next dropped file in the box; the user checks or types its name and presses Add.
void LinksDialog::nextDropped()
{
    if (m_queue.isEmpty() || !m_what->text().trimmed().isEmpty())
        return;
    const auto [what, row] = m_queue.takeFirst();
    if (!row.isEmpty()) {
        m_suggested = row;
        m_name->setEditText(row);
    }
    m_what->setText(what);
    m_name->setFocus();
    const QString more = m_queue.isEmpty() ? QString() : QStringLiteral(" %1 more to name after it.").arg(m_queue.size());
    say(QStringLiteral("%1 for %2, then press Add.%3").arg(m_name->currentText().trimmed().isEmpty() ? "Type a name" : "Check the name",
                                                           QFileInfo(m_what->text()).fileName(), more), "");
}

void LinksDialog::reject()
{
    if (m_proc && m_job == Job::Tick && (!m_closing || m_closingSince.elapsed() < 5000)) {
        if (!m_closing)
            m_closingSince.start();
        m_closing = true;  // saved in a moment: finished() closes the window
        return;
    }
    const bool reading = m_job == Job::Read;
    if (m_proc && !reading
        && QMessageBox::question(this, "Still working", "It is still working on the last change. Stop it and close?") != QMessageBox::Yes)
        return;
    if (m_proc) {  // it can have finished while the question was open
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(3000);
        m_proc->deleteLater();
        m_proc = nullptr;
        m_stopped = !reading;
        QDialog::reject();
        return;
    }
    // Something typed or dropped but not added is easy to lose.
    const QString what = m_what->text().trimmed();
    const int waiting = int(m_queue.size()) + !what.isEmpty();
    if (waiting > 0
        && QMessageBox::question(this, "Not added yet", waiting == 1
                                     ? QStringLiteral("This has not been added:\n%1\n\nClose anyway?").arg(what)
                                     : QStringLiteral("%1 files have not been added. Close anyway?").arg(waiting))
               != QMessageBox::Yes)
        return;
    QDialog::reject();
}
