#pragma once
#include "Archive.h"
#include "Runner.h"

#include <QHash>
#include <QMainWindow>
#include <QMap>
#include <QPixmap>
#include <QSet>
#include <QSettings>

class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProcess;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    void addPathsLater(const QStringList& paths);
    // Developer check: save a picture of each page into dir, then quit (UPLOADER_SHOTS=dir).
    void saveShots(const QString& dir);

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void closeEvent(QCloseEvent* e) override;

private:
    QWidget* buildHeader();
    QWidget* buildUploadPage();
    QWidget* buildLibraryPage();
    QWidget* buildSettingsPage();
    void showPage(int i);

    QString archiveDir() const;
    QString python() const;
    QString script(const QString& name) const;
    QString firstDir(DropKind k) const;

    void refresh(bool scanFirst);
    void loadStatus(bool quiet = false);  // quiet: keep the current status line
    void applyStatus();
    void fillPending();
    void fillLibrary();
    void showGame(const QString& id);
    void editLinks(const QStringList& dropped = {});
    bool ps4GameOpen() const;  // the Library page shows a PS4 game: dropped files are for it
    void updatePublishButton();

    void addPaths(const QStringList& paths, DropKind forced = DropKind::Unknown);
    void pickFiles(DropKind kind);
    void startPublish();
    void onRunnerFinished(bool ok, bool stopped);
    void setBusy(bool busy, const QString& what = {});
    void resetSteps();
    void setStepState(const QString& key, const QString& st);
    void log(const QString& line);

    void loadSettingsPage();
    void saveSettings();

    QPixmap thumb(const QString& path, int size);
    const ArchiveGame* game(const QString& id) const;

    QSettings m_settings;
    ArchiveStatus m_status;
    Runner* m_runner = nullptr;
    QProcess* m_statusProc = nullptr;
    bool m_busy = false;
    bool m_publishing = false;
    QString m_onlyFile;
    QSet<QString> m_unchecked;
    QString m_shownGame;
    int m_published = 0;
    QHash<QString, QPixmap> m_thumbs;

    QStackedWidget* m_pages = nullptr;
    QList<QPushButton*> m_tabs;
    QLabel* m_siteChip = nullptr;
    QPushButton* m_openSite = nullptr;

    QFrame* m_drop = nullptr;
    QTreeWidget* m_pending = nullptr;
    QLabel* m_pendingEmpty = nullptr;
    QLabel* m_pendingCount = nullptr;
    QMap<QString, QLabel*> m_stepChips;
    QLabel* m_stepLabel = nullptr;
    QLabel* m_stepDetail = nullptr;
    QProgressBar* m_bar = nullptr;
    QPushButton* m_publishBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QPushButton* m_logBtn = nullptr;
    QPlainTextEdit* m_log = nullptr;

    QLineEdit* m_search = nullptr;
    QListWidget* m_grid = nullptr;
    QLabel* m_libCount = nullptr;
    QWidget* m_detail = nullptr;
    QLabel* m_dCover = nullptr;
    QLabel* m_dTitle = nullptr;
    QLabel* m_dMeta = nullptr;
    QLabel* m_dFiles = nullptr;
    QPushButton* m_dSite = nullptr;
    QPushButton* m_dLinks = nullptr;
    QCheckBox* m_ps4Only = nullptr;

    QLineEdit* m_setArchive = nullptr;
    QLineEdit* m_setPython = nullptr;
    QLineEdit* m_setBackports = nullptr;
    QLineEdit* m_setDlc = nullptr;
    QLineEdit* m_setTests = nullptr;
    QLineEdit* m_setPassword = nullptr;
    QLineEdit* m_setViking = nullptr;
    QLineEdit* m_setLinkvault = nullptr;
    QLabel* m_setNote = nullptr;
};
