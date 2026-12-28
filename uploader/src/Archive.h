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
    // "listing" = a ticked PS4 row without a link, "hidden" = a link whose row is not ticked: nothing to upload.
    bool pending() const { return state != QLatin1String("published") && state != QLatin1String("listing") && state != QLatin1String("hidden"); }
};

struct ArchiveGame {
    QString id, title, region, group, thumb;
    QList<ArchiveItem> items;
    bool ps4() const { return id.startsWith(QLatin1String("CUSA")); }
};

// One row of a PS4 game, as tools/ps4_entry.py prints it.
struct GameRow {
    QString tab;  // "tests" = PS4 backport tests, "ps4" = PS4
    QString kind;  // "base", "update" (a version, no download) or "link"
    QString name, file, version, works;  // works: what it was confirmed on
    qint64 size = 0;
    bool shown = false;  // ticked: on the site
    bool linked = false;  // has a link or a file
};
// The tool's last line is the list, the lines before it say what it did.
bool parseLinks(const QByteArray& out, QList<GameRow>* rows, QString* message);
// The tool's own "ERROR: ..." line as a sentence, else its last line.
QString toolError(const QString& stderrText);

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
QString ps4Id(const QString& path);  // CUSA12345 in the name, or empty
QString titleId(const QString& path);

// A file dropped while this PS4 game is open belongs to it, unless its name has another game's ID.
bool belongsTo(const QString& path, const QString& cusaId);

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
