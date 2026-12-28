#include "LinksDialog.h"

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
#include <QStyle>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {
constexpr int FileRole = Qt::UserRole, NameRole = Qt::UserRole + 1;

QLabel* text(const QString& s, const char* name)
{
    auto* l = new QLabel(s);
    l->setObjectName(name);
    l->setWordWrap(true);
    return l;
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
    m_list->setColumnCount(3);
    m_list->setHeaderLabels({"Name on the site", "File", "Size"});
    m_list->setRootIsDecorated(false);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &LinksDialog::updateButtons);
    v->addWidget(m_list, 1);
    auto* edit = new QHBoxLayout;
    m_rename = new QPushButton("Rename...");
    m_remove = new QPushButton("Remove");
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
    for (QLineEdit* e : {m_name, m_what})
        e->setAcceptDrops(false);  // the window takes the drop, or the box would get "file:///..."
    m_browse = new QPushButton("Choose file...");
    m_add = new QPushButton("Add");
    m_add->setObjectName("mint");
    g->addWidget(new QLabel("Name"), 0, 0);
    g->addWidget(m_name, 0, 1, 1, 2);
    g->addWidget(new QLabel("Link or file"), 1, 0);
    g->addWidget(m_what, 1, 1);
    g->addWidget(m_browse, 1, 2);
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
    for (QPushButton* b : {m_browse, m_rename, m_remove, m_done})
        b->setAutoDefault(false);
    m_add->setDefault(true);

    connect(m_name, &QLineEdit::textChanged, this, &LinksDialog::updateButtons);
    connect(m_what, &QLineEdit::textChanged, this, &LinksDialog::updateButtons);
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getOpenFileName(this, "Choose the file to upload");
        if (!p.isEmpty())
            m_what->setText(QDir::toNativeSeparators(p));
    });
    // "--" ends the options, so a name may start with a dash.
    connect(m_add, &QPushButton::clicked, this, [this] {
        QStringList args = {"link"};
        if (m_waiting) {
            const auto a = QMessageBox::question(this, "Confirmed backport",
                                                 "This game has a confirmed backport without a link. Is this its file?\n\n"
                                                 "Yes: it goes on the site as confirmed working.\nNo: it goes under PS4 backport tests.",
                                                 QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No);
            if (a == QMessageBox::Cancel)
                return;
            if (a == QMessageBox::Yes)
                args << "--confirmed";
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
        if (QMessageBox::question(this, "Remove link", QStringLiteral("Take \"%1\" off this game?\n\nThe file itself is not deleted.").arg(name))
            == QMessageBox::Yes)
            run({"remove", "--", m_id, file});
    });
    connect(m_done, &QPushButton::clicked, this, &LinksDialog::reject);
    updateButtons();
    run({"links", "--", m_id});
}

QString LinksDialog::selected(int role) const
{
    const auto sel = m_list->selectedItems();
    return sel.isEmpty() ? QString() : sel.first()->data(0, role).toString();
}

void LinksDialog::updateButtons()
{
    const bool idle = !m_proc;
    m_add->setEnabled(idle && !m_name->text().trimmed().isEmpty() && !m_what->text().trimmed().isEmpty());
    m_rename->setEnabled(idle && !selected(FileRole).isEmpty());
    m_remove->setEnabled(idle && !selected(FileRole).isEmpty());
    m_done->setEnabled(idle);
    for (QWidget* w : {static_cast<QWidget*>(m_name), static_cast<QWidget*>(m_what), static_cast<QWidget*>(m_browse)})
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
        auto* it = new QTreeWidgetItem({l.waiting ? QStringLiteral("Confirmed backport") : l.confirmed ? l.name + " (confirmed)" : l.name,
                                        l.waiting ? QStringLiteral("No link yet") : l.file, humanSize(l.size)});
        it->setToolTip(1, l.file);
        // A confirmed link is a release: it is not renamed or removed here.
        if (!l.confirmed) {
            it->setData(0, FileRole, l.file);
            it->setData(0, NameRole, l.name);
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
            if (!reading) {
                m_changed = true;
                say(message, "ok");
            }
            if (clearInputs) {
                m_name->clear();
                m_what->clear();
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
