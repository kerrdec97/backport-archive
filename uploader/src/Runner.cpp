#include "Runner.h"

#include <QProcessEnvironment>
#include <QRegularExpression>

Runner::Runner(QObject* parent) : QObject(parent) {}

bool Runner::parseProgress(const QString& line, int* done, int* total, bool* isPart)
{
    static const QRegularExpression item(QStringLiteral("^\\[(\\d+)/(\\d+)\\]"));
    static const QRegularExpression part(QStringLiteral("^\\s+part (\\d+)/(\\d+)\\b"));
    auto m = item.match(line);
    bool p = false;
    if (!m.hasMatch()) {
        m = part.match(line);
        p = true;
    }
    if (!m.hasMatch())
        return false;
    *done = m.captured(1).toInt();
    *total = m.captured(2).toInt();
    *isPart = p;
    return *total > 0;
}

void Runner::start(const QList<Step>& steps, const QString& workDir)
{
    if (running())
        return;
    m_steps = steps;
    m_workDir = workDir;
    m_index = -1;
    m_stopping = false;
    m_allOk = true;
    runNext();
}

void Runner::stop()
{
    if (!running())
        return;
    m_stopping = true;
    if (m_proc)
        m_proc->kill();
}

void Runner::runNext()
{
    ++m_index;
    if (m_stopping || m_index >= m_steps.size()) {
        const bool stopped = m_stopping;
        m_index = -1;
        emit finished(m_allOk && !stopped, stopped);
        return;
    }
    const Step& s = m_steps[m_index];
    emit stepStarted(m_index, s.key, s.title);
    emit output(QStringLiteral("== %1 ==").arg(s.title));

    m_proc = new QProcess(this);
    m_buffer.clear();
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONIOENCODING", "utf-8");
    m_proc->setProcessEnvironment(env);
    m_proc->setWorkingDirectory(m_workDir);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &Runner::readOutput);
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            emit output(QStringLiteral("Could not start %1. Check the Python setting.").arg(m_steps[m_index].program));
    });
    connect(m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        readOutput();
        if (!m_buffer.isEmpty())
            emit output(QString::fromUtf8(m_buffer).trimmed());
        m_buffer.clear();
        const Step s = m_steps[m_index];
        const bool ok = !m_stopping && st == QProcess::NormalExit && code == 0;
        m_proc->deleteLater();
        m_proc = nullptr;
        emit stepFinished(m_index, s.key, ok);
        if (!ok && !m_stopping) {
            m_allOk = false;
            if (!s.optional) {
                emit output(QStringLiteral("%1 failed, so the next steps were not run.").arg(s.title));
                const int failed = m_index;
                m_index = -1;
                Q_UNUSED(failed);
                emit finished(false, false);
                return;
            }
            emit output(QStringLiteral("%1 had a problem; carrying on.").arg(s.title));
        }
        runNext();
    });
    m_proc->start(s.program, s.args);
}

void Runner::readOutput()
{
    if (!m_proc)
        return;
    m_buffer += m_proc->readAllStandardOutput();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        QString line = QString::fromUtf8(m_buffer.left(nl));
        m_buffer.remove(0, nl + 1);
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.trimmed().isEmpty())
            continue;
        emit output(line);
        int done, total;
        bool part;
        if (parseProgress(line, &done, &total, &part))
            emit progress(done, total, part);
    }
}
