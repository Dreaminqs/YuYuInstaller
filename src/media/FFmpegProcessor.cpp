#include "FFmpegProcessor.h"
#include <QStandardPaths>
#include <QFileInfo>
#include <QDir>
#include <QCoreApplication>
#include <QRegularExpression>

FFmpegProcessor::FFmpegProcessor(QObject *parent)
    : QObject(parent)
{
}

FFmpegProcessor::~FFmpegProcessor() {
    cancel();
}

#include <QDirIterator>

static QString s_cachedFFmpegPath;
static bool s_ffmpegSearched = false;
static QString s_cachedYtDlpPath;
static bool s_ytDlpSearched = false;

QString FFmpegProcessor::findFFmpegExecutable() {
    if (s_ffmpegSearched) {
        if (!s_cachedFFmpegPath.isEmpty() && QFileInfo::exists(s_cachedFFmpegPath)) {
            return s_cachedFFmpegPath;
        }
        s_ffmpegSearched = false;
    }

    auto cacheAndReturn = [](const QString &path) -> QString {
        s_cachedFFmpegPath = path;
        s_ffmpegSearched = true;
        return path;
    };

    QString localApp = QCoreApplication::applicationDirPath() + "/ffmpeg.exe";
    if (QFileInfo::exists(localApp)) {
        return cacheAndReturn(QDir::toNativeSeparators(localApp));
    }

    QString currentApp = QDir::currentPath() + "/ffmpeg.exe";
    if (QFileInfo::exists(currentApp)) {
        return cacheAndReturn(QDir::toNativeSeparators(currentApp));
    }
    QString currentBuild = QDir::currentPath() + "/build/ffmpeg.exe";
    if (QFileInfo::exists(currentBuild)) {
        return cacheAndReturn(QDir::toNativeSeparators(currentBuild));
    }

    QString parentBuild = QCoreApplication::applicationDirPath() + "/../build/ffmpeg.exe";
    if (QFileInfo::exists(parentBuild)) {
        return cacheAndReturn(QDir::cleanPath(parentBuild));
    }

    QString pathExe = QStandardPaths::findExecutable("ffmpeg");
    if (!pathExe.isEmpty()) {
        return cacheAndReturn(pathExe);
    }

    QStringList potentialPaths = {
        QDir::homePath() + "/AppData/Local/Microsoft/WinGet/Links/ffmpeg.exe",
        "C:/ffmpeg/bin/ffmpeg.exe",
        "C:/Program Files/ffmpeg/bin/ffmpeg.exe",
        QDir::homePath() + "/AppData/Local/Programs/ffmpeg/bin/ffmpeg.exe"
    };

    for (const QString &p : potentialPaths) {
        if (QFileInfo::exists(p)) {
            return cacheAndReturn(QDir::toNativeSeparators(p));
        }
    }

    QDir wingetDir(QDir::homePath() + "/AppData/Local/Microsoft/WinGet/Packages");
    if (wingetDir.exists()) {
        QDirIterator it(wingetDir.absolutePath(), QStringList() << "ffmpeg.exe", QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext()) {
            return cacheAndReturn(QDir::toNativeSeparators(it.next()));
        }
    }

    return cacheAndReturn(QString());
}

QString FFmpegProcessor::findYtDlpExecutable() {
    if (s_ytDlpSearched) {
        if (!s_cachedYtDlpPath.isEmpty() && QFileInfo::exists(s_cachedYtDlpPath)) {
            return s_cachedYtDlpPath;
        }
        s_ytDlpSearched = false;
    }

    auto cacheAndReturn = [](const QString &path) -> QString {
        s_cachedYtDlpPath = path;
        s_ytDlpSearched = true;
        return path;
    };

    QString localApp = QCoreApplication::applicationDirPath() + "/yt-dlp.exe";
    if (QFileInfo::exists(localApp)) {
        return cacheAndReturn(QDir::toNativeSeparators(localApp));
    }

    QString currentApp = QDir::currentPath() + "/yt-dlp.exe";
    if (QFileInfo::exists(currentApp)) {
        return cacheAndReturn(QDir::toNativeSeparators(currentApp));
    }
    QString currentBuild = QDir::currentPath() + "/build/yt-dlp.exe";
    if (QFileInfo::exists(currentBuild)) {
        return cacheAndReturn(QDir::toNativeSeparators(currentBuild));
    }

    QString parentBuild = QCoreApplication::applicationDirPath() + "/../build/yt-dlp.exe";
    if (QFileInfo::exists(parentBuild)) {
        return cacheAndReturn(QDir::cleanPath(parentBuild));
    }

    QString pathExe = QStandardPaths::findExecutable("yt-dlp");
    if (!pathExe.isEmpty()) {
        return cacheAndReturn(pathExe);
    }

    QString wingetLink = QDir::homePath() + "/AppData/Local/Microsoft/WinGet/Links/yt-dlp.exe";
    if (QFileInfo::exists(wingetLink)) {
        return cacheAndReturn(QDir::toNativeSeparators(wingetLink));
    }

    QDir wingetDir(QDir::homePath() + "/AppData/Local/Microsoft/WinGet/Packages");
    if (wingetDir.exists()) {
        QDirIterator it(wingetDir.absolutePath(), QStringList() << "yt-dlp.exe", QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext()) {
            return cacheAndReturn(QDir::toNativeSeparators(it.next()));
        }
    }

    return cacheAndReturn(QString());
}

bool FFmpegProcessor::isFFmpegAvailable() const {
    return !findFFmpegExecutable().isEmpty();
}

bool FFmpegProcessor::isYtDlpAvailable() const {
    return !findYtDlpExecutable().isEmpty();
}

void FFmpegProcessor::refreshTools() {
    s_ffmpegSearched = false;
    s_ytDlpSearched = false;
    emit toolsStatusChanged();
}

void FFmpegProcessor::extractAudio(const QString &inputFilePath, const QString &outputFilePath, const QString &format, int bitrateKbps) {
    if (m_isProcessing) {
        emit finished(false, "", "Another conversion process is already running.");
        return;
    }

    QString ffmpegPath = findFFmpegExecutable();
    if (ffmpegPath.isEmpty()) {
        emit finished(false, "", "FFmpeg was not found. Please ensure FFmpeg is installed.");
        return;
    }

    m_currentOutputFile = outputFilePath;
    m_progress = 0.0;
    m_totalDurationSec = 0.0;
    m_isProcessing = true;
    m_statusMessage = "Converting audio to " + format.toUpper() + "...";
    emit processingChanged();
    emit statusChanged(m_statusMessage);

    QStringList args;
    args << "-i" << inputFilePath;
    args << "-vn"; // No video

    if (format.toLower() == "mp3") {
        args << "-acodec" << "libmp3lame";
        args << "-b:a" << QString::number(bitrateKbps) + "k";
    } else if (format.toLower() == "wav") {
        args << "-acodec" << "pcm_s16le";
    } else if (format.toLower() == "aac" || format.toLower() == "m4a") {
        args << "-acodec" << "aac";
        args << "-b:a" << QString::number(bitrateKbps) + "k";
    } else {
        args << "-acodec" << "copy";
    }

    args << "-y" << outputFilePath; // Overwrite

    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardError, this, &FFmpegProcessor::onProcessReadyRead);
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &FFmpegProcessor::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &FFmpegProcessor::onProcessError);

    m_process->start(ffmpegPath, args);
}

void FFmpegProcessor::cancel() {
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
    m_isProcessing = false;
    emit processingChanged();
}

void FFmpegProcessor::onProcessReadyRead() {
    if (!m_process) return;

    QString output = QString::fromUtf8(m_process->readAllStandardError());

    if (m_totalDurationSec <= 0.0) {
        parseDurationFromOutput(output);
    }
    parseTimeFromOutput(output);
}

void FFmpegProcessor::parseDurationFromOutput(const QString &text) {
    QRegularExpression re(R"(Duration:\s*(\d{2}):(\d{2}):(\d{2}(?:\.\d+)?))");
    auto match = re.match(text);
    if (match.hasMatch()) {
        double hours = match.captured(1).toDouble();
        double mins = match.captured(2).toDouble();
        double secs = match.captured(3).toDouble();
        m_totalDurationSec = hours * 3600.0 + mins * 60.0 + secs;
    }
}

void FFmpegProcessor::parseTimeFromOutput(const QString &text) {
    QRegularExpression re(R"(time=\s*(\d{2}):(\d{2}):(\d{2}(?:\.\d+)?))");
    auto match = re.match(text);
    if (match.hasMatch() && m_totalDurationSec > 0.0) {
        double hours = match.captured(1).toDouble();
        double mins = match.captured(2).toDouble();
        double secs = match.captured(3).toDouble();
        double currentSec = hours * 3600.0 + mins * 60.0 + secs;

        double pct = (currentSec / m_totalDurationSec) * 100.0;
        if (pct > 100.0) pct = 100.0;
        m_progress = pct;
        emit progressChanged(pct);
    }
}

void FFmpegProcessor::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    m_isProcessing = false;
    emit processingChanged();

    bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
    if (ok) {
        m_progress = 100.0;
        emit progressChanged(100.0);
        emit finished(true, m_currentOutputFile, "");
    } else {
        emit finished(false, "", QString("Media processing failed with exit code: %1").arg(exitCode));
    }

    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
}

void FFmpegProcessor::onProcessError(QProcess::ProcessError error) {
    Q_UNUSED(error);
    m_isProcessing = false;
    emit processingChanged();
    emit finished(false, "", "An error occurred while executing FFmpeg.");

    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
}
