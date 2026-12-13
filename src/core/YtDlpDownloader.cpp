#include "YtDlpDownloader.h"
#include "ProxyManager.h"
#include "FFmpegProcessor.h"
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>
#include <QDebug>

YtDlpDownloader::YtDlpDownloader(const QString &id,
                                 const QString &url,
                                 const QString &targetPath,
                                 const QString &formatId,
                                 QObject *parent)
    : QObject(parent)
    , m_id(id)
    , m_url(url)
    , m_targetPath(targetPath)
    , m_formatId(formatId)
{
    m_stallTimer = new QTimer(this);
    m_stallTimer->setSingleShot(true);
    m_stallTimer->setInterval(35000); // 35s inactivity watchdog for dead sockets / DNS drops
    connect(m_stallTimer, &QTimer::timeout, this, [this]() {
        if (!m_isRunning || m_isPaused) return;

        if (m_process) {
            disconnect(m_process, nullptr, this, nullptr);
            if (m_process->state() != QProcess::NotRunning) {
                m_process->kill();
                m_process->waitForFinished(500);
            }
            m_process->deleteLater();
            m_process = nullptr;
        }
        m_isRunning = false;

        if (tryAutoReconnect()) {
            return;
        }

        emit runningChanged();
        QString details = m_errorLogs.join("\n");
        emit downloadFailed(m_id, "İndirme akışı kesildi veya yanıt vermiyor (DNS/ağ kesintisi).", details);
    });

    m_retryTimer = new QTimer(this);
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, [this]() {
        if (!m_isPaused && !m_isRunning) {
            start();
        }
    });
}

YtDlpDownloader::~YtDlpDownloader() {
    if (m_stallTimer) m_stallTimer->stop();
    if (m_retryTimer) m_retryTimer->stop();
    if (m_process) {
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(300);
        }
        delete m_process;
        m_process = nullptr;
    }
}

void YtDlpDownloader::start() {
    if (m_isRunning) return;
    if (m_retryTimer) m_retryTimer->stop();

    m_errorLogs.clear();
    m_lastErrorMessage.clear();

    QString ytDlpExe = FFmpegProcessor::findYtDlpExecutable();
    if (ytDlpExe.isEmpty()) {
        emit downloadFailed(m_id, "yt-dlp executable not found. Please ensure yt-dlp is installed.", "yt-dlp executable could not be found in application directory or system PATH.");
        return;
    }

    QString ffmpegExe = FFmpegProcessor::findFFmpegExecutable();

    m_isRunning = true;
    m_isPaused = false;
    m_firstProgressSent = false;
    m_speedString.clear();
    m_etaString.clear();
    emit runningChanged();

    bool isSearchUrl = m_url.trimmed().startsWith("ytsearch", Qt::CaseInsensitive) ||
                       m_url.trimmed().startsWith("scsearch", Qt::CaseInsensitive);
    QString encodedUrl = isSearchUrl
        ? m_url.trimmed()
        : QString::fromUtf8(QUrl::fromUserInput(m_url.trimmed()).toEncoded(QUrl::FullyEncoded));
    if (encodedUrl.isEmpty()) encodedUrl = m_url.trimmed();

    QString lowerUrl = encodedUrl.toLower();
    bool isYouTube = isSearchUrl || lowerUrl.contains("youtube.com") || lowerUrl.contains("youtu.be");
    bool isHlsStream = lowerUrl.contains(".m3u8") || lowerUrl.contains("/nm.php") || lowerUrl.contains("pichive.online");
    bool isSeparateAudioHls = lowerUrl.contains("dramahot.") || lowerUrl.contains("drama1.");
    bool isSocial = lowerUrl.contains("instagram.com") || lowerUrl.contains("tiktok.com") ||
                    lowerUrl.contains("twitter.com") || lowerUrl.contains("x.com") ||
                    lowerUrl.contains("facebook.com") || lowerUrl.contains("fb.watch");

    QStringList args;
    args << "--encoding" << "utf-8";
    args << "--newline";
    args << "--no-warnings";
    args << "--no-playlist";
    args << "--no-check-certificates";
    args << "--continue";
    args << "--socket-timeout" << "15";
    args << "--retries" << "5";
    args << "--fragment-retries" << "10";
    args << "--retry-sleep" << "2";
    args << "--concurrent-fragments" << "4";
    if (!isHlsStream) {
        args << "--buffer-size" << "64K";
        args << "--http-chunk-size" << "10M";
    }

    if (m_speedLimitMBps > 0) {
        args << "--limit-rate" << QString("%1M").arg(m_speedLimitMBps);
    }

    if (!isYouTube && !m_impersonateRetried) {
        args << "--impersonate" << "Chrome";
        args << "--extractor-args" << "generic:impersonate";
    }

    if (!m_referer.isEmpty()) {
        QString encodedRef = QString::fromUtf8(QUrl::fromUserInput(m_referer.trimmed()).toEncoded(QUrl::FullyEncoded));
        args << "--referer" << (encodedRef.isEmpty() ? m_referer : encodedRef);
    } else if (!isSocial && !isYouTube) {
        args << "--referer" << encodedUrl;
    }

    if (!ffmpegExe.isEmpty()) {
        args << "--ffmpeg-location" << QFileInfo(ffmpegExe).absolutePath();
    }

    if (ProxyManager::instance() && !ProxyManager::instance()->proxyUrl().isEmpty()) {
        args << "--proxy" << ProxyManager::instance()->proxyUrl();
        args << "--geo-bypass";
    }

    if (m_formatId.startsWith("audio_mp3") || m_formatId == "audio_mp3") {
        QString bitrate = "320k";
        if (m_formatId.contains("256")) bitrate = "256k";
        else if (m_formatId.contains("192")) bitrate = "192k";
        else if (m_formatId.contains("128")) bitrate = "128k";
        args << "-f" << "bestaudio/best";
        args << "-x" << "--audio-format" << "mp3" << "--audio-quality" << bitrate;
    } else if (m_formatId == "audio_m4a") {
        args << "-f" << "bestaudio/best";
        args << "-x" << "--audio-format" << "m4a";
    } else if (m_formatId.startsWith("video_") && m_formatId != "best_video") {
        int targetHeight = 1080;
        if (m_formatId == "video_4k") {
            targetHeight = 2160;
        } else {
            QString numStr = m_formatId;
            numStr.remove("video_").remove("p");
            targetHeight = numStr.toInt();
            if (targetHeight <= 0) targetHeight = 1080;
        }
        if (isSeparateAudioHls) {
            args << "--audio-multistreams";
            args << "-f" << QString("bv*[height<=%1]+ba[format_id^=aud-]/bv*[height<=%1]+ba/b[height<=%1]/bv*+ba/b").arg(targetHeight);
        } else {
            args << "-f" << QString("bestvideo[height<=%1]+bestaudio/best[height<=%1]/bestvideo+bestaudio/best").arg(targetHeight);
        }
        args << "--merge-output-format" << "mp4";
    } else {
        if (isSeparateAudioHls) {
            args << "--audio-multistreams";
            args << "-f" << "bv*+ba[format_id^=aud-]/bv*+ba/b";
        } else {
            args << "-f" << "bestvideo+bestaudio/best";
        }
        args << "--merge-output-format" << "mp4";
    }

    QFileInfo fi(m_targetPath);
    QString templatePath = fi.dir().filePath(fi.completeBaseName() + ".%(ext)s");
    args << "-o" << templatePath;

    args << "--progress-template" << "DOWNLOAD_PROGRESS:%(progress._percent_str)s|%(progress._speed_str)s|%(progress._eta_str)s|%(progress.downloaded_bytes)s|%(progress.total_bytes)s|%(progress.total_bytes_estimate)s";

    args << encodedUrl;

    if (m_process) {
        disconnect(m_process, nullptr, this, nullptr);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(300);
        }
        delete m_process;
        m_process = nullptr;
    }

    m_process = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    m_process->setProcessEnvironment(env);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &YtDlpDownloader::onReadyReadStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, &YtDlpDownloader::onReadyReadStandardError);
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &YtDlpDownloader::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &YtDlpDownloader::onProcessError);

    m_progressTimer.start();
    if (m_stallTimer) m_stallTimer->start();
    m_process->start(ytDlpExe, args);
}

void YtDlpDownloader::pause() {
    bool retryPending = (m_retryTimer && m_retryTimer->isActive());
    if (!m_isRunning && !m_process && !retryPending) return;
    m_isPaused = true;
    m_isRunning = false;
    if (m_stallTimer) m_stallTimer->stop();
    if (m_retryTimer) m_retryTimer->stop();
    emit runningChanged();

    if (m_process) {
        disconnect(m_process, nullptr, this, nullptr);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(500);
        }
        delete m_process;
        m_process = nullptr;
    }
}

void YtDlpDownloader::resume() {
    if (m_isRunning) return;
    if (m_retryTimer) m_retryTimer->stop();
    m_autoRetryCount = 0;
    m_isPaused = false;
    start();
}

void YtDlpDownloader::cancel() {
    m_isPaused = false;
    m_isRunning = false;
    m_autoRetryCount = 0;
    if (m_stallTimer) m_stallTimer->stop();
    if (m_retryTimer) m_retryTimer->stop();
    emit runningChanged();

    if (m_process) {
        disconnect(m_process, nullptr, this, nullptr);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(500);
        }
        delete m_process;
        m_process = nullptr;
    }

    QString partFile = m_targetPath + ".part";
    if (QFile::exists(partFile)) {
        QFile::remove(partFile);
    }

    emit downloadCancelled(m_id);
}

bool YtDlpDownloader::tryAutoReconnect() {
    if (m_isPaused || m_autoRetryCount >= kMaxAutoRetries) {
        return false;
    }
    ++m_autoRetryCount;
    emit progressUpdated(-1,
                         QString("Reconnecting (%1/%2)...").arg(m_autoRetryCount).arg(kMaxAutoRetries),
                         "--:--",
                         -1,
                         -1);
    if (m_retryTimer) {
        m_retryTimer->start(m_autoRetryCount * 3000);
    }
    return true;
}

bool YtDlpDownloader::trySearchFallback() {
    if (m_isPaused) return false;
    QString trimmed = m_url.trimmed();
    if (!trimmed.startsWith("ytsearch1:", Qt::CaseInsensitive)) {
        return false;
    }

    QString query = trimmed.mid(10).trimmed();
    // Simplify multi-artist queries ("Artist1, Artist2, Artist3 - Title" -> "Artist1 Title")
    QString simplified = query;
    int dashIdx = query.indexOf(" - ");
    if (dashIdx > 0) {
        QString left = query.left(dashIdx).section(',', 0, 0).trimmed();
        QString right = query.mid(dashIdx + 3).trimmed();
        if (!left.isEmpty() && !right.isEmpty()) {
            simplified = left + " " + right;
        }
    }

    if (m_searchFallbackStage == 0 && simplified != query) {
        m_searchFallbackStage = 1;
        m_url = "ytsearch1:" + simplified;
        if (m_process) {
            m_process->deleteLater();
            m_process = nullptr;
        }
        emit progressUpdated(-1, "Retrying search...", "--:--", -1, -1);
        start();
        return true;
    }

    if (m_searchFallbackStage < 2) {
        m_searchFallbackStage = 2;
        m_url = "scsearch1:" + simplified;
        if (m_process) {
            m_process->deleteLater();
            m_process = nullptr;
        }
        emit progressUpdated(-1, "Trying SoundCloud...", "--:--", -1, -1);
        start();
        return true;
    }

    return false;
}

void YtDlpDownloader::onReadyReadStandardOutput() {
    if (!m_process) return;
    if (m_stallTimer && m_isRunning && !m_isPaused) m_stallTimer->start();
    while (m_process->canReadLine()) {
        QString line = QString::fromUtf8(m_process->readLine()).trimmed();
        parseOutputLine(line);
    }
}

void YtDlpDownloader::onReadyReadStandardError() {
    if (!m_process) return;
    if (m_stallTimer && m_isRunning && !m_isPaused) m_stallTimer->start();
    while (m_process->canReadLine()) {
        QString line = QString::fromUtf8(m_process->readLine()).trimmed();
        if (!line.isEmpty()) {
            m_errorLogs.append(line);
            if (m_errorLogs.size() > 60) {
                m_errorLogs.removeFirst();
            }
        }
        parseOutputLine(line);
    }
}

void YtDlpDownloader::parseOutputLine(const QString &line) {
    if (line.isEmpty()) return;

    if (line.contains("ERROR:", Qt::CaseInsensitive)) {
        int idx = line.indexOf("ERROR:", 0, Qt::CaseInsensitive);
        if (idx != -1) {
            QString err = line.mid(idx + 6).trimmed();
            if (err.startsWith("[")) {
                int endBracket = err.indexOf("]");
                if (endBracket != -1) {
                    err = err.mid(endBracket + 1).trimmed();
                }
            }
            if (!err.isEmpty()) {
                m_lastErrorMessage = err;
            }
        }
    }

    // Check for post-processing conversions: [ExtractAudio] or [Merger]
    if (line.contains("[ExtractAudio]") || line.contains("[Merger]") || line.contains("[Fixup")) {
        // Network download is finished; local FFmpeg merge/encode can take >35s with no stdout
        if (m_stallTimer) m_stallTimer->stop();
        m_progress = 99.0;
        m_speedString = (m_formatId == "audio_mp3") ? "Encoding 320k MP3..." : "Merging Audio & Video...";
        m_etaString = "Finishing";
        emit conversionStarted(m_id);
        emit progressUpdated(99.0, m_speedString, m_etaString, 0, 0);
        return;
    }

    if (line.contains("Downloading m3u8", Qt::CaseInsensitive) ||
        line.contains("Downloading webpage", Qt::CaseInsensitive) ||
        line.contains("Total fragments:", Qt::CaseInsensitive)) {
        if (!m_firstProgressSent && m_speedString.isEmpty()) {
            emit progressUpdated(-1, "Connecting...", "--:--", -1, -1);
        }
        return;
    }

    if (line.startsWith("DOWNLOAD_PROGRESS:")) {
        QString data = line.mid(18).trimmed();
        QStringList parts = data.split('|');
        if (parts.size() >= 5) {
            QString pctStr = parts[0].trimmed().remove('%').trimmed();
            bool pctOk = false;
            double pct = pctStr.toDouble(&pctOk);
            QString speed = parts[1].trimmed();
            QString eta = parts[2].trimmed();
            bool downOk = false;
            qint64 down = parts[3].trimmed().toLongLong(&downOk);
            bool totOk = false;
            qint64 tot = parts[4].trimmed().toLongLong(&totOk);
            if (!totOk && parts.size() > 5) {
                double estTot = parts[5].trimmed().toDouble(&totOk);
                if (totOk && estTot > 0.0) {
                    tot = static_cast<qint64>(estTot);
                } else {
                    totOk = false;
                }
            }

            if (pctOk && pct >= 0.0) {
                m_progress = pct;
            }
            if (!speed.isEmpty() && speed != "NA" && speed != "Unknown B/s") {
                m_speedString = speed;
            } else if (m_speedString.isEmpty() && downOk && down > 0) {
                m_speedString = "Connecting...";
            }
            if (!eta.isEmpty() && eta != "NA") {
                m_etaString = eta;
            }

            if (!m_firstProgressSent || m_progressTimer.hasExpired(250) || m_progress >= 99.0) {
                m_firstProgressSent = true;
                m_autoRetryCount = 0;
                m_progressTimer.restart();
                emit progressUpdated(m_progress, m_speedString, m_etaString,
                                     downOk ? down : -1,
                                     totOk ? tot : -1);
            }
            return;
        }
    }

    static const QRegularExpression dlRegex(R"(\[download\]\s+([\d\.]+)%\s+of\s+~?\s*([^\s]+)\s+at\s+([^\s]+)\s+ETA\s+([^\s]+))");
    auto dlMatch = dlRegex.match(line);
    if (dlMatch.hasMatch()) {
        bool pctOk = false;
        double pct = dlMatch.captured(1).toDouble(&pctOk);
        if (pctOk) m_progress = pct;
        m_speedString = dlMatch.captured(3);
        m_etaString = dlMatch.captured(4);
        if (m_progressTimer.hasExpired(250) || m_progress >= 99.0) {
            m_autoRetryCount = 0;
            m_progressTimer.restart();
            emit progressUpdated(m_progress, m_speedString, m_etaString, -1, -1);
        }
    }
}

void YtDlpDownloader::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    if (m_stallTimer) m_stallTimer->stop();
    m_isRunning = false;
    emit runningChanged();

    if (m_isPaused) {
        return;
    }

    bool success = (exitStatus == QProcess::NormalExit && exitCode == 0);

    if (success) {
        m_progress = 100.0;

        QString finalPath = m_targetPath;
        if (!QFile::exists(finalPath)) {
            QFileInfo fi(m_targetPath);
            QDir dir = fi.dir();
            QString baseName = fi.completeBaseName();
            QString expectedExt = (m_formatId == "audio_mp3") ? "mp3" : ((m_formatId == "audio_m4a") ? "m4a" : "mp4");
            QString preferredFile = dir.filePath(baseName + "." + expectedExt);

            if (QFile::exists(preferredFile)) {
                finalPath = preferredFile;
            } else {
                QStringList matches = dir.entryList(QStringList() << (baseName + ".*"), QDir::Files);
                if (!matches.isEmpty()) {
                    finalPath = dir.filePath(matches.first());
                }
            }
        }

        qint64 finalSize = QFileInfo(finalPath).size();
        if (finalSize > 0) {
            emit progressUpdated(100.0, "Done", "00:00", finalSize, finalSize);
            emit downloadCompleted(m_id, finalPath);
        } else {
            if (QFile::exists(finalPath)) {
                QFile::remove(finalPath);
            }
            if (trySearchFallback()) {
                return;
            }
            QString errorReason = "Download failed: Resulting media file is empty (0 bytes).";
            QString details = m_errorLogs.join("\n");
            emit downloadFailed(m_id, errorReason, details);
        }
    } else {
        QString details = m_errorLogs.join("\n");
        QString combinedErr = (m_lastErrorMessage + "\n" + details).toLower();
        const bool isTransientDnsOrNetwork =
            combinedErr.contains("getaddrinfo") ||
            combinedErr.contains("failed to resolve") ||
            combinedErr.contains("nameresolutionerror") ||
            combinedErr.contains("temporary failure in name resolution") ||
            combinedErr.contains("timed out") ||
            combinedErr.contains("10060") ||
            combinedErr.contains("10054") ||
            combinedErr.contains("connection reset") ||
            combinedErr.contains("connection aborted") ||
            combinedErr.contains("remote end closed") ||
            combinedErr.contains("remotedisconnected") ||
            combinedErr.contains("network is unreachable") ||
            combinedErr.contains("eof occurred") ||
            combinedErr.contains("transport error");

        if (isTransientDnsOrNetwork && tryAutoReconnect()) {
            if (m_process) {
                m_process->deleteLater();
                m_process = nullptr;
            }
            return;
        }

        if (!m_impersonateRetried) {
            m_impersonateRetried = true;
            if (m_process) {
                m_process->deleteLater();
                m_process = nullptr;
            }
            start();
            return;
        }

        if (trySearchFallback()) {
            return;
        }

        QString errorReason = m_lastErrorMessage;
        if (errorReason.isEmpty()) {
            errorReason = QString("Download failed (Process exit code: %1)").arg(exitCode);
        }
        if (details.contains("timed out", Qt::CaseInsensitive) ||
            details.contains("10060") ||
            details.contains("unreachable", Qt::CaseInsensitive) ||
            details.contains("Connection refused", Qt::CaseInsensitive) ||
            details.contains("403: Forbidden", Qt::CaseInsensitive) ||
            details.contains("Sign in to confirm", Qt::CaseInsensitive) ||
            errorReason.contains("timed out", Qt::CaseInsensitive)) {
            errorReason += " (DNS veya ağ bağlantısı video akışını engelliyor olabilir.)";
        }
        emit downloadFailed(m_id, errorReason, details);
    }

    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
}

void YtDlpDownloader::onProcessError(QProcess::ProcessError error) {
    if (m_stallTimer) m_stallTimer->stop();
    if (m_isPaused) return;

    m_isRunning = false;
    emit runningChanged();

    QString errorReason = "yt-dlp encountered an execution error.";
    if (error == QProcess::FailedToStart) {
        errorReason = "yt-dlp failed to start (file missing or blocked by antivirus).";
    } else if (error == QProcess::Crashed) {
        errorReason = "yt-dlp crashed unexpectedly.";
    } else if (error == QProcess::Timedout) {
        errorReason = "yt-dlp operation timed out.";
    }

    if (!m_lastErrorMessage.isEmpty()) {
        errorReason += " (" + m_lastErrorMessage + ")";
    }

    QString details = m_errorLogs.join("\n");
    emit downloadFailed(m_id, errorReason, details);

    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
}
