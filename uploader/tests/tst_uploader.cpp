#include "Archive.h"
#include "Runner.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

class TestUploader : public QObject {
    Q_OBJECT
private slots:
    void statusParses();
    void statusRejectsJunk();
    void guessesKinds();
    void titleIds();
    void progressLines();
    void copiesFilesAndFolders();
    void configRoundTrip();
    void runnerRunsSteps();
    void runnerStopsOnFailure();
    void sizes();
    void ps4Links();
};

void TestUploader::statusParses()
{
    const QByteArray json = R"(warning before the json
{"config": {"password_set": true, "viking_set": true, "linkvault_set": false,
  "backport_dirs": ["C:/b"], "dlc_dirs": ["C:/d"], "test_dirs": []},
 "site": {"url": "https://x.github.io/a/", "built": "2026-12-19 05:26", "readable": true,
  "unsaved_changes": false, "unpushed_commits": 0},
 "games": [{"id": "PPSA28502", "title": "Pure Pool Pro", "region": "EUR", "group": "", "thumb": "",
   "items": [{"file": "a.zip", "kind": "build", "tier": "FW 4.xx", "size": 1234, "state": "published",
              "on_disk": true, "vault": "https://link-vault.org/c/x"},
             {"file": "b.zip", "kind": "build", "tier": "FW 5.xx+", "size": 99, "state": "new", "on_disk": true}]}]})";
    const ArchiveStatus s = parseStatus(json);
    QVERIFY(s.ok);
    QVERIFY(s.passwordSet && s.vikingSet && !s.linkvaultSet);
    QCOMPARE(s.backportDirs, QStringList{"C:/b"});
    QCOMPARE(s.games.size(), 1);
    QCOMPARE(s.games[0].items.size(), 2);
    QCOMPARE(s.games[0].items[0].vault, QString("https://link-vault.org/c/x"));
    QCOMPARE(s.count("new"), 1);
    QVERIFY(s.needsPublish() == false);
    QVERIFY(s.games[0].items[1].pending());
}

void TestUploader::ps4Links()
{
    QList<GameRow> rows;
    QString msg;
    QVERIFY(parseLinks("added \"Backport 1\" to X: a.zip, 1 B\r\n[{\"tab\": \"tests\", \"kind\": \"base\", \"name\": \"Base\", "
                       "\"version\": \"01.00\", \"shown\": true}, {\"tab\": \"ps4\", \"kind\": \"link\", \"file\": \"b\", \"name\": \"DLC \xc3\xa4\", "
                       "\"size\": 5000000000, \"works\": \"PS4 5.05\", \"linked\": true}]\r\n", &rows, &msg));
    QCOMPARE(rows.size(), 2);
    QVERIFY(rows[0].tab == "tests" && rows[0].kind == "base" && rows[0].version == "01.00" && rows[0].shown && !rows[0].linked);
    QCOMPARE(rows[1].size, qint64(5000000000));
    QVERIFY(rows[1].linked && !rows[1].shown && rows[1].works == "PS4 5.05");
    QCOMPARE(msg, QString("Added \"Backport 1\" to X: a.zip, 1 B"));
    rows.clear();
    QVERIFY(parseLinks("[]", &rows, &msg) && rows.isEmpty() && msg.isEmpty());
    QVERIFY(!parseLinks("", &rows, &msg));
    QVERIFY(!parseLinks("boom", &rows, &msg));
    QCOMPARE(toolError("warning\nERROR: file not found: x\r\n"), QString("File not found: x"));
    QVERIFY(!toolError("").isEmpty());
    ArchiveItem i;
    i.state = "listing";
    QVERIFY(!i.pending());
    i.state = "hidden";
    QVERIFY(!i.pending());
    ArchiveGame g;
    g.id = "CUSA26605";
    QVERIFY(g.ps4());
    QCOMPARE(ps4Id("C:/x/PS4 5.05 cusa26605 y.zip"), g.id);
    QVERIFY(ps4Id("C:/CUSA26605/y.zip").isEmpty());
    QVERIFY(belongsTo("C:/x/restore.zip", g.id) && belongsTo("C:/x/PS4 CUSA26605 y.zip", g.id));
    QVERIFY(!belongsTo("C:/x/FW 4xx PPSA28502 y.zip", g.id) && !belongsTo("C:/x/CUSA11111 y.zip", g.id));
}

void TestUploader::statusRejectsJunk()
{
    const ArchiveStatus s = parseStatus("Traceback (most recent call last): boom");
    QVERIFY(!s.ok);
    QVERIFY(!s.error.isEmpty());
}

void TestUploader::guessesKinds()
{
    QTemporaryDir tmp;
    const QString dlcDir = tmp.filePath("The Chant (PPSA03618 01.005.000)");
    QDir().mkpath(dlcDir);
    const QString otherDir = tmp.filePath("PPSA03618 stuff");
    QDir().mkpath(otherDir);
    const QString testDir = tmp.filePath("Phantom Blade Zero (PPSA34579 01.304.642) PRO PSSR fix TEST");
    QDir().mkpath(testDir);
    QCOMPARE(guessKind(tmp.filePath("FW 4xx PPSA28502 Pure Pool Pro (01.011.000) backport files.zip")), DropKind::Backport);
    QCOMPARE(guessKind(tmp.filePath("PS5 PRO 9xx PPSA26344 Ghost (02.002.000) backport files.zip")), DropKind::Backport);
    QCOMPARE(guessKind(tmp.filePath("PPSA34579 PSSR test V3.zip")), DropKind::Test);
    QCOMPARE(guessKind(tmp.filePath("PPSA34299_WWE2K26 DLC_UNLOCK_ALL.zip")), DropKind::Dlc);
    QCOMPARE(guessKind(dlcDir), DropKind::Dlc);
    QCOMPARE(guessKind(testDir), DropKind::Test);
    QCOMPARE(guessKind(otherDir), DropKind::Unknown);
    QCOMPARE(guessKind(tmp.filePath("PPSA12345 something.zip")), DropKind::Unknown);
    QCOMPARE(guessKind(tmp.filePath("no id here backport files.zip")), DropKind::Unknown);
    QCOMPARE(guessKind(tmp.filePath("FW 4xx PPSA28502 readme.txt")), DropKind::Unknown);
}

void TestUploader::titleIds()
{
    QCOMPARE(titleId("C:/x/FW 4xx ppsa28502 Pure.zip"), QString("PPSA28502"));
    QVERIFY(!hasTitleId("C:/x/CUSA12345 game.zip"));
}

void TestUploader::progressLines()
{
    int d = 0, t = 0;
    bool part = false;
    QVERIFY(Runner::parseProgress("[3/10] FW 4xx PPSA28502 Pure Pool Pro.zip", &d, &t, &part));
    QCOMPARE(d, 3); QCOMPARE(t, 10); QVERIFY(!part);
    QVERIFY(Runner::parseProgress("    part 2/5 (10.0 MB)", &d, &t, &part));
    QCOMPARE(d, 2); QCOMPARE(t, 5); QVERIFY(part);
    QVERIFY(!Runner::parseProgress("0 files to upload, 0 B", &d, &t, &part));
    QVERIFY(!Runner::parseProgress("note: [3/10] in the middle", &d, &t, &part));
}

void TestUploader::copiesFilesAndFolders()
{
    QTemporaryDir src, dst;
    QFile f(src.filePath("FW 4xx PPSA00001 Test (01.000.000) backport files.zip"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("hello");
    f.close();
    QString err;
    const QString out = copyInto(f.fileName(), dst.path(), &err);
    QVERIFY2(!out.isEmpty(), qPrintable(err));
    QVERIFY(QFile::exists(out));
    QCOMPARE(QFileInfo(out).size(), 5);
    // already in place: left alone
    QCOMPARE(copyInto(out, dst.path(), &err), out);
    // a folder with a sub-folder
    const QString dir = src.filePath("The Chant (PPSA03618 01.005.000)");
    QDir().mkpath(dir + "/sub");
    QFile g(dir + "/sub/a.bin");
    QVERIFY(g.open(QIODevice::WriteOnly));
    g.write("xyz");
    g.close();
    const QString outDir = copyInto(dir, dst.filePath("dlc"), &err);
    QVERIFY2(!outDir.isEmpty(), qPrintable(err));
    QVERIFY(QFile::exists(outDir + "/sub/a.bin"));
    // missing source
    QVERIFY(copyInto(src.filePath("nope.zip"), dst.path(), &err).isEmpty());
    QVERIFY(!err.isEmpty());
}

void TestUploader::configRoundTrip()
{
    QTemporaryDir root;
    QDir().mkpath(root.filePath("tools"));
    QFile marker(root.filePath("tools/build_site.py"));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.close();
    QVERIFY(ArchiveConfig::isArchiveDir(root.path()));
    QVERIFY(!ArchiveConfig::isArchiveDir(root.filePath("tools")));
    QJsonObject cfg;
    cfg["site_password"] = "abcdefgh";
    cfg["backport_dirs"] = QJsonArray{"C:/a", "C:/b"};
    cfg["keep_me"] = 7;
    QString err;
    QVERIFY2(ArchiveConfig::save(root.path(), cfg, &err), qPrintable(err));
    const QJsonObject back = ArchiveConfig::load(root.path(), &err);
    QCOMPARE(back.value("site_password").toString(), QString("abcdefgh"));
    QCOMPARE(back.value("backport_dirs").toArray().size(), 2);
    QCOMPARE(back.value("keep_me").toInt(), 7);
}

static QString cmdExe() { return QStandardPaths::findExecutable("cmd"); }

void TestUploader::runnerRunsSteps()
{
    if (cmdExe().isEmpty())
        QSKIP("cmd.exe not found");
    Runner r;
    QSignalSpy started(&r, &Runner::stepStarted), lines(&r, &Runner::output), prog(&r, &Runner::progress),
        done(&r, &Runner::finished);
    r.start({{"a", "First", cmdExe(), {"/c", "echo [1/2] one&& echo [2/2] two"}},
             {"b", "Second", cmdExe(), {"/c", "echo ok"}}},
            QDir::tempPath());
    QVERIFY(done.wait(10000));
    QCOMPARE(started.size(), 2);
    QCOMPARE(prog.size(), 2);
    QCOMPARE(done.first().at(0).toBool(), true);
    QVERIFY(!r.running());
}

void TestUploader::runnerStopsOnFailure()
{
    if (cmdExe().isEmpty())
        QSKIP("cmd.exe not found");
    Runner r;
    QSignalSpy started(&r, &Runner::stepStarted), fin(&r, &Runner::stepFinished), done(&r, &Runner::finished);
    r.start({{"a", "Optional", cmdExe(), {"/c", "exit 3"}, true},
             {"b", "Needed", cmdExe(), {"/c", "exit 2"}},
             {"c", "Never", cmdExe(), {"/c", "echo no"}}},
            QDir::tempPath());
    QVERIFY(done.wait(10000));
    QCOMPARE(started.size(), 2);  // "Never" did not run
    QCOMPARE(fin.at(0).at(2).toBool(), false);
    QCOMPARE(done.first().at(0).toBool(), false);
}

void TestUploader::sizes()
{
    QCOMPARE(humanSize(0), QString("-"));
    QCOMPARE(humanSize(512), QString("512 B"));
    QCOMPARE(humanSize(1062000000LL), QString("1.0 GB"));
    QCOMPARE(stateText("ready"), QString("In LinkVault"));
}

QTEST_GUILESS_MAIN(TestUploader)
#include "tst_uploader.moc"
