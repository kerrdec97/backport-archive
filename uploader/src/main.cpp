// Backport Archive Uploader: pick new backports, DLC packs and test builds; upload them to
// VikingFile, put them in LinkVault and publish the archive site, in one go.
#include "MainWindow.h"

#include <QApplication>
#include <QIcon>
#include <QStyleFactory>

static const char* kStyle = R"(
* { font-family: "Segoe UI"; font-size: 10pt; color: #ece9f7; }
QMainWindow, QStackedWidget > QWidget, QScrollArea, QScrollArea > QWidget > QWidget, QDialog { background: #0d0b14; }
QToolTip { background: #1d1929; color: #ece9f7; border: 1px solid #2f2943; padding: 6px; }
QFrame#header { background: #120f1b; border-bottom: 1px solid #241f33; }
QLabel#logo { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #78f5d0, stop:1 #b07eff); border-radius: 11px; font-weight: 800; font-size: 13pt; color: #120f1b; }
QLabel#appTitle { font-size: 14pt; font-weight: 600; }
QLabel#appTitle2 { font-size: 14pt; font-weight: 700; color: #78f5d0; }
QLabel#muted, QLabel#hint, QLabel#linkNote { color: #9a94b8; }
QLabel#section { font-size: 9pt; font-weight: 700; color: #78f5d0; letter-spacing: 1px; }
QLabel#empty { color: #6f6a8a; padding: 30px; font-size: 10.5pt; }
QLabel#chip { border-radius: 11px; padding: 4px 12px; font-size: 9pt; font-weight: 600; background: #1d1929; color: #9a94b8; }
QLabel#chip[kind="ok"]   { background: #0f3329; color: #78f5d0; }
QLabel#chip[kind="warn"] { background: #3d2f0c; color: #ffc857; }
QLabel#chip[kind="bad"]  { background: #3f1424; color: #ff8fbf; }
QLabel#stepChip { border-radius: 12px; padding: 5px 12px; font-size: 9pt; font-weight: 600; background: #17141f; color: #6f6a8a; border: 1px solid #241f33; }
QLabel#stepChip[st="run"]  { background: #2a1d45; color: #d9c4ff; border-color: #6b4bb8; }
QLabel#stepChip[st="ok"]   { background: #0f3329; color: #78f5d0; border-color: #1f6b56; }
QLabel#stepChip[st="fail"] { background: #3f1424; color: #ff8fbf; border-color: #8a2b52; }
QLabel#stepChip[st="skip"] { color: #4c475f; }
QPushButton { background: #1d1929; border: 1px solid #2f2943; border-radius: 9px; padding: 8px 16px; }
QPushButton:hover { background: #262136; border-color: #463c63; }
QPushButton:pressed { background: #181522; }
QPushButton:disabled { color: #5a5470; background: #15121e; border-color: #201c2c; }
QPushButton#primary { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #b07eff, stop:1 #ff5fa2); border: none; font-weight: 700; padding: 12px 30px; font-size: 11pt; color: white; }
QPushButton#primary:hover { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #bf93ff, stop:1 #ff78b2); }
QPushButton#primary:disabled { background: #2a2338; color: #6f6a8a; }
QPushButton#mint { background: #0f3329; border-color: #1f6b56; color: #78f5d0; font-weight: 600; }
QPushButton#mint:hover { background: #134032; }
QPushButton#mint:disabled { background: #14201f; border-color: #1c302c; color: #4f7469; }
QPushButton#tab { background: transparent; border: none; border-radius: 9px; padding: 8px 18px; color: #9a94b8; font-weight: 600; }
QPushButton#tab:hover { color: #ece9f7; background: #1a1725; }
QPushButton#tab:checked { color: white; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #8f5fe8, stop:1 #e0508f); }
QPushButton#link { background: transparent; border: none; color: #8fd9ff; padding: 2px 4px; }
QPushButton#link:hover { color: #c4ecff; text-decoration: underline; }
QFrame#drop { border: 2px dashed #3a3352; border-radius: 16px; background: #13101c; }
QFrame#drop[hot="true"] { border-color: #78f5d0; background: #0f1f1d; }
QLabel#dropIcon { font-size: 26pt; color: #78f5d0; }
QLabel#dropTitle { font-size: 13pt; font-weight: 600; }
QFrame#panel { background: #15121e; border: 1px solid #241f33; border-radius: 14px; }
QTreeWidget, QListWidget { background: #13101c; border: 1px solid #241f33; border-radius: 12px; outline: none; padding: 4px; }
QTreeWidget::item { padding: 4px 2px; border-radius: 6px; }
QTreeWidget::item:selected, QListWidget::item:selected { background: #2a2140; color: #ece9f7; }
QListWidget::item { border-radius: 10px; padding: 6px; }
QListWidget::item:hover, QTreeWidget::item:hover { background: #1c1828; }
QHeaderView::section { background: #13101c; color: #9a94b8; border: none; border-bottom: 1px solid #241f33; padding: 6px 4px; font-weight: 600; }
QTreeWidget::indicator, QCheckBox::indicator { width: 18px; height: 18px; border-radius: 5px; border: 1px solid #463c63; background: #1a1725; }
QTreeWidget::indicator:checked, QCheckBox::indicator:checked { background: #78f5d0; border-color: #78f5d0; }
QCheckBox { spacing: 8px; }
QProgressBar { background: #1d1929; border: none; border-radius: 5px; max-height: 10px; }
QProgressBar::chunk { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #78f5d0, stop:1 #b07eff); border-radius: 5px; }
QLineEdit { background: #13101c; border: 1px solid #2f2943; border-radius: 9px; padding: 8px 11px; selection-background-color: #8f5fe8; }
QLineEdit:focus { border-color: #78f5d0; }
QComboBox { background: #13101c; border: 1px solid #2f2943; border-radius: 9px; padding: 7px 11px; }
QComboBox:focus { border-color: #78f5d0; }
QComboBox::drop-down { border: none; width: 28px; }
QComboBox::down-arrow { image: url(:/down.png); width: 12px; height: 12px; }
QComboBox QAbstractItemView { background: #1a1725; border: 1px solid #2f2943; selection-background-color: #2a2140; selection-color: #ece9f7; }
QPlainTextEdit#log { background: #0a0910; border: 1px solid #241f33; border-radius: 12px; padding: 8px; font-family: Consolas; font-size: 9pt; color: #b9b3d6; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: #2f2943; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: #463c63; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle:horizontal { background: #2f2943; border-radius: 4px; min-width: 30px; }
QMessageBox QLabel { color: #ece9f7; }
)";

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Backport Archive Uploader");
    QApplication::setOrganizationName("BackportArchive");
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    app.setStyleSheet(kStyle);
    app.setWindowIcon(QIcon(":/app.png"));
    MainWindow w;
    w.show();
    // Files dropped onto the EXE (or passed on the command line) are added straight away.
    const QString shots = qEnvironmentVariable("UPLOADER_SHOTS");
    if (!shots.isEmpty())
        w.saveShots(shots);
    QStringList paths = QApplication::arguments().mid(1);
    if (!paths.isEmpty())
        w.addPathsLater(paths);
    return app.exec();
}
