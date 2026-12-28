#include "Archive.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <filesystem>
#include <system_error>

namespace {
QStringList strings(const QJsonValue& v)
{
    QStringList out;
    for (const QJsonValue& x : v.toArray())
        out << x.toString();
    return out;
}
}  // namespace

int ArchiveStatus::count(const QString& state) const
{
    int n = 0;
    for (const ArchiveGame& g : games)
        for (const ArchiveItem& i : g.items)
            n += (i.state == state);
    return n;
}

bool ArchiveStatus::needsPublish() const
{
    return unsavedChanges || unpushed > 0 || count("uploaded") > 0 || count("ready") > 0;
}

ArchiveStatus parseStatus(const QByteArray& json)
{
    ArchiveStatus s;
    QJsonParseError err;
    // The helper prints one JSON object; anything before it (a warning) is skipped.
    const int start = json.indexOf('{');
    const QJsonDocument doc = QJsonDocument::fromJson(start >= 0 ? json.mid(start) : json, &err);
    if (!doc.isObject()) {
        s.error = QStringLiteral("Could not read the archive status: %1").arg(err.errorString());
        return s;
    }
    const QJsonObject root = doc.object();
    const QJsonObject cfg = root.value("config").toObject();
    s.passwordSet = cfg.value("password_set").toBool();
    s.vikingSet = cfg.value("viking_set").toBool();
    s.linkvaultSet = cfg.value("linkvault_set").toBool();
    s.backportDirs = strings(cfg.value("backport_dirs"));
    s.dlcDirs = strings(cfg.value("dlc_dirs"));
    s.testDirs = strings(cfg.value("test_dirs"));
    const QJsonObject site = root.value("site").toObject();
    s.siteUrl = site.value("url").toString();
    s.built = site.value("built").toString();
    s.siteReadable = site.value("readable").toBool();
    s.unsavedChanges = site.value("unsaved_changes").toBool();
    s.unpushed = site.value("unpushed_commits").toInt();
    for (const QJsonValue& gv : root.value("games").toArray()) {
        const QJsonObject go = gv.toObject();
        ArchiveGame g;
        g.id = go.value("id").toString();
        g.title = go.value("title").toString();
        g.region = go.value("region").toString();
        g.group = go.value("group").toString();
        g.thumb = go.value("thumb").toString();
        for (const QJsonValue& iv : go.value("items").toArray()) {
            const QJsonObject io = iv.toObject();
            ArchiveItem i;
            i.file = io.value("file").toString();
            i.kind = io.value("kind").toString();
            i.tier = io.value("tier").toString();
            i.label = io.value("label").toString();
            i.version = io.value("version").toString();
            i.added = io.value("added").toString();
            i.localPath = io.value("local_path").toString();
            i.state = io.value("state").toString();
            i.viking = io.value("viking").toString();
            i.vault = io.value("vault").toString();
            i.size = io.value("size").toInteger();
            i.onDisk = io.value("on_disk").toBool();
            g.items << i;
        }
        s.games << g;
    }
    s.ok = true;
    return s;
}

QString dropKindName(DropKind k)
{
    switch (k) {
    case DropKind::Backport: return QStringLiteral("Backport");
    case DropKind::Dlc: return QStringLiteral("DLC");
    case DropKind::Test: return QStringLiteral("Test build");
    default: return QStringLiteral("Unknown");
    }
}

QString titleId(const QString& path)
{
    static const QRegularExpression re(QStringLiteral("PPSA\\d{5}"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(QFileInfo(path).fileName());
    return m.hasMatch() ? m.captured(0).toUpper() : QString();
}

bool hasTitleId(const QString& path) { return !titleId(path).isEmpty(); }

QString ps4Id(const QString& path)
{
    static const QRegularExpression re(QStringLiteral("CUSA\\d{5}"), QRegularExpression::CaseInsensitiveOption);
    return re.match(QFileInfo(path).fileName()).captured(0).toUpper();
}

bool belongsTo(const QString& path, const QString& cusaId)
{
    const QString other = ps4Id(path);
    return !hasTitleId(path) && (other.isEmpty() || other == cusaId);
}

bool parseLinks(const QByteArray& out, QList<GameRow>* rows, QString* message)
{
    QStringList lines = QString::fromUtf8(out).split('\n', Qt::SkipEmptyParts);
    if (lines.isEmpty())
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(lines.takeLast().trimmed().toUtf8());
    if (!doc.isArray())
        return false;
    for (const QJsonValue& v : doc.array()) {
        const QJsonObject o = v.toObject();
        rows->append({o.value("tab").toString(), o.value("kind").toString(), o.value("name").toString(), o.value("file").toString(),
                      o.value("version").toString(), o.value("works").toString(), o.value("size").toInteger(),
                      o.value("shown").toBool(), o.value("linked").toBool()});
    }
    QString text = lines.join(' ').simplified();
    if (!text.isEmpty())
        text[0] = text[0].toUpper();
    *message = text;
    return true;
}

QString toolError(const QString& stderrText)
{
    const QStringList lines = stderrText.split('\n', Qt::SkipEmptyParts);
    QString line = lines.isEmpty() ? QStringLiteral("It did not work, and the tool gave no reason.") : lines.last().trimmed();
    if (line.startsWith(QLatin1String("ERROR: ")))
        line = line.mid(7);
    if (!line.isEmpty())
        line[0] = line[0].toUpper();
    return line;
}

DropKind guessKind(const QString& path)
{
    const QFileInfo fi(path);
    const QString name = fi.fileName();
    static const QRegularExpression testRe(QStringLiteral("\\btest"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression dlcDirRe(QStringLiteral("^.+?\\s*\\(PPSA\\d{5}\\s+\\d{2}\\.\\d{3}\\.\\d{3}\\)$"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression backportRe(QStringLiteral("^FW\\s*\\d|backport files|PS5\\s*PRO"),
                                               QRegularExpression::CaseInsensitiveOption);
    if (!hasTitleId(path))
        return DropKind::Unknown;
    if (testRe.match(name).hasMatch())
        return DropKind::Test;
    if (fi.isDir())
        return dlcDirRe.match(name).hasMatch() ? DropKind::Dlc : DropKind::Unknown;
    if (fi.suffix().compare(QLatin1String("zip"), Qt::CaseInsensitive) != 0)
        return DropKind::Unknown;
    if (name.contains(QLatin1String("DLC"), Qt::CaseInsensitive))
        return DropKind::Dlc;
    return backportRe.match(name).hasMatch() ? DropKind::Backport : DropKind::Unknown;
}

QString copyInto(const QString& src, const QString& destDir, QString* error)
{
    namespace fs = std::filesystem;
    const QFileInfo fi(src);
    if (!fi.exists()) {
        if (error) *error = QStringLiteral("Not found: %1").arg(src);
        return {};
    }
    QDir().mkpath(destDir);
    const QString target = QDir(destDir).filePath(fi.fileName());
    if (QFileInfo(target).canonicalFilePath() == fi.canonicalFilePath())
        return target;  // already in the right folder
    std::error_code ec;
    const fs::path from = fs::path(src.toStdWString());
    const fs::path to = fs::path(target.toStdWString());
    if (fi.isDir()) {
        fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    } else {
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    }
    if (ec) {
        if (error) *error = QStringLiteral("Could not copy %1: %2").arg(fi.fileName(), QString::fromLocal8Bit(ec.message().c_str()));
        return {};
    }
    return target;
}

QString stateText(const QString& state)
{
    if (state == "new") return QStringLiteral("Not uploaded");
    if (state == "uploaded") return QStringLiteral("On VikingFile");
    if (state == "ready") return QStringLiteral("In LinkVault");
    if (state == "published") return QStringLiteral("Online");
    if (state == "missing") return QStringLiteral("File missing");
    if (state == "listing") return QStringLiteral("No link yet");
    if (state == "hidden") return QStringLiteral("Not shown on the site");
    return state;
}

QString kindText(const QString& kind, const QString& tier)
{
    if (kind == "dlc") return QStringLiteral("DLC pack");
    if (kind == "test") return QStringLiteral("Test build");
    return tier.isEmpty() ? QStringLiteral("Backport") : tier;
}

QString humanSize(qint64 n)
{
    if (n <= 0) return QStringLiteral("-");
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = double(n);
    int i = 0;
    while (v >= 1000 && i < 4) { v /= 1024; ++i; }
    return QString::number(v, 'f', i < 2 ? 0 : 1) + ' ' + units[i];
}

namespace ArchiveConfig {

bool isArchiveDir(const QString& dir)
{
    return !dir.isEmpty() && QFileInfo::exists(QDir(dir).filePath("tools/build_site.py"));
}

QString defaultArchiveDir()
{
    // Next to the EXE (uploader/dist/ or uploader/build/bin/), else the usual project place.
    QDir d(QCoreApplication::applicationDirPath());
    for (int up = 0; up < 4; ++up) {
        if (isArchiveDir(d.absolutePath()))
            return d.absolutePath();
        if (!d.cdUp())
            break;
    }
    for (const char* usual : {"E:/BACKPORT/GITHUB/ps5-backport-archive", "D:/GITHUB/ps5-backport-archive"})
        if (isArchiveDir(QString::fromLatin1(usual)))
            return QString::fromLatin1(usual);
    return {};
}

QString path(const QString& archiveDir) { return QDir(archiveDir).filePath("private/config.json"); }

QJsonObject load(const QString& archiveDir, QString* error)
{
    QFile f(path(archiveDir));
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("No settings file yet (%1).").arg(QDir::toNativeSeparators(f.fileName()));
        return {};
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (!doc.isObject()) {
        if (error) *error = QStringLiteral("The settings file is not valid JSON: %1").arg(err.errorString());
        return {};
    }
    return doc.object();
}

bool save(const QString& archiveDir, const QJsonObject& cfg, QString* error)
{
    QDir().mkpath(QDir(archiveDir).filePath("private"));
    QSaveFile f(path(archiveDir));
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(cfg).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

}  // namespace ArchiveConfig
