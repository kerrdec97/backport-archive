#pragma once
// The links of one PS4 listing: add as many as needed, each under any name, from a VikingFile
// link or a file on this PC. Every change is made by tools/ps4_entry.py.
#include "Archive.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;
class QTreeWidget;

class LinksDialog : public QDialog {
    Q_OBJECT
public:
    LinksDialog(const ArchiveGame& game, const QString& python, const QString& script, QWidget* parent = nullptr);
    bool changed() const { return m_changed; }
    bool stopped() const { return m_stopped; }  // closed during a change, so it may or may not be saved
    void reject() override;  // also Escape and the window's X
    void addDropped(const QStringList& what);  // files or links, named one after the other

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void run(const QStringList& args, bool clearInputs = false);
    void fill(const QList<GameLink>& links);
    void updateButtons();
    void nextDropped();
    void say(const QString& text, const char* kind);
    QString selected(int role) const;  // FileRole or NameRole of the selected link

    QString m_id, m_python, m_script;
    bool m_changed = false;
    bool m_stopped = false;
    bool m_reading = false;  // only the list is being read: nothing to lose
    bool m_waiting = false;  // a confirmed backport still has no link
    QStringList m_queue;  // dropped, waiting for a name
    QProcess* m_proc = nullptr;
    QTreeWidget* m_list = nullptr;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_what = nullptr;
    QPushButton *m_browse = nullptr, *m_add = nullptr, *m_rename = nullptr, *m_remove = nullptr, *m_done = nullptr;
    QLabel* m_note = nullptr;
};
