// Clicks through the links window against the real tools/ps4_entry.py, on a throwaway archive list.
#include "LinksDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QDropEvent>
#include <QtTest>

class TestLinks : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void addRenameRemove();
    void refusals();
    void notAddedYet();
    void dropsFiles();
    void linkForConfirmed();
    void addsToPs4();
    void movesBothWays();
    void closesWhileWorking();
    void sameNameRows();

private:
    QString file(const QString& name, const QByteArray& data)
    {
        QFile f(m_tmp->filePath(name));
        if (f.open(QIODevice::WriteOnly))
            f.write(data);
        return f.fileName();
    }
    QJsonObject savedGame() const
    {
        QFile f(m_tmp->filePath("private/games.json"));
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(f.readAll()).object().value("games").toArray().first().toObject();
    }
    std::unique_ptr<LinksDialog> open()
    {
        ArchiveGame g;
        g.id = "CUSA26605";
        g.title = "The Pedestrian";
        auto d = std::make_unique<LinksDialog>(g, m_python, m_tmp->filePath("tools/ps4_entry.py"));
        d->show();
        return d;
    }
    static QPushButton* btn(QDialog* d, const QString& text)
    {
        for (QPushButton* b : d->findChildren<QPushButton*>())
            if (b->text() == text)
                return b;
        return nullptr;
    }
    static QString note(QDialog* d) { return d->findChild<QLabel*>("linkNote")->text(); }
    static void add(QDialog* d, const QString& name, const QString& what)
    {
        QTRY_VERIFY_WITH_TIMEOUT(btn(d, "Done")->isEnabled(), 20000);
        d->findChild<QLineEdit*>("linkName")->setText(name);
        d->findChild<QLineEdit*>("linkWhat")->setText(what);
        QVERIFY(btn(d, "Add")->isEnabled());
        QTest::mouseClick(btn(d, "Add"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(btn(d, "Done")->isEnabled(), 20000);
    }

    static void pickTab(QDialog* d, const QString& tab) { d->findChild<QComboBox*>("linkTab")->setCurrentText(tab); }
    QJsonArray reports(const QString& name) const
    {
        QFile f(m_tmp->filePath("private/compat.json"));
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(f.readAll()).object().value(name).toArray();
    }
    void answer(QMessageBox::StandardButton b)
    {
        QTimer::singleShot(200, this, [b] {
            auto* q = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(q);
            q->button(b)->click();
        });
    }

    QString m_python;
    std::unique_ptr<QTemporaryDir> m_tmp;
};

void TestLinks::initTestCase()
{
    m_python = QStandardPaths::findExecutable("python");
    if (m_python.isEmpty())
        QSKIP("Python is not installed");
}

void TestLinks::init()
{
    m_tmp = std::make_unique<QTemporaryDir>();
    QDir root(m_tmp->path());
    QVERIFY(root.mkpath("tools") && root.mkpath("private"));
    for (const QFileInfo& f : QDir(TOOLS_DIR).entryInfoList({"*.py"}, QDir::Files))
        QVERIFY(QFile::copy(f.filePath(), root.filePath("tools/" + f.fileName())));
    file("private/games.json", R"({"games": [{"id": "CUSA26605", "title": "The Pedestrian", "builds": [], "tests": [
        {"file": "PS4 5.05 CUSA26605 The Pedestrian (01.01) backport files.zip", "viking": "", "vault": "", "size": 0,
         "status": "Waiting for testing", "version": "01.01", "target": "PS4 5.05+", "label": "backport files"}]}]})");
}

void TestLinks::addRenameRemove()
{
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    QCOMPARE(list->topLevelItemCount(), 0);  // the empty place on the site is not a link
    QVERIFY(!d->changed());
    QVERIFY(!btn(d.get(), "Add")->isEnabled());

    QVERIFY(QDir(m_tmp->path()).mkpath("other"));
    const QString a = file("my files.zip", "one"), a2 = file("other/my files.zip", "two"), b = file("restore.bin", "two");
    add(d.get(), "Backport 1", a);
    add(d.get(), "Backport 2", a);  // the same file again
    QVERIFY2(note(d.get()).contains("already under PS4 backport tests"), qPrintable(note(d.get())));
    add(d.get(), "Backport 2", a2);
    add(d.get(), QString::fromUtf8("-Original files \xC3\xA4"), QDir::toNativeSeparators(b));
    QCOMPARE(list->topLevelItemCount(), 3);
    QCOMPARE(list->topLevelItem(0)->text(0), QString("Backport 1"));
    QCOMPARE(list->topLevelItem(2)->text(0), QString::fromUtf8("-Original files \xC3\xA4"));
    QVERIFY(d->changed());
    QVERIFY(d->findChild<QLineEdit*>("linkName")->text().isEmpty());

    list->setCurrentItem(list->topLevelItem(1));
    QTimer::singleShot(200, this, [] {
        auto* in = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        QVERIFY(in);
        QCOMPARE(in->textValue(), QString("Backport 2"));
        in->setTextValue("DLC test");
        in->accept();
    });
    QTest::mouseClick(btn(d.get(), "Rename..."), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItem(1) ? list->topLevelItem(1)->text(0) : QString(), QString("DLC test"), 20000);

    list->setCurrentItem(list->topLevelItem(0));
    QTimer::singleShot(200, this, [] {
        auto* q = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        QVERIFY(q);
        q->button(QMessageBox::Yes)->click();
    });
    QTest::mouseClick(btn(d.get(), "Remove"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 2, 20000);

    const QJsonArray tests = savedGame().value("tests").toArray();
    QCOMPARE(tests.size(), 2);
    QCOMPARE(tests[0].toObject().value("label").toString(), QString("DLC test"));
    QCOMPARE(tests[0].toObject().value("file").toString(), QString("my files (Backport 2).zip"));
    QCOMPARE(tests[1].toObject().value("version").toString(), QString("01.01"));
    QVERIFY(QFile::exists(a));  // removing a link never deletes the file
}

void TestLinks::refusals()
{
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    add(d.get(), "Backport 1", file("a.zip", "one"));
    add(d.get(), "backport 1", file("b.zip", "two"));
    QVERIFY2(note(d.get()).contains("already has a link called"), qPrintable(note(d.get())));
    // What was typed stays, so only the name needs changing.
    QCOMPARE(d->findChild<QLineEdit*>("linkName")->text(), QString("backport 1"));
    add(d.get(), "Gone", m_tmp->filePath("nope.zip"));
    QVERIFY2(note(d.get()).startsWith("File not found"), qPrintable(note(d.get())));
    add(d.get(), "Other host", "https://example.com/a.zip");
    QVERIFY2(note(d.get()).contains("VikingFile link"), qPrintable(note(d.get())));
    add(d.get(), "Game", file("EP2236-CUSA26605_00-X-A0100-V0100.pkg", "one"));
    QVERIFY2(note(d.get()).contains("Full base game"), qPrintable(note(d.get())));
    QCOMPARE(list->topLevelItemCount(), 1);
}

void TestLinks::notAddedYet()
{
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    d->findChild<QLineEdit*>("linkName")->setText("Backport 1");
    d->findChild<QLineEdit*>("linkWhat")->setText("https://vikingfile.com/f/x");
    QTimer::singleShot(200, this, [] {
        auto* q = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        QVERIFY(q);
        q->button(QMessageBox::No)->click();
    });
    QTest::keyClick(d.get(), Qt::Key_Escape);
    QVERIFY(d->isVisible());
    d->findChild<QLineEdit*>("linkWhat")->clear();
    QTest::mouseClick(btn(d.get(), "Done"), Qt::LeftButton);
    QVERIFY(!d->isVisible());
}

void TestLinks::dropsFiles()
{
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    auto *name = d->findChild<QLineEdit*>("linkName"), *what = d->findChild<QLineEdit*>("linkWhat");
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    const QString a = file("one.zip", "one"), b = file("two.zip", "two");
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(a), QUrl::fromLocalFile(b)});
    QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(d.get(), &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(d.get(), &drop);
    QCOMPARE(what->text(), QDir::toNativeSeparators(a));
    QVERIFY(name->text().isEmpty());  // the name is always the user's own
    QVERIFY2(note(d.get()).contains("1 more"), qPrintable(note(d.get())));
    name->setText("Backport 1");
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(what->text(), QDir::toNativeSeparators(b), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    name->setText("DLC test");
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 2, 20000);
    QVERIFY(what->text().isEmpty());
}

// Confirmed first, link later: under PS4 the app asks, and only a Yes puts the file on the confirmed entry.
void TestLinks::linkForConfirmed()
{
    file("private/games.json", R"({"games": [{"id": "CUSA26605", "title": "The Pedestrian", "tests": [], "builds": [
        {"file": "PS4 5.05 CUSA26605 The Pedestrian (01.01) backport files.zip", "viking": "", "vault": "", "size": 0,
         "version": "01.01", "tier": "PS4 5.05+"}]}]})");
    file("private/compat.json", R"({"PS4 5.05 CUSA26605 The Pedestrian (01.01) backport files.zip": [{"fw": "5.05"}]})");
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 1, 20000);
    QCOMPARE(d->findChild<QComboBox*>("linkTab")->currentText(), QString("PS4"));
    answer(QMessageBox::No);
    add(d.get(), "Restore files", file("restore.zip", "zero"));
    QCOMPARE(savedGame().value("builds").toArray().size(), 2);
    list->setCurrentItem(list->topLevelItem(1));
    answer(QMessageBox::Yes);
    QTest::mouseClick(btn(d.get(), "Remove"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 1, 20000);
    pickTab(d.get(), "PS4 backport tests");  // no question
    add(d.get(), "DLC test", file("dlc.zip", "one"));
    QCOMPARE(savedGame().value("tests").toArray().size(), 1);
    pickTab(d.get(), "PS4");
    answer(QMessageBox::Yes);
    add(d.get(), "Backport files V2", file("b.zip", "two"));
    const QJsonArray builds = savedGame().value("builds").toArray();
    QCOMPARE(builds.size(), 1);
    QCOMPARE(builds[0].toObject().value("file").toString(), QString("b.zip"));
    QCOMPARE(builds[0].toObject().value("label").toString(), QString("Backport files V2"));
    QCOMPARE(builds[0].toObject().value("tier").toString(), QString("PS4 5.05+"));
    QCOMPARE(reports("b.zip").size(), 1);
    add(d.get(), "Backport 3", file("c.zip", "three"));  // nothing is waiting any more, so no question
    QCOMPARE(savedGame().value("builds").toArray().size(), 2);
}

void TestLinks::addsToPs4()
{
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    auto* fw = d->findChild<QLineEdit*>("linkFw");
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    QCOMPARE(d->findChild<QComboBox*>("linkTab")->currentText(), QString("PS4 backport tests"));
    QVERIFY(!fw->isVisible());

    // Nobody tested it: no report, and the game keeps its place under the tests.
    pickTab(d.get(), "PS4");
    QVERIFY(fw->isVisible());
    add(d.get(), "Restore files", file("restore.zip", "one"));
    QCOMPARE(list->topLevelItem(0)->text(3), QString("PS4"));
    QCOMPARE(savedGame().value("builds").toArray()[0].toObject().value("tier").toString(), QString("PS4 5.05+"));
    QCOMPARE(savedGame().value("tests").toArray().size(), 1);
    QCOMPARE(reports("restore.zip").size(), 0);

    // Tested: the report is kept, and the empty place under the tests goes.
    d->findChild<QLineEdit*>("linkName")->setText("Backport 1");
    d->findChild<QLineEdit*>("linkWhat")->setText(file("b.zip", "two"));
    fw->setText("5.");
    QVERIFY(!btn(d.get(), "Add")->isEnabled());
    fw->setText("5.05");
    add(d.get(), "Backport 1", file("b.zip", "two"));
    QCOMPARE(savedGame().value("builds").toArray().size(), 2);
    QCOMPARE(savedGame().value("tests").toArray().size(), 0);
    QCOMPARE(reports("b.zip")[0].toObject().value("fw").toString(), QString("5.05"));
    QCOMPARE(reports("b.zip")[0].toObject().value("console").toString(), QString("PS4"));
    QVERIFY(fw->text().isEmpty());

    // With only untested links left, the game has its place under the tests again.
    list->setCurrentItem(list->topLevelItem(1));
    answer(QMessageBox::Yes);
    QTest::mouseClick(btn(d.get(), "Remove"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(savedGame().value("tests").toArray().size(), 1, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    QCOMPARE(list->topLevelItemCount(), 1);
    QCOMPARE(reports("b.zip").size(), 0);

    add(d.get(), "Backport 1", m_tmp->filePath("b.zip"));
    add(d.get(), "Again", m_tmp->filePath("b.zip"));
    QVERIFY2(note(d.get()).contains("already under PS4 as"), qPrintable(note(d.get())));
}

void TestLinks::movesBothWays()
{
    file("private/config.json", "{}");
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    auto* move = d->findChild<QPushButton*>("moveLink");
    add(d.get(), "Backport 1", file("a.zip", "one"));
    add(d.get(), "Backport 2", file("b.zip", "two"));
    QVERIFY(!move->isEnabled());
    list->setCurrentItem(list->topLevelItem(1));
    QCOMPARE(move->text(), QString("Move to PS4..."));
    QTimer::singleShot(200, this, [] {
        QWidget* w = QApplication::activeModalWidget();
        QVERIFY(w);
        auto* fw = w->findChild<QLineEdit*>();
        auto* ok = w->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        fw->setText("6.7");
        QVERIFY(!ok->isEnabled());
        fw->setText("6.72");
        w->findChild<QComboBox*>()->setCurrentText("PS4 Pro");
        ok->click();
    });
    QTest::mouseClick(move, Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(savedGame().value("builds").toArray().size(), 1, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    QCOMPARE(list->topLevelItem(0)->text(0), QString("Backport 2"));
    QCOMPARE(list->topLevelItem(0)->text(3), QString("PS4"));
    QCOMPARE(savedGame().value("tests").toArray().size(), 1);
    QCOMPARE(reports("b.zip")[0].toObject().value("fw").toString(), QString("6.72"));
    QCOMPARE(reports("b.zip")[0].toObject().value("console").toString(), QString("PS4 Pro"));

    list->setCurrentItem(list->topLevelItem(0));
    QCOMPARE(move->text(), QString("Move to PS4 backport tests"));
    answer(QMessageBox::Yes);
    QTest::mouseClick(move, Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(savedGame().value("tests").toArray().size(), 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    QCOMPARE(savedGame().value("builds").toArray().size(), 0);
    QCOMPARE(reports("b.zip").size(), 0);
    const QJsonObject back = savedGame().value("tests").toArray()[1].toObject();
    QCOMPARE(back.value("label").toString(), QString("Backport 2"));
    QCOMPARE(back.value("target").toString(), QString("PS4 5.05+"));
    QVERIFY(!back.contains("tier"));
}

// A scanned ZIP can carry the same words as a typed name: Remove takes the selected row, not the first match.
void TestLinks::sameNameRows()
{
    file("private/config.json", "{}");
    file("private/games.json", R"({"games": [{"id": "CUSA26605", "title": "The Pedestrian", "builds": [], "tests": [
        {"file": "typed.zip", "label": "Backport files", "named": true, "viking": "https://vikingfile.com/f/A", "size": 1, "version": "01.01", "target": "PS4 5.05+"},
        {"file": "scanned.zip", "label": "backport files", "viking": "https://vikingfile.com/f/B", "size": 1, "version": "01.01", "target": "PS4 5.05+"}]}]})");
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    list->setCurrentItem(list->topLevelItem(1));
    QTimer::singleShot(200, this, [] {
        auto* q = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        QVERIFY(q);
        q->button(QMessageBox::Yes)->click();
    });
    QTest::mouseClick(btn(d.get(), "Remove"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 1, 20000);
    QCOMPARE(list->topLevelItem(0)->text(1), QString("typed.zip"));
}

void TestLinks::closesWhileWorking()
{
    // Closed while it only reads the list: no question, nothing reported as changed.
    file("tools/ps4_entry.py", "import time\ntime.sleep(60)\n");
    auto r = open();
    QVERIFY(!r->findChild<QLineEdit*>("linkName")->isEnabled());
    r->reject();
    QVERIFY(!r->isVisible() && !r->changed() && !r->stopped());

    file("tools/ps4_entry.py", "import sys, time\ntime.sleep(60 if 'link' in sys.argv else 0)\nprint('[]')\n");
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(btn(d.get(), "Done")->isEnabled(), 20000);
    d->findChild<QLineEdit*>("linkName")->setText("Backport 1");
    d->findChild<QLineEdit*>("linkWhat")->setText("x");
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    auto answer = [this](QMessageBox::StandardButton b) {
        QTimer::singleShot(200, this, [b] {
            auto* q = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(q);
            q->button(b)->click();
        });
    };
    answer(QMessageBox::No);
    d->reject();
    QVERIFY(d->isVisible());
    answer(QMessageBox::Yes);
    QElapsedTimer t;
    t.start();
    d->reject();
    QVERIFY(!d->isVisible());
    QVERIFY(t.elapsed() < 5000);
    QVERIFY(d->stopped() && !d->changed());
}

int main(int argc, char* argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");  // nothing on the screen, and nobody's typing ends up in the test
    QApplication app(argc, argv);
    TestLinks t;
    return QTest::qExec(&t, argc, argv);
}
#include "tst_links.moc"
