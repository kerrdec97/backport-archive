#include "LinksDialog.h"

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
#include <QStyle>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {
constexpr int FileRole = Qt::UserRole, NameRole = Qt::UserRole + 1, Ps4Role = Qt::UserRole + 2;
const QString Ps4Tab = QStringLiteral("PS4"), TestsTab = QStringLiteral("PS4 backport tests");
const QString UntestedHint = QStringLiteral("Leave the firmware empty if nobody has tested it. The site then says Released, not Confirmed, and the game stays under PS4 backport tests too.");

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
    resize(760, 520);
    setAcceptDrops(true);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(12);
    v->addWidget(text(game.title, "appTitle"));

    m_list = new QTreeWidget;
    m_list->setColumnCount(4);
    m_list->setHeaderLabels({"Name on the site", "File", "Size", "Site tab"});
    m_list->setRootIsDecorated(false);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &LinksDialog::updateButtons);
    v->addWidget(m_list, 1);
    auto* edit = new QHBoxLayout;
    m_move = new QPushButton;
    m_move->setObjectName("moveLink");
    m_rename = new QPushButton("Rename...");
    m_remove = new QPushButton("Remove");
    edit->addWidget(m_move);
    edit->addWidget(m_rename);
    edit->addWidget(m_remove);
    edit->addStretch(1);
    v->addLayout(edit);

    v->addWidget(text("ADD A LINK", "section"));
    auto* g = new QGridLayout;
    g->setHorizontalSpacing(10);
    g->setVerticalSpacing(8);
    m_name = new QLineEdit;
    m_name->setPlaceholderText("Any name, for example Backport 1, DLC test or Restore files");
    m_name->setMaxLength(60);
    m_name->setObjectName("linkName");
    m_what = new QLineEdit;
    m_what->setPlaceholderText("Paste a VikingFile link, or drop a file on this window");
    m_what->setObjectName("linkWhat");
    m_tab = new QComboBox;
    m_tab->addItems({TestsTab, Ps4Tab});
    m_tab->setObjectName("linkTab");
    m_console = consoles();
    m_fw = firmware();
    m_fw->setObjectName("linkFw");
    for (QLineEdit* e : {m_name, m_what, m_fw})
        e->setAcceptDrops(false);  // the window takes the drop, or the box would get "file:///..."
    m_browse = new QPushButton("Choose file...");
    m_add = new QPushButton("Add");
    m_add->setObjectName("mint");
    g->addWidget(new QLabel("Name"), 0, 0);
    g->addWidget(m_name, 0, 1, 1, 2);
    g->addWidget(new QLabel("Link or file"), 1, 0);
    g->addWidget(m_what, 1, 1);
    g->addWidget(m_browse, 1, 2);
    g->addWidget(new QLabel("Site tab"), 2, 0);
    auto* tabRow = new QHBoxLayout;
    tabRow->setSpacing(10);
    tabRow->addWidget(m_tab);
    m_works = new QWidget;
    auto* works = new QHBoxLayout(m_works);
    works->setContentsMargins(0, 0, 0, 0);
    works->setSpacing(10);
    works->addWidget(new QLabel("Works on"));
    works->addWidget(m_console);
    works->addWidget(m_fw, 1);
    m_works->setToolTip(UntestedHint);
    tabRow->addWidget(m_works, 1);
    tabRow->addStretch(0);
    g->addLayout(tabRow, 2, 1, 1, 2);
    g->setColumnStretch(1, 1);
    v->addLayout(g);

    m_note = text("Nothing goes online until you press Upload & publish. Full base game and update packages are not "
                  "accepted, because everyone with the site password could download them.", "hint");
    m_note->setObjectName("linkNote");
    m_note->setTextFormat(Qt::PlainText);
    v->addWidget(m_note);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(m_add);
    m_done = new QPushButton("Done");
    row->addWidget(m_done);
    v->addLayout(row);
    for (QPushButton* b : {m_browse, m_move, m_rename, m_remove, m_done})
        b->setAutoDefault(false);
    m_add->setDefault(true);

    connect(m_name, &QLineEdit::textChanged, this, &LinksDialog::updateButtons);
    connect(m_what, &QLineEdit::textChanged, this, &LinksDialog::updateButtons);
    connect(m_fw, &QLineEdit::textChanged, this, &LinksDialog::updateButtons);
    connect(m_tab, &QComboBox::currentIndexChanged, this, [this] {
        m_fw->clear();
        updateButtons();
        if (!m_what->text().isEmpty() && m_name->text().isEmpty())
            return;  // it still says which file needs a name
        say(m_tab->currentText() == Ps4Tab ? UntestedHint : QString("It goes under PS4 backport tests until someone confirms it works."), "");
    });
    connect(m_move, &QPushButton::clicked, this, &LinksDialog::moveSelected);
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getOpenFileName(this, "Choose the file to upload");
        if (!p.isEmpty())
            m_what->setText(QDir::toNativeSeparators(p));
    });
    // "--" ends the options, so a name may start with a dash.
    connect(m_add, &QPushButton::clicked, this, [this] {
        QStringList args = {"link"};
        const bool ps4 = m_tab->currentText() == Ps4Tab;
        if (ps4)
            args << testedArgs(m_fw, m_console);
        if (ps4 && m_waiting) {
            const auto a = QMessageBox::question(this, "Confirmed backport",
                                                 "This game has a confirmed backport without a link. Is this its file?\n\n"
                                                 "Yes: it becomes the download of that backport.\nNo: it is added to the PS4 tab next to it.",
                                                 QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No);
            if (a == QMessageBox::Cancel)
                return;
            args << (a == QMessageBox::Yes ? "--confirmed" : "--ps4");
        } else if (ps4) {
            args << "--ps4";
        }
        run(args + QStringList{"--", m_id, m_name->text().trimmed(), m_what->text().trimmed()}, true);
    });
    connect(m_rename, &QPushButton::clicked, this, [this] {
        const QString file = selected(FileRole), old = selected(NameRole);
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Rename link", "New name", QLineEdit::Normal, old, &ok).trimmed();
        if (ok && !name.isEmpty() && name != old)
            run({"rename", "--", m_id, file, name});
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        const QString file = selected(FileRole), name = selected(NameRole);
        if (QMessageBox::question(this, "Remove link", QStringLiteral("Take \"%1\" off this game?\n\nIts test results go too. The file itself is not deleted.").arg(name))
            == QMessageBox::Yes)
            run({"remove", "--", m_id, file});
    });
    connect(m_done, &QPushButton::clicked, this, &LinksDialog::reject);
    updateButtons();
    run({"links", "--", m_id});
}

QStringList LinksDialog::testedArgs(const QLineEdit* fw, const QComboBox* console)
{
    const QString v = fw->text().trimmed();
    return v.isEmpty() ? QStringList{} : QStringList{"--fw", v, "--console", console->currentText()};
}

// To PS4: asks what it works on. Back to the tests: only a check, for a link that was moved by mistake.
void LinksDialog::moveSelected()
{
    const QString file = selected(FileRole), name = selected(NameRole);
    if (selectedOnPs4()) {
        if (QMessageBox::question(this, "Move link",
                                  QStringLiteral("Move \"%1\" back to PS4 backport tests?\n\nIts \"works\" reports are taken off.").arg(name))
            == QMessageBox::Yes)
            run({"move", "--to", "tests", "--", m_id, file});
        return;
    }
    QDialog d(this);
    d.setWindowTitle("Move to PS4");
    d.setMinimumWidth(440);
    auto* v = new QVBoxLayout(&d);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(12);
    v->addWidget(text(QStringLiteral("What does \"%1\" work on?").arg(name), "section"));
    auto* row = new QHBoxLayout;
    QComboBox* console = consoles();
    QLineEdit* fw = firmware();
    row->addWidget(console);
    row->addWidget(fw, 1);
    v->addLayout(row);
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
        run(QStringList{"move", "--to", "ps4"} + testedArgs(fw, console) + QStringList{"--", m_id, file});
}

bool LinksDialog::selectedOnPs4() const
{
    const auto sel = m_list->selectedItems();
    return !sel.isEmpty() && sel.first()->data(0, Ps4Role).toBool();
}

QString LinksDialog::selected(int role) const
{
    const auto sel = m_list->selectedItems();
    return sel.isEmpty() ? QString() : sel.first()->data(0, role).toString();
}

void LinksDialog::updateButtons()
{
    const bool idle = !m_proc;
    const bool ps4 = m_tab->currentText() == Ps4Tab;
    m_works->setVisible(ps4);
    m_add->setEnabled(idle && !m_name->text().trimmed().isEmpty() && !m_what->text().trimmed().isEmpty()
                      && (!ps4 || m_fw->text().isEmpty() || m_fw->hasAcceptableInput()));
    m_move->setText(selectedOnPs4() ? "Move to PS4 backport tests" : "Move to PS4...");
    m_move->setEnabled(idle && !selected(FileRole).isEmpty());
    m_rename->setEnabled(idle && !selected(FileRole).isEmpty());
    m_remove->setEnabled(idle && !selected(FileRole).isEmpty());
    m_done->setEnabled(idle);
    for (QWidget* w : {static_cast<QWidget*>(m_name), static_cast<QWidget*>(m_what), static_cast<QWidget*>(m_browse),
                       static_cast<QWidget*>(m_tab), m_works})
        w->setEnabled(idle);  // nothing typed while it works, or it would be cleared with the finished one
}

void LinksDialog::say(const QString& s, const char* kind)
{
    m_note->setText(s);
    m_note->setStyleSheet(qstrcmp(kind, "bad") == 0 ? "color: #ff8fbf;" : qstrcmp(kind, "ok") == 0 ? "color: #78f5d0;" : "");
}

void LinksDialog::fill(const QList<GameLink>& links)
{
    m_list->clear();
    m_waiting = false;
    for (const GameLink& l : links) {
        m_waiting |= l.waiting;
        auto* it = new QTreeWidgetItem({l.waiting ? QStringLiteral("Confirmed backport") : l.name,
                                        l.waiting ? QStringLiteral("No link yet") : l.file, humanSize(l.size),
                                        l.confirmed ? Ps4Tab : TestsTab});
        it->setToolTip(1, l.file);
        if (!l.waiting) {
            it->setData(0, FileRole, l.file);
            it->setData(0, NameRole, l.name);
            it->setData(0, Ps4Role, l.confirmed);
        }
        m_list->addTopLevelItem(it);
    }
}

void LinksDialog::run(const QStringList& args, bool clearInputs)
{
    if (m_proc)
        return;
    const bool reading = args.first() == QLatin1String("links");
    m_reading = reading;
    if (!reading)
        say(clearInputs ? "Checking the file..." : "Saving...", "");
    m_proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    m_proc->setProcessEnvironment(env);
    auto finish = [this] {
        m_proc->deleteLater();
        m_proc = nullptr;
    };
    connect(m_proc, &QProcess::finished, this, [this, finish, reading, clearInputs](int code, QProcess::ExitStatus) {
        const QByteArray out = m_proc->readAllStandardOutput();
        const QString err = QString::fromUtf8(m_proc->readAllStandardError()).trimmed();
        finish();
        QString message;
        QList<GameLink> links;
        const bool ok = code == 0 && parseLinks(out, &links, &message);
        updateButtons();
        if (ok) {
            fill(links);
            if (reading && m_waiting)
                m_tab->setCurrentText(Ps4Tab);  // most likely the file of that backport
            if (!reading) {
                m_changed = true;
                say(message, "ok");
            }
            if (clearInputs) {
                m_name->clear();
                m_what->clear();
                m_fw->clear();
                m_name->setFocus();
                nextDropped();
            }
        } else {
            say(toolError(err), "bad");
            m_name->setFocus();
        }
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this, finish](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        finish();
        say("Python could not be started. Set it on the Settings page.", "bad");
        updateButtons();
    });
    updateButtons();
    m_proc->start(m_python, QStringList{m_script} + args);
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
    addDropped(what);
}

void LinksDialog::addDropped(const QStringList& what)
{
    QStringList folders;
    for (const QString& w : what) {
        if (QFileInfo(w).isDir())
            folders << QFileInfo(w).fileName();
        else
            m_queue << w;
    }
    if (!folders.isEmpty())
        QMessageBox::information(this, "Folders", "Put a folder in a ZIP first, then drop the ZIP:\n" + folders.join("\n"));
    nextDropped();
}

// Puts the next dropped file in the box; the user types its name and presses Add.
void LinksDialog::nextDropped()
{
    if (m_queue.isEmpty() || !m_what->text().trimmed().isEmpty())
        return;
    m_what->setText(m_queue.takeFirst());
    m_name->setFocus();
    const QString more = m_queue.isEmpty() ? QString() : QStringLiteral(" %1 more to name after it.").arg(m_queue.size());
    say(QStringLiteral("Type a name for %1, then press Add.%2").arg(QFileInfo(m_what->text()).fileName(), more), "");
}

void LinksDialog::reject()
{
    if (m_proc && !m_reading
        && QMessageBox::question(this, "Still working", "It is still working on the last change. Stop it and close?") != QMessageBox::Yes)
        return;
    if (m_proc) {  // it can have finished while the question was open
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(3000);
        m_proc->deleteLater();
        m_proc = nullptr;
        m_stopped = !m_reading;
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
