#pragma once
// The archive as the uploader sees it: status from tools/archive_status.py, the private
// settings file, and where dropped files go.
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

struct ArchiveItem {
    QString file, kind, tier, label, version, added, localPath, state, viking, vault;
    qint64 size = 0;
    bool onDisk = false;
    bool pending() const { return state != QLatin1String("published"); }
};

struct ArchiveGame {
    QString id, title, region, group, thumb;
    QList<ArchiveItem> items;
};

struct ArchiveStatus {
    bool ok = false;
    QString error;
    bool passwordSet = false, vikingSet = false, linkvaultSet = false;
    QStringList backportDirs, dlcDirs, testDirs;
    QString siteUrl, built;
    bool siteReadable = false, unsavedChanges = false;
    int unpushed = 0;
    QList<ArchiveGame> games;

    int count(const QString& state) const;
    bool needsPublish() const;  // something is uploaded but not on the live site yet
};

ArchiveStatus parseStatus(const QByteArray& json);

enum class DropKind { Unknown, Backport, Dlc, Test };
QString dropKindName(DropKind k);
// What a dropped file or folder most likely is, from its name. Unknown = ask the user.
DropKind guessKind(const QString& path);
// Every archive file name must carry the title ID, or the tools cannot place it.
bool hasTitleId(const QString& path);
QString titleId(const QString& path);

// Copy a file or a whole folder into destDir. Returns the new path, or empty with *error set.
// A file that is already inside destDir is left where it is.
QString copyInto(const QString& src, const QString& destDir, QString* error);

QString stateText(const QString& state);
QString kindText(const QString& kind, const QString& tier);
QString humanSize(qint64 n);

namespace ArchiveConfig {
// The archive project folder: has tools/build_site.py.
bool isArchiveDir(const QString& dir);
QString defaultArchiveDir();
QString path(const QString& archiveDir);
QJsonObject load(const QString& archiveDir, QString* error = nullptr);
bool save(const QString& archiveDir, const QJsonObject& cfg, QString* error);
}
