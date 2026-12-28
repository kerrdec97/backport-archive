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
#include <QProcess>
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
    void ticksRows();
    void attachesToRow();
    void keepsPickedRow();
    void addRenameRemove();
    void refusals();
    void replacesLink();
    void notAddedYet();
    void dropsFiles();
    void linkForConfirmed();
    void addsToPs4();
    void movesBothWays();
    void failedTick();
    void closesWhileWorking();
    void closesAfterTick();
    void sameNameRows();

private:
    QString file(const QString& name, const QByteArray& data)
    {
        QFile f(m_tmp->filePath(name));
        if (f.open(QIODevice::WriteOnly))
            f.write(data);
        return f.fileName();
    }
    QJsonObject json(const QString& name) const
    {
        QFile f(m_tmp->filePath("private/" + name));
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    }
    QJsonObject savedGame() const { return json("games.json").value("games").toArray().first().toObject(); }
    QJsonArray tests() const { return savedGame().value("tests").toArray(); }
    QJsonArray builds() const { return savedGame().value("builds").toArray(); }
    QJsonArray reports(const QString& name) const { return json("compat.json").value(name).toArray(); }
    QJsonArray shown(const char* tab) const { return savedGame().value("show").toObject().value(tab).toArray(); }
    // Opened and read: the four fixed rows are there.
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
    static QLineEdit* name(QDialog* d) { return d->findChild<QLineEdit*>("linkName"); }
    static QLineEdit* what(QDialog* d) { return d->findChild<QLineEdit*>("linkWhat"); }
    static QTreeWidgetItem* row(QDialog* d, const QString& name)
    {
        const auto hits = d->findChild<QTreeWidget*>()->findItems(name, Qt::MatchExactly);
        return hits.isEmpty() ? nullptr : hits.first();
    }
    static QStringList ticks(QDialog* d)
    {
        QStringList out;
        auto* list = d->findChild<QTreeWidget*>();
        for (int i = 0; i < list->topLevelItemCount(); ++i)
            if (list->topLevelItem(i)->checkState(0) == Qt::Checked)
                out << list->topLevelItem(i)->text(0);
        return out;
    }
    // Rename... is only usable when nothing runs; Done also during a tick.
    static bool idle(QDialog* d) { return d->findChild<QProcess*>() == nullptr && btn(d, "Done")->isEnabled(); }
    static void add(QDialog* d, const QString& n, const QString& w)
    {
        QTRY_VERIFY_WITH_TIMEOUT(idle(d), 20000);
        name(d)->setText(n);
        what(d)->setText(w);
        QVERIFY(btn(d, "Add")->isEnabled());
        QTest::mouseClick(btn(d, "Add"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(idle(d), 20000);
    }
    static void pickTab(QDialog* d, const QString& tab) { QTest::mouseClick(btn(d, tab), Qt::LeftButton); }
    static void select(QDialog* d, const QString& n)
    {
        QVERIFY2(row(d, n), qPrintable(n));
        auto* list = d->findChild<QTreeWidget*>();
        const QRect r = list->visualItemRect(row(d, n));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(list->columnWidth(0) + 40, r.center().y()));
        QCOMPARE(list->currentItem(), row(d, n));
    }
    // A real click on the box, as the user does it.
    static void clickBox(QDialog* d, const QString& n)
    {
        auto* list = d->findChild<QTreeWidget*>();
        const QRect r = list->visualItemRect(row(d, n));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 12, r.center().y()));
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
    file("private/config.json", "{}");
    file("private/games.json", R"({"games": [{"id": "CUSA26605", "title": "The Pedestrian", "builds": [], "tests": [],
        "originals": {"base": "01.00", "update": "01.01"}, "ps4": {"version": "01.01", "target": "PS4 5.05+"}}]})");
}

void TestLinks::ticksRows()
{
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 4, 20000);
    QCOMPARE(row(d.get(), "Base")->text(1), QString("Version 01.00, no download"));
    QCOMPARE(row(d.get(), "Update")->text(1), QString("Version 01.01, no download"));
    QCOMPARE(row(d.get(), "Update and backport")->text(1), QString("No link yet"));
    QCOMPARE(ticks(d.get()), QStringList());
    QVERIFY(!d->changed());

    // Three clicks right after each other: every one is saved.
    clickBox(d.get(), "Base");
    clickBox(d.get(), "Update");
    clickBox(d.get(), "Update and backport");
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()) && tests().size() == 1, 20000);
    QCOMPARE(ticks(d.get()), QStringList({"Base", "Update", "Update and backport"}));
    QCOMPARE(shown("tests"), QJsonArray({"base", "update"}));
    QCOMPARE(tests()[0].toObject().value("label").toString(), QString("Update and backport"));
    QCOMPARE(tests()[0].toObject().value("version").toString(), QString("01.01"));
    QCOMPARE(name(d.get())->text(), QString("Update and backport"));  // ready for its link
    QVERIFY2(note(d.get()).contains("Link coming soon"), qPrintable(note(d.get())));
    QVERIFY(d->changed());

    // The other tab has ticks of its own.
    pickTab(d.get(), "PS4");
    QCOMPARE(ticks(d.get()), QStringList());
    QVERIFY(name(d.get())->text().isEmpty());
    clickBox(d.get(), "Base");
    QTRY_COMPARE_WITH_TIMEOUT(shown("ps4"), QJsonArray({"base"}), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);

    pickTab(d.get(), "PS4 backport tests");
    clickBox(d.get(), "Update");
    clickBox(d.get(), "Update and backport");
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()) && tests().isEmpty(), 20000);
    QCOMPARE(ticks(d.get()), QStringList({"Base"}));
    QCOMPARE(shown("tests"), QJsonArray({"base"}));
    QVERIFY(name(d.get())->text().isEmpty());

    // Opened again: the same ticks.
    auto e = open();
    QTRY_COMPARE_WITH_TIMEOUT(ticks(e.get()), QStringList({"Base"}), 20000);
}

// Pick the row, give the file, press Add: it is ticked and has the row's name.
void TestLinks::attachesToRow()
{
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(row(d.get(), "Backport"), 20000);
    select(d.get(), "Backport");
    QCOMPARE(name(d.get())->text(), QString("Backport"));
    QVERIFY(!btn(d.get(), "Remove link")->isEnabled());
    what(d.get())->setText(file("a.zip", "one"));
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(row(d.get(), "Backport")->text(1) == "a.zip" && idle(d.get()), 20000);
    QCOMPARE(ticks(d.get()), QStringList({"Backport"}));
    QCOMPARE(d->findChild<QTreeWidget*>()->topLevelItemCount(), 4);
    QVERIFY(name(d.get())->text().isEmpty() && what(d.get())->text().isEmpty());

    // Not shown for now: the link stays, and comes back with the tick.
    clickBox(d.get(), "Backport");
    QTRY_VERIFY_WITH_TIMEOUT(tests()[0].toObject().value("hidden").toBool() && idle(d.get()), 20000);
    QCOMPARE(row(d.get(), "Backport")->text(1), QString("a.zip"));
    clickBox(d.get(), "Backport");
    QTRY_VERIFY_WITH_TIMEOUT(!tests()[0].toObject().contains("hidden") && idle(d.get()), 20000);

    // Without its link the row stays ticked and waits for the next one.
    select(d.get(), "Backport");
    answer(QMessageBox::Yes);
    QTest::mouseClick(btn(d.get(), "Remove link"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(row(d.get(), "Backport")->text(1), QString("No link yet"), 20000);
    QCOMPARE(ticks(d.get()), QStringList({"Backport"}));
    QCOMPARE(name(d.get())->text(), QString("Backport"));
}

// Ticking and saving never changes which row a chosen file goes to.
void TestLinks::keepsPickedRow()
{
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(row(d.get(), "Backport"), 20000);
    clickBox(d.get(), "Backport");
    clickBox(d.get(), "Update and backport");
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    QCOMPARE(name(d.get())->text(), QString("Update and backport"));  // the last one ticked
    select(d.get(), "Backport");
    select(d.get(), "Update and backport");
    what(d.get())->setText(file("ub.zip", "one"));
    clickBox(d.get(), "Base");
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    QCOMPARE(name(d.get())->text(), QString("Update and backport"));
    clickBox(d.get(), "Backport");
    clickBox(d.get(), "Backport");  // off and on again
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    QCOMPARE(ticks(d.get()), QStringList({"Base", "Backport", "Update and backport"}));
    QCOMPARE(name(d.get())->text(), QString("Update and backport"));
    pickTab(d.get(), "PS4");
    pickTab(d.get(), "PS4 backport tests");
    QCOMPARE(name(d.get())->text(), QString("Update and backport"));
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(row(d.get(), "Update and backport")->text(1), QString("ub.zip"), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    QCOMPARE(row(d.get(), "Backport")->text(1), QString("No link yet"));
    QCOMPARE(name(d.get())->text(), QString("Backport"));  // the one that still waits

    // Half a name typed while a tick is being saved stays.
    name(d.get())->setText("Backp");
    clickBox(d.get(), "Update");
    name(d.get())->setText("Backport");
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    QCOMPARE(name(d.get())->text(), QString("Backport"));
}

// Links under any other name are rows of their own below the four.
void TestLinks::addRenameRemove()
{
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 4, 20000);
    QVERIFY(!btn(d.get(), "Add")->isEnabled());

    QVERIFY(QDir(m_tmp->path()).mkpath("other"));
    const QString a = file("my files.zip", "one"), a2 = file("other/my files.zip", "two"), b = file("restore.bin", "two");
    add(d.get(), "Backport 1", a);
    add(d.get(), "Backport 2", a);  // the same file again
    QVERIFY2(note(d.get()).contains("already under PS4 backport tests"), qPrintable(note(d.get())));
    add(d.get(), "Backport 2", a2);
    add(d.get(), QString::fromUtf8("-Original files \xC3\xA4"), QDir::toNativeSeparators(b));
    QCOMPARE(list->topLevelItemCount(), 7);
    QCOMPARE(ticks(d.get()), QStringList({"Backport 1", "Backport 2", QString::fromUtf8("-Original files \xC3\xA4")}));
    QVERIFY(d->changed());
    QVERIFY(name(d.get())->text().isEmpty());

    select(d.get(), "Backport 2");
    QTimer::singleShot(200, this, [] {
        auto* in = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        QVERIFY(in);
        QCOMPARE(in->textValue(), QString("Backport 2"));
        in->setTextValue("DLC test");
        in->accept();
    });
    QTest::mouseClick(btn(d.get(), "Rename..."), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(row(d.get(), "DLC test") && idle(d.get()), 20000);

    select(d.get(), "Backport 1");
    answer(QMessageBox::Yes);
    QTest::mouseClick(btn(d.get(), "Remove link"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 6, 20000);

    QCOMPARE(tests().size(), 2);
    QCOMPARE(tests()[0].toObject().value("label").toString(), QString("DLC test"));
    QCOMPARE(tests()[0].toObject().value("file").toString(), QString("my files (Backport 2).zip"));
    QCOMPARE(tests()[1].toObject().value("version").toString(), QString("01.01"));
    QVERIFY(QFile::exists(a));  // removing a link never deletes the file
}

void TestLinks::refusals()
{
    auto d = open();
    add(d.get(), "Gone", m_tmp->filePath("nope.zip"));
    QVERIFY2(note(d.get()).startsWith("File not found"), qPrintable(note(d.get())));
    QCOMPARE(name(d.get())->text(), QString("Gone"));  // what was typed stays
    add(d.get(), "Other host", "https://example.com/a.zip");
    QVERIFY2(note(d.get()).contains("VikingFile link"), qPrintable(note(d.get())));
    add(d.get(), "Base", file("a.zip", "one"));
    QVERIFY2(note(d.get()).contains("version only"), qPrintable(note(d.get())));
    QCOMPARE(tests().size(), 0);

    const QString pkg = file("EP2236-CUSA11111_00-X-A0100-V0100.pkg", "one");
    const qint64 size = (1LL << 32) + 123;
    QVERIFY(QFile::resize(pkg, size));
    add(d.get(), "Game", pkg);
    QCOMPARE(tests().size(), 1);
    QCOMPARE(tests()[0].toObject().value("size").toInteger(), size);

    // A full download has no separate update to tick.
    file("private/games.json", R"({"games": [{"id": "CUSA26605", "title": "The Pedestrian", "builds": [], "tests": [],
        "originals": {"base": "01.53", "update": ""}, "ps4": {"version": "01.53", "target": "PS4 5.05+"}}]})");
    auto e = open();
    QTRY_VERIFY_WITH_TIMEOUT(row(e.get(), "Update"), 20000);
    clickBox(e.get(), "Update");
    QCOMPARE(ticks(e.get()), QStringList());
    QVERIFY(idle(e.get()));
}

void TestLinks::replacesLink()
{
    auto d = open();
    add(d.get(), "Backport", file("a.zip", "one"));
    answer(QMessageBox::No);
    add(d.get(), "backport", file("b.zip", "two"));
    QCOMPARE(tests()[0].toObject().value("file").toString(), QString("a.zip"));
    QCOMPARE(what(d.get())->text(), m_tmp->filePath("b.zip"));
    answer(QMessageBox::Yes);
    add(d.get(), "backport", m_tmp->filePath("b.zip"));
    QCOMPARE(tests().size(), 1);
    QCOMPARE(tests()[0].toObject().value("file").toString(), QString("b.zip"));
    QCOMPARE(tests()[0].toObject().value("label").toString(), QString("Backport"));
}

void TestLinks::notAddedYet()
{
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    name(d.get())->setText("Backport 1");
    what(d.get())->setText("https://vikingfile.com/f/x");
    answer(QMessageBox::No);
    QTest::keyClick(d.get(), Qt::Key_Escape);
    QVERIFY(d->isVisible());
    what(d.get())->clear();
    QTest::mouseClick(btn(d.get(), "Done"), Qt::LeftButton);
    QVERIFY(!d->isVisible());
}

void TestLinks::dropsFiles()
{
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 4, 20000);
    const QString a = file("one.zip", "one"), b = file("two.zip", "two");
    auto drop = [&](const QStringList& files, QPoint at) {
        QMimeData mime;
        QList<QUrl> urls;
        for (const QString& f : files)
            urls << QUrl::fromLocalFile(f);
        mime.setUrls(urls);
        QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(d.get(), &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent e(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(d.get(), &e);
    };
    auto on = [&](const QString& n) { return list->viewport()->mapTo(d.get(), list->visualItemRect(row(d.get(), n)).center()); };

    // On Base: said why not, nothing waits. On a row: it is for that row.
    drop({a}, on("Base"));
    QVERIFY2(note(d.get()).contains("without a download"), qPrintable(note(d.get())));
    QVERIFY(what(d.get())->text().isEmpty());
    drop({a, b}, on("Update and backport"));
    QCOMPARE(what(d.get())->text(), QDir::toNativeSeparators(a));
    QCOMPARE(name(d.get())->text(), QString("Update and backport"));
    QVERIFY2(note(d.get()).contains("1 more"), qPrintable(note(d.get())));
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(what(d.get())->text(), QDir::toNativeSeparators(b), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    QVERIFY(name(d.get())->text().isEmpty());  // the next one needs a name
    name(d.get())->setText("DLC test");
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 5, 20000);
    QVERIFY(what(d.get())->text().isEmpty());
    drop({file("three.zip", "three")}, QPoint(20, 20));  // anywhere else in the window
    QVERIFY(name(d.get())->text().isEmpty() && !what(d.get())->text().isEmpty());
    // A second one on a row while the first still waits: it says so, and gets that row on its turn.
    drop({file("four.zip", "four")}, on("Backport"));
    QVERIFY2(note(d.get()).contains("four.zip waits"), qPrintable(note(d.get())));
    QVERIFY(name(d.get())->text().isEmpty());
    name(d.get())->setText("Restore files");
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()) && what(d.get())->text().endsWith("four.zip"), 20000);
    QCOMPARE(name(d.get())->text(), QString("Backport"));
}

// Confirmed first, link later: the window opens on PS4 with that row ready, and its report stays.
void TestLinks::linkForConfirmed()
{
    file("private/games.json", R"({"games": [{"id": "CUSA26605", "title": "The Pedestrian", "tests": [], "builds": [
        {"file": "CUSA26605 Update and backport on PS4", "label": "Update and backport", "named": true, "viking": "", "vault": "", "size": 0,
         "version": "01.01", "tier": "PS4 5.05+"}]}]})");
    file("private/compat.json", R"({"CUSA26605 Update and backport on PS4": [{"fw": "5.05", "console": "PS4", "result": "Works"}]})");
    auto d = open();
    QTRY_COMPARE_WITH_TIMEOUT(ticks(d.get()), QStringList({"Update and backport"}), 20000);
    QVERIFY(btn(d.get(), "PS4")->isChecked());
    QCOMPARE(row(d.get(), "Update and backport")->text(3), QString("PS4 5.05"));
    QCOMPARE(name(d.get())->text(), QString("Update and backport"));
    add(d.get(), "Restore files", file("restore.zip", "zero"));
    QCOMPARE(builds().size(), 2);
    QCOMPARE(reports("restore.zip").size(), 0);
    add(d.get(), "Update and backport", file("b.zip", "two"));
    QCOMPARE(builds().size(), 2);
    QCOMPARE(builds()[0].toObject().value("file").toString(), QString("b.zip"));
    QCOMPARE(builds()[0].toObject().value("tier").toString(), QString("PS4 5.05+"));
    QCOMPARE(reports("b.zip").size(), 1);
    QVERIFY(!json("compat.json").contains("CUSA26605 Update and backport on PS4"));
}

void TestLinks::addsToPs4()
{
    auto d = open();
    auto* fw = d->findChild<QLineEdit*>("linkFw");
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    QVERIFY(btn(d.get(), "PS4 backport tests")->isChecked());
    QVERIFY(!fw->isVisible());

    // Nobody tested it: no report.
    pickTab(d.get(), "PS4");
    QVERIFY(fw->isVisible());
    add(d.get(), "Restore files", file("restore.zip", "one"));
    QVERIFY(row(d.get(), "Restore files")->text(3).isEmpty());
    QCOMPARE(builds()[0].toObject().value("tier").toString(), QString("PS4 5.05+"));
    QCOMPARE(reports("restore.zip").size(), 0);

    // Tested: the report is kept with it.
    name(d.get())->setText("Backport");
    what(d.get())->setText(file("b.zip", "two"));
    fw->setText("5.");
    QVERIFY(!btn(d.get(), "Add")->isEnabled());
    fw->setText("5.05");
    add(d.get(), "Backport", file("b.zip", "two"));
    QCOMPARE(row(d.get(), "Backport")->text(3), QString("PS4 5.05"));
    QCOMPARE(reports("b.zip")[0].toObject().value("fw").toString(), QString("5.05"));
    QVERIFY(fw->text().isEmpty());
    QCOMPARE(tests().size(), 0);

    select(d.get(), "Backport");
    answer(QMessageBox::Yes);
    QTest::mouseClick(btn(d.get(), "Remove link"), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()) && row(d.get(), "Backport")->text(1) == "No link yet", 20000);
    QCOMPARE(reports("b.zip").size(), 0);
    add(d.get(), "Backport", m_tmp->filePath("b.zip"));
    add(d.get(), "Again", m_tmp->filePath("b.zip"));
    QVERIFY2(note(d.get()).contains("already under PS4 as"), qPrintable(note(d.get())));
}

void TestLinks::movesBothWays()
{
    auto d = open();
    auto* move = d->findChild<QPushButton*>("moveLink");
    add(d.get(), "Update and backport", file("a.zip", "one"));
    QVERIFY(!move->isEnabled());
    select(d.get(), "Update and backport");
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
    QTRY_VERIFY_WITH_TIMEOUT(builds().size() == 1 && idle(d.get()), 20000);
    QCOMPARE(tests().size(), 0);
    QCOMPARE(row(d.get(), "Update and backport")->text(1), QString("No link yet"));
    pickTab(d.get(), "PS4");
    QCOMPARE(ticks(d.get()), QStringList({"Update and backport"}));
    QCOMPARE(row(d.get(), "Update and backport")->text(3), QString("PS4 Pro 6.72"));
    QCOMPARE(reports("a.zip")[0].toObject().value("console").toString(), QString("PS4 Pro"));

    select(d.get(), "Update and backport");
    QCOMPARE(move->text(), QString("Move to PS4 backport tests"));
    answer(QMessageBox::Yes);
    QTest::mouseClick(move, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(tests().size() == 1 && idle(d.get()), 20000);
    QCOMPARE(builds().size(), 0);
    QCOMPARE(reports("a.zip").size(), 0);
    const QJsonObject back = tests()[0].toObject();
    QCOMPARE(back.value("label").toString(), QString("Update and backport"));
    QCOMPARE(back.value("target").toString(), QString("PS4 5.05+"));
    QVERIFY(!back.contains("tier"));
}

// A tick that was not saved goes back to what is saved, and says why.
void TestLinks::failedTick()
{
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(row(d.get(), "Base"), 20000);
    file("tools/ps4_entry.py", "import sys\nif 'tick' in sys.argv: sys.exit('ERROR: disk full')\n"
                               "print('[{\"tab\": \"tests\", \"kind\": \"base\", \"name\": \"Base\", \"version\": \"01.00\", \"shown\": false}]')\n");
    clickBox(d.get(), "Base");
    QCOMPARE(ticks(d.get()), QStringList({"Base"}));
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()) && ticks(d.get()).isEmpty(), 20000);
    QCOMPARE(note(d.get()), QString("Disk full"));
    QVERIFY(!d->changed());
}

// Two rows with one name (a scanned ZIP and a typed name): Remove takes the selected row, not the first match.
void TestLinks::sameNameRows()
{
    file("private/games.json", R"({"games": [{"id": "CUSA26605", "title": "The Pedestrian", "builds": [], "tests": [
        {"file": "typed.zip", "label": "Backport", "named": true, "viking": "https://vikingfile.com/f/A", "size": 1, "version": "01.01", "target": "PS4 5.05+"},
        {"file": "scanned.zip", "label": "backport files", "viking": "https://vikingfile.com/f/B", "size": 1, "version": "01.01", "target": "PS4 5.05+"}]}]})");
    auto d = open();
    auto* list = d->findChild<QTreeWidget*>();
    QTRY_COMPARE_WITH_TIMEOUT(list->topLevelItemCount(), 5, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    list->setCurrentItem(list->topLevelItem(4));
    QCOMPARE(list->topLevelItem(4)->text(1), QString("scanned.zip"));
    answer(QMessageBox::Yes);
    QTest::mouseClick(btn(d.get(), "Remove link"), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()) && tests().size() == 1, 20000);  // no empty row next to the other Backport
    QCOMPARE(tests()[0].toObject().value("file").toString(), QString("typed.zip"));
}

void TestLinks::closesWhileWorking()
{
    // Closed while it only reads the list: no question, nothing reported as changed.
    file("tools/ps4_entry.py", "import time\ntime.sleep(60)\n");
    auto r = open();
    QVERIFY(!name(r.get())->isEnabled());
    r->reject();
    QVERIFY(!r->isVisible() && !r->changed() && !r->stopped());

    file("tools/ps4_entry.py", "import sys, time\ntime.sleep(60 if 'link' in sys.argv else 0)\nprint('[]')\n");
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(idle(d.get()), 20000);
    name(d.get())->setText("Backport 1");
    what(d.get())->setText("x");
    QTest::mouseClick(btn(d.get(), "Add"), Qt::LeftButton);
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

// Tick, tick, Done without waiting: both are saved, then it closes by itself.
void TestLinks::closesAfterTick()
{
    auto d = open();
    QTRY_VERIFY_WITH_TIMEOUT(row(d.get(), "Base"), 20000);
    clickBox(d.get(), "Base");
    clickBox(d.get(), "Backport");
    QTest::mouseClick(btn(d.get(), "Done"), Qt::LeftButton);
    QTest::mouseClick(btn(d.get(), "Done"), Qt::LeftButton);  // no question
    QVERIFY(!QApplication::activeModalWidget());
    QTRY_VERIFY_WITH_TIMEOUT(!d->isVisible(), 20000);
    QVERIFY(d->changed() && !d->stopped());
    QCOMPARE(shown("tests"), QJsonArray({"base"}));
    QCOMPARE(tests().size(), 1);
}

int main(int argc, char* argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");  // nothing on the screen, and nobody's typing ends up in the test
    QApplication app(argc, argv);
    TestLinks t;
    return QTest::qExec(&t, argc, argv);
}
#include "tst_links.moc"
