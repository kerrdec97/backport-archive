#pragma once
// Runs the archive tools one after another and reports their output and progress.
#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

struct Step {
    QString key;       // short id, e.g. "upload"
    QString title;     // shown to the user
    QString program;
    QStringList args;
    bool optional = false;  // a failure is reported but the next steps still run
};

class Runner : public QObject {
    Q_OBJECT
public:
    explicit Runner(QObject* parent = nullptr);
    void start(const QList<Step>& steps, const QString& workDir);
    void stop();
    bool running() const { return m_index >= 0; }

    // "[3/10] ..." or "    part 2/5 (10.0 MB)" -> done/total; false when the line has none.
    static bool parseProgress(const QString& line, int* done, int* total, bool* isPart);

signals:
    void stepStarted(int index, const QString& key, const QString& title);
    void output(const QString& line);
    void progress(int done, int total, bool isPart);
    void stepFinished(int index, const QString& key, bool ok);
    void finished(bool ok, bool stopped);

private:
    void runNext();
    void readOutput();

    QList<Step> m_steps;
    QString m_workDir;
    QProcess* m_proc = nullptr;
    QByteArray m_buffer;
    int m_index = -1;
    bool m_stopping = false;
    bool m_allOk = true;
};
