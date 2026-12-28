#pragma once
// What one PS4 game shows on each of the site's two PS4 tabs: tick the rows (Base, Update, Backport, Update and
// backport) and attach a VikingFile link or a file, also under any other name. tools/ps4_entry.py makes every change.
#include "Archive.h"

#include <QDialog>
#include <QElapsedTimer>

#include <utility>

class QButtonGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

class LinksDialog : public QDialog {
    Q_OBJECT
public:
    LinksDialog(const ArchiveGame& game, const QString& python, const QString& script, QWidget* parent = nullptr);
    bool changed() const { return m_changed; }
    bool stopped() const { return m_stopped; }  // closed during a change, so it may or may not be saved
    void reject() override;  // also Escape and the window's X
    void addDropped(const QStringList& what, const QString& row = {});  // files or links, attached one after the other; the first is for row

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    enum class Job { Read, Tick, Change, Attach };
    void run(const QStringList& args, Job job);
    void finished(Job job, bool ok, const QString& message);
    void showTab(const QString& keep = {});  // keep: the key() of the row to select again
    void ticked(QTreeWidgetItem* it);
    void updateButtons();
    void suggestName(const QString& name = {}, bool picked = false);
    void nextDropped();
    void say(const QString& text, const char* kind);
    void attach();
    void moveSelected();
    QString tab() const;  // "tests" or "ps4", as the tool calls them
    const GameRow* row(const QString& name) const;  // on the tab that is shown
    const GameRow* selected() const;
    static QString key(const GameRow* r) { return !r ? QString() : r->linked ? r->file : r->name; }
    static QStringList testedArgs(const QLineEdit* fw, const QComboBox* console);

    QString m_id, m_python, m_script;
    QList<GameRow> m_rows;
    bool m_changed = false;
    bool m_stopped = false;
    bool m_closing = false;  // Done was pressed while a tick was being saved
    bool m_justTicked = false;  // the click that is being handled changed a box
    QElapsedTimer m_closingSince;
    Job m_job = Job::Read;
    QList<QStringList> m_ticks;  // ticked while the one before was being saved
    QList<std::pair<QString, QString>> m_queue;  // dropped, waiting for their turn: file or link, row
    QString m_suggested;  // the name the window filled in, so it may also replace it
    QProcess* m_proc = nullptr;
    QButtonGroup* m_tabs = nullptr;
    QTreeWidget* m_list = nullptr;
    QComboBox *m_name = nullptr, *m_console = nullptr;
    QLineEdit *m_what = nullptr, *m_fw = nullptr;
    QWidget* m_works = nullptr;  // m_console and m_fw, only for the PS4 tab
    QPushButton *m_browse = nullptr, *m_add = nullptr, *m_move = nullptr, *m_rename = nullptr, *m_remove = nullptr, *m_done = nullptr;
    QLabel* m_note = nullptr;
};
