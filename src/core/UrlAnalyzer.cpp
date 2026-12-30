#include "UrlAnalyzer.h"
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#endif
#include "ProxyManager.h"
#include "FFmpegProcessor.h"
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QFileInfo>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QRandomGenerator>
#include <QSet>
#include <QSettings>
#include <QStringDecoder>
#include <algorithm>
#include <QDebug>
#include <iostream>

static QString decodeProcessOutput(const QByteArray &data) {
    QStringDecoder utf8Decoder(QStringDecoder::Utf8);
    QString text = utf8Decoder(data);
    if (!utf8Decoder.hasError()) {
        return text;
    }
    return QString::fromLocal8Bit(data);
}

static QString getLanguageDisplayName(const QString &code, const QString &suggestedName = QString()) {
    if (!suggestedName.isEmpty() && suggestedName != code && suggestedName.toLower() != "unknown") {
        return suggestedName;
    }
    QString lower = code.toLower();
    if (lower == "tr" || lower.startsWith("tr-") || lower.startsWith("tr_")) return "Türkçe";
    if (lower == "en" || lower.startsWith("en-") || lower.startsWith("en_")) return "English";
    if (lower == "de" || lower.startsWith("de-") || lower.startsWith("de_")) return "Deutsch";
    if (lower == "es" || lower.startsWith("es-") || lower.startsWith("es_")) return "Español";
    if (lower == "fr" || lower.startsWith("fr-") || lower.startsWith("fr_")) return "Français";
    if (lower == "ja" || lower.startsWith("ja-") || lower.startsWith("ja_")) return "日本語 (Japanese)";
    if (lower == "ko" || lower.startsWith("ko-") || lower.startsWith("ko_")) return "한국어 (Korean)";
    if (lower == "zh" || lower.startsWith("zh-") || lower.startsWith("zh_")) return "中文 (Chinese)";
    if (lower == "ru" || lower.startsWith("ru-") || lower.startsWith("ru_")) return "Русский";
    if (lower == "ar" || lower.startsWith("ar-") || lower.startsWith("ar_")) return "العربية";
    if (lower == "pt" || lower.startsWith("pt-") || lower.startsWith("pt_")) return "Português";
    if (lower == "it" || lower.startsWith("it-") || lower.startsWith("it_")) return "Italiano";
    if (lower == "az" || lower.startsWith("az-") || lower.startsWith("az_")) return "Azərbaycan";
    if (lower == "uk" || lower.startsWith("uk-") || lower.startsWith("uk_")) return "Українська";
    if (lower == "pl" || lower.startsWith("pl-") || lower.startsWith("pl_")) return "Polski";
    if (lower == "nl" || lower.startsWith("nl-") || lower.startsWith("nl_")) return "Nederlands";
    if (lower == "hi" || lower.startsWith("hi-") || lower.startsWith("hi_")) return "हिन्दी (Hindi)";
    return code.toUpper();
}

UrlAnalyzer::UrlAnalyzer(QObject *parent)
    : QObject(parent)
{
    // Without this a blocked host (e.g. on Eduroam) leaves the analysis spinning forever
    m_netManager.setTransferTimeout(8000);

    // The manager's finished() fires before each reply's own handler, so failAnalysis() sees the latest state
    connect(&m_netManager, &QNetworkAccessManager::finished, this, [this](QNetworkReply *reply) {
        m_hostUnreachable = reply->error() != QNetworkReply::NoError
                            && !reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid();
    });
}

void UrlAnalyzer::failAnalysis(const QString &message) {
    if (!m_hostUnreachable) {
        emit analysisError(message);
        return;
    }
    const bool turkish = QSettings("YuYuDev", "YuYuInstaller").value("appLanguage", "en").toString() == "tr";
    const bool proxyActive = ProxyManager::instance() && !ProxyManager::instance()->proxyUrl().isEmpty();
    if (proxyActive) {
        emit analysisError(turkish ? "Siteye ulaşılamadı. Site kapalı olabilir ya da proxy/WARP bağlantısı çalışmıyor."
                                   : "Could not reach the site. It may be down, or the proxy/WARP connection is not working.");
    } else {
        emit analysisError(turkish ? "Siteye ulaşılamadı. Okul/yurt ağındaysanız (Eduroam) Proxy sekmesinden WARP'ı açıp tekrar deneyin."
                                   : "Could not reach the site. On a school/dorm network (Eduroam), turn on WARP in the Proxy tab and try again.");
    }
}

UrlAnalyzer::~UrlAnalyzer() {
    abortCurrentReply();
    killYtDlpProcess();
}

void UrlAnalyzer::abortCurrentReply() {
    if (!m_currentReply) return;
    // abort() emits finished() synchronously; detach first so our handlers can't re-enter and clear the pointer
    QNetworkReply *old = m_currentReply;
    m_currentReply = nullptr;
    disconnect(old, nullptr, this, nullptr);
    old->abort();
    old->deleteLater();
}

void UrlAnalyzer::killYtDlpProcess() {
    if (!m_ytDlpProcess) return;
    QProcess *old = m_ytDlpProcess;
    m_ytDlpProcess = nullptr;
    disconnect(old, nullptr, this, nullptr);
    old->kill();
    old->deleteLater();
}

QString UrlAnalyzer::encodeUrlSafely(const QString &raw) {
    QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return QString();

    QUrl u = QUrl::fromUserInput(trimmed);
    if (!u.isValid()) {
        u = QUrl(trimmed);
    }
    if (u.isValid()) {
        return QString::fromUtf8(u.toEncoded(QUrl::FullyEncoded));
    }
    return trimmed;
}

QString UrlAnalyzer::cleanUrl(const QString &rawUrl) {
    QString trimmed = rawUrl.trimmed();
    if (trimmed.isEmpty()) return trimmed;

    QUrl url = QUrl::fromUserInput(trimmed);
    if (!url.isValid()) {
        url = QUrl(trimmed);
    }
    if (!url.isValid()) return trimmed;

    QUrlQuery query(url);
    if (!query.isEmpty()) {
        static const QSet<QString> trackingKeys = {
            "utm_source", "utm_medium", "utm_campaign", "utm_term", "utm_content",
            "igsh", "obrf", "si", "fbclid", "subid", "subid1", "subid2", "campaign",
            "ref", "source", "feature", "context", "gclid", "dclid", "msclkid"
        };
        bool isSoundCloud = url.host().contains("soundcloud.com", Qt::CaseInsensitive);

        QList<QPair<QString, QString>> keptItems;
        for (const auto &item : query.queryItems()) {
            QString keyLower = item.first.toLower();
            if (trackingKeys.contains(keyLower)) continue;
            if (isSoundCloud && keyLower == "in") continue;
            keptItems.append(item);
        }

        if (keptItems.isEmpty()) {
            url.setQuery(QString());
        } else {
            QUrlQuery cleanQuery;
            cleanQuery.setQueryItems(keptItems);
            url.setQuery(cleanQuery);
        }
    }

    return QString::fromUtf8(url.toEncoded(QUrl::FullyEncoded));
}

void UrlAnalyzer::clear() {
    abortCurrentReply();
    killYtDlpProcess();
    if (m_currentInfo) {
        m_currentInfo->deleteLater();
        m_currentInfo = nullptr;
        emit mediaInfoChanged();
    }
    m_ytDlpRetried = false;
    m_oembedRetried = false;
    m_pendingEpisodes.clear();
    m_analyzingUrl.clear();
    m_pageReferer.clear();
    if (m_isAnalyzing) {
        m_isAnalyzing = false;
        emit analyzingChanged();
    }
}

void UrlAnalyzer::analyzeUrl(const QString &rawUrl) {
    QString trimmed = cleanUrl(rawUrl);
    if (trimmed.isEmpty()) {
        failAnalysis("Please enter a valid media URL.");
        return;
    }

    QUrl url(trimmed);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        failAnalysis("Invalid URL format. URL must start with 'http://' or 'https://'.");
        return;
    }

    abortCurrentReply();

    killYtDlpProcess();

    m_hostUnreachable = false;
    m_analyzingUrl = trimmed;
    m_pageReferer.clear();
    m_pendingEpisodes.clear();
    m_overrideTitle.clear();
    m_overrideAuthor.clear();
    m_overrideThumb.clear();
    m_turkanimeFallbackEmbeds.clear();
    m_turkanimeVideoPageUrl.clear();
    m_tranimeizleVideoIds.clear();
    m_ytDlpRetried = false;
    m_oembedRetried = false;
    m_isAnalyzing = true;
    emit analyzingChanged();

    QString lower = trimmed.toLower();

    if (lower.contains("diziwatch.app") || lower.contains("diziwatch.net") || lower.contains("diziwatch.com")) {
        startDiziwatchResolve(url);
        return;
    }

    if (lower.contains("pichive.online/")) {
        startPichiveResolve(url, "Diziwatch Stream", "");
        return;
    }

    if (lower.contains("sonanime.com/anime/") || lower.contains("sonanime.com/")) {
        startSonanimeResolve(url);
        return;
    }

    if (lower.contains("openani.me/")) {
        startOpenaniResolve(url);
        return;
    }

    if (lower.contains("playmogo.com/") || lower.contains("doodstream.") || lower.contains("dood.") || lower.contains("ds2play.")) {
        startPlaymogoResolve(url);
        return;
    }

    if (lower.contains("animecix.tv") || lower.contains("animecix.com") || lower.contains("animecix.net")) {
        startAnimecixResolve(url);
        return;
    }

    if (lower.contains("aniarsiv.com")) {
        startAniarsivResolve(url);
        return;
    }

    if (lower.contains("hianimes.se") || lower.contains("hianimes.")) {
        startHianimesResolve(url);
        return;
    }
    if (lower.contains("zokoanime.video/stream/")) {
        resolveZokoAnimeStream(url.toString(), "HiAnime Episode", "");
        return;
    }

    if (lower.contains("turkanime.to") || lower.contains("turkanimetv.")) {
        startTurkanimeResolve(url);
        return;
    }

    if (url.host().contains("tranimeizle.", Qt::CaseInsensitive)) {
        startTranimeizleResolve(url);
        return;
    }

    if (lower.contains("tau-video.xyz/embed/")) {
        QRegularExpression tauRe(R"(tau-video\.xyz/embed/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);
        auto m = tauRe.match(trimmed);
        if (m.hasMatch()) {
            startTauVideoResolve(m.captured(1), "Tau Video", 0, 0, "", "");
            return;
        }
    }

    if (lower.contains("spotify.com/")) {
        startSpotifyResolve(url);
        return;
    }

    if (lower.contains("play.php") || (lower.contains("canlitv") && lower.contains("vid="))) {
        QUrlQuery q(url);
        QString vid = q.queryItemValue("vid");
        if (vid.isEmpty()) {
            QRegularExpression vidRe(R"((?:vid|hash)[=:]([a-f0-9]{20,}))", QRegularExpression::CaseInsensitiveOption);
            auto vm = vidRe.match(trimmed);
            if (vm.hasMatch()) vid = vm.captured(1);
        }
        if (!vid.isEmpty()) {
            resolveCanliTvAjax(url, vid, "Web Video", "");
            return;
        }
    }

    if (lower.contains("youtube.com") || lower.contains("youtu.be") ||
        lower.contains("instagram.com") || lower.contains("tiktok.com") ||
        lower.contains("twitter.com") || lower.contains("x.com") ||
        lower.contains("facebook.com") || lower.contains("fb.watch") ||
        lower.contains("reddit.com") || lower.contains("twitch.tv") ||
        lower.contains("vimeo.com") || lower.contains("dailymotion.com") ||
        lower.contains("rumble.com") || lower.contains("bilibili") ||
        lower.contains("vk.com") || lower.contains("streamable.com") ||
        lower.contains("threads.net") || lower.contains("bsky.app") ||
        lower.contains("pinterest.com") || lower.contains("pin.it") ||
        lower.contains("soundcloud.com") || lower.contains("bandcamp.com") ||
        lower.contains("mixcloud.com")) {
        startYtDlpProbe(trimmed);
        return;
    }

    if (lower.contains(".m3u8")) {
        QString baseName = QFileInfo(url.path()).completeBaseName();
        if (baseName.isEmpty() || baseName.toLower() == "master" || baseName.toLower() == "playlist" || baseName.toLower() == "index") {
            baseName = "Stream_Video_" + QString::number(QDateTime::currentSecsSinceEpoch());
        }
        setupStreamMediaInfo(trimmed, baseName, "HLS Stream (M3U8)");
        return;
    }

    if (lower.endsWith(".mp4") || lower.endsWith(".mp3") || lower.endsWith(".webm") || lower.endsWith(".mkv") || lower.endsWith(".m4a")) {
        startDirectProbe(url);
        return;
    }

    startWebPageScrape(url);
}

QString UrlAnalyzer::decryptDiziwatch(const QString &k, const QString &saltHex, const QString &ivHex, const QString &cipherBase64) {
#ifdef Q_OS_WIN
    if (k.isEmpty() || saltHex.isEmpty() || ivHex.isEmpty() || cipherBase64.isEmpty()) {
        return QString();
    }

    QByteArray salt = QByteArray::fromHex(saltHex.toUtf8());
    QByteArray iv = QByteArray::fromHex(ivHex.toUtf8());
    if (salt.isEmpty() || iv.size() < 16) {
        return QString();
    }

    QString cleanCipher = cipherBase64;
    cleanCipher.replace(QStringLiteral("\\/"), QStringLiteral("/"));
    QByteArray cipherBytes = QByteArray::fromBase64(cleanCipher.toUtf8());
    if (cipherBytes.isEmpty()) {
        return QString();
    }

    BCRYPT_ALG_HANDLE hPrf = NULL;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&hPrf, BCRYPT_SHA512_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (status != 0) return QString();

    BYTE derivedKey[32];
    QByteArray keyBytes = k.toUtf8();
    status = BCryptDeriveKeyPBKDF2(
        hPrf,
        (PUCHAR)keyBytes.data(),
        (ULONG)keyBytes.size(),
        (PUCHAR)salt.data(),
        (ULONG)salt.size(),
        999,
        derivedKey,
        sizeof(derivedKey),
        0
    );
    BCryptCloseAlgorithmProvider(hPrf, 0);
    if (status != 0) return QString();

    BCRYPT_ALG_HANDLE hAes = NULL;
    status = BCryptOpenAlgorithmProvider(&hAes, BCRYPT_AES_ALGORITHM, NULL, 0);
    if (status != 0) return QString();

    BCryptSetProperty(hAes, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC, sizeof(BCRYPT_CHAIN_MODE_CBC), 0);

    BCRYPT_KEY_HANDLE hKey = NULL;
    status = BCryptGenerateSymmetricKey(hAes, &hKey, NULL, 0, derivedKey, sizeof(derivedKey), 0);
    if (status != 0) {
        BCryptCloseAlgorithmProvider(hAes, 0);
        return QString();
    }

    DWORD plainLen = (DWORD)cipherBytes.size() + 32;
    QByteArray plainBytes(plainLen, 0);
    DWORD cbResult = 0;

    QByteArray ivCopy = iv;
    status = BCryptDecrypt(
        hKey,
        (PUCHAR)cipherBytes.data(),
        (ULONG)cipherBytes.size(),
        NULL,
        (PUCHAR)ivCopy.data(),
        (ULONG)ivCopy.size(),
        (PUCHAR)plainBytes.data(),
        plainLen,
        &cbResult,
        BCRYPT_BLOCK_PADDING
    );

    BCryptDestroyKey(hKey);
    BCryptCloseAlgorithmProvider(hAes, 0);

    if (status != 0) return QString();

    plainBytes.resize(cbResult);
    return QString::fromUtf8(plainBytes).trimmed();
#else
    return QString();
#endif
}

void UrlAnalyzer::startDiziwatchResolve(const QUrl &url) {
    m_pageReferer = "https://diziwatch.app/";

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Accept-Language", "tr-TR,tr;q=0.9,en-US;q=0.8,en;q=0.7");
    request.setRawHeader("Referer", "https://diziwatch.app/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, url]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode != 200 || data.isEmpty()) {
            failAnalysis(QString("Diziwatch sayfasi acilamadi (HTTP %1).").arg(statusCode));
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        QString html = QString::fromUtf8(data);

        QString title;
        QRegularExpression playerTitleRe(R"((?:\\\"|")player(?:\\\"|")\s*:\s*\{[^}]*?(?:\\\"|")title(?:\\\"|")\s*:\s*(?:\\\"|")(.*?)(?:\\\"|"))");
        auto mPt = playerTitleRe.match(html);
        if (mPt.hasMatch()) {
            title = mPt.captured(1);
        } else {
            QRegularExpression pageTitleRe(R"(<title>(.*?)(?: - | – | \| )?diziwatch</title>)", QRegularExpression::CaseInsensitiveOption);
            auto mTitle = pageTitleRe.match(html);
            if (mTitle.hasMatch()) {
                title = mTitle.captured(1).trimmed();
            } else {
                title = "Diziwatch Video";
            }
        }
        title.replace(QStringLiteral("\\\""), QStringLiteral("\""));
        if (title.contains(QStringLiteral("\\u"))) {
            QJsonDocument doc = QJsonDocument::fromJson(QByteArray("[\"") + title.toUtf8() + QByteArray("\"]"));
            if (doc.isArray() && !doc.array().isEmpty()) {
                title = doc.array().first().toString();
            }
        }

        QString poster;
        QRegularExpression posterRe(R"((?:\\\"|")(?:poster|prerollImage)(?:\\\"|")\s*:\s*(?:\\\"|")(.*?)(?:\\\"|"))");
        auto mPoster = posterRe.match(html);
        if (mPoster.hasMatch()) {
            poster = mPoster.captured(1);
            poster.replace(QStringLiteral("\\/"), QStringLiteral("/"));
            poster.replace(QStringLiteral("\\\""), QStringLiteral("\""));
        }

        QString k;
        QRegularExpression kRe(R"((?:\\\"|")k(?:\\\"|")\s*:\s*(?:\\\"|")([a-zA-Z0-9]{20,})(?:\\\"|"))");
        auto mK = kRe.match(html);
        if (mK.hasMatch()) {
            k = mK.captured(1);
        }

        QString ciphertext, ivHex, saltHex;
        QRegularExpression cipherRe(R"((?:\\\"|")ciphertext(?:\\\"|")\s*:\s*(?:\\\"|")(.*?)(?:\\\"|"))");
        QRegularExpression ivRe(R"((?:\\\"|")iv(?:\\\"|")\s*:\s*(?:\\\"|")([a-f0-9]{32})(?:\\\"|"))");
        QRegularExpression saltRe(R"((?:\\\"|")salt(?:\\\"|")\s*:\s*(?:\\\"|")([a-f0-9]{64,})(?:\\\"|"))");
        auto mC = cipherRe.match(html);
        auto mI = ivRe.match(html);
        auto mS = saltRe.match(html);
        if (mC.hasMatch()) ciphertext = mC.captured(1);
        if (mI.hasMatch()) ivHex = mI.captured(1);
        if (mS.hasMatch()) saltHex = mS.captured(1);

        auto parseDiziwatchEpisodes = [&html, &url](QString seriesTitle) -> QVariantList {
            seriesTitle.remove(QRegularExpression(R"(\s*(?:[-–|]\s*)?\d+\.\s*Sezon\s*\d+\.\s*Bölüm.*$)", QRegularExpression::CaseInsensitiveOption));
            seriesTitle.remove(QRegularExpression(R"(\s*(?:[-–|]\s*)?(?:İzle|Türkçe Altyazılı).*$)", QRegularExpression::CaseInsensitiveOption));
            seriesTitle = seriesTitle.trimmed();
            if (seriesTitle.isEmpty()) seriesTitle = "Diziwatch Anime";

            struct DwEpItem { int season; int ep; QString url; };
            QList<DwEpItem> dwEps;
            QSet<QString> seenDw;

            QString baseHost = QString("%1://%2").arg(url.scheme().isEmpty() ? "https" : url.scheme(), url.host().isEmpty() ? "diziwatch.app" : url.host());

            QRegularExpression modernRe(R"(((?:https?://(?:www\.)?diziwatch\.(?:app|net|com))?/dizi/[a-zA-Z0-9_\-]+/sezon-(\d+)/bolum-(\d+)))", QRegularExpression::CaseInsensitiveOption);
            auto itM = modernRe.globalMatch(html);
            while (itM.hasNext()) {
                auto m = itM.next();
                QString rawPath = m.captured(1);
                int sNum = m.captured(2).toInt();
                int eNum = m.captured(3).toInt();
                if (sNum <= 0 || eNum <= 0) continue;
                QString fullEpUrl = rawPath.startsWith("http") ? rawPath : (baseHost + rawPath);
                QString key = QString("%1_%2").arg(sNum).arg(eNum);
                if (!seenDw.contains(key)) {
                    seenDw.insert(key);
                    dwEps.append({sNum, eNum, fullEpUrl});
                }
            }

            QRegularExpression classicRe(R"(href=["']((?:https?://(?:www\.)?diziwatch\.(?:app|net|com))?/[^"'/]*?(\d+)-sezon-(\d+)-bolum[^"']*?)["'])", QRegularExpression::CaseInsensitiveOption);
            auto itC = classicRe.globalMatch(html);
            while (itC.hasNext()) {
                auto m = itC.next();
                QString rawPath = m.captured(1);
                int sNum = m.captured(2).toInt();
                int eNum = m.captured(3).toInt();
                if (sNum <= 0 || eNum <= 0) continue;
                QString fullEpUrl = rawPath.startsWith("http") ? rawPath : (baseHost + rawPath);
                QString key = QString("%1_%2").arg(sNum).arg(eNum);
                if (!seenDw.contains(key)) {
                    seenDw.insert(key);
                    dwEps.append({sNum, eNum, fullEpUrl});
                }
            }

            if (dwEps.isEmpty()) return {};

            std::sort(dwEps.begin(), dwEps.end(), [](const DwEpItem &a, const DwEpItem &b) {
                if (a.season != b.season) return a.season < b.season;
                return a.ep < b.ep;
            });

            int maxSeason = 1;
            for (const auto &de : dwEps) {
                if (de.season > maxSeason) maxSeason = de.season;
            }

            QVariantList epList;
            for (const auto &de : dwEps) {
                QVariantMap map;
                map["season"] = de.season;
                map["episode"] = de.ep;
                map["title"] = QString("%1 - %2. Sezon %3. Bölüm").arg(seriesTitle).arg(de.season).arg(de.ep);
                map["label"] = (maxSeason > 1) ? QString("S%1 B%2").arg(de.season).arg(de.ep) : QString("%1. Bölüm").arg(de.ep);
                map["url"] = de.url;
                map["isDirect"] = false;
                map["referer"] = baseHost + "/";
                epList.append(map);
            }
            return epList;
        };

        if (k.isEmpty() || ciphertext.isEmpty() || ivHex.isEmpty() || saltHex.isEmpty()) {
            QVariantList epList = parseDiziwatchEpisodes(title);
            if (!epList.isEmpty()) {
                m_pendingEpisodes = epList;
                QString firstEpUrl = epList.first().toMap().value("url").toString();
                startDiziwatchResolve(QUrl(firstEpUrl));
                return;
            }

            failAnalysis("Diziwatch video parametreleri okunamadi.");
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        if (m_pendingEpisodes.isEmpty()) {
            QVariantList epList = parseDiziwatchEpisodes(title);
            if (epList.size() > 1) {
                m_pendingEpisodes = epList;
            }
        }

        QString decryptedUrl = decryptDiziwatch(k, saltHex, ivHex, ciphertext);
        if (decryptedUrl.isEmpty()) {
            failAnalysis("Diziwatch video akisi cozulemedi.");
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        if (decryptedUrl.startsWith("//")) {
            decryptedUrl = "https:" + decryptedUrl;
        }

        startPichiveResolve(QUrl(decryptedUrl), title, poster);
    });
}

void UrlAnalyzer::startPichiveResolve(const QUrl &iframeUrl, const QString &title, const QString &thumb) {
    m_pageReferer = iframeUrl.toString();

    QNetworkRequest request(iframeUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Accept-Language", "tr-TR,tr;q=0.9,en-US;q=0.8,en;q=0.7");
    request.setRawHeader("Referer", "https://diziwatch.app/");
    request.setRawHeader("Sec-Fetch-Dest", "iframe");
    request.setRawHeader("Sec-Fetch-Mode", "navigate");
    request.setRawHeader("Sec-Fetch-Site", "cross-site");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, iframeUrl, title, thumb]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode != 200 || data.isEmpty()) {
            failAnalysis(QString("Video oynatici yuklenemedi (HTTP %1).").arg(statusCode));
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        QString html = QString::fromUtf8(data);

        QRegularExpression npRe(R"(window\.NP_CONFIG\s*=\s*(\{.*?\});\s*(?:window|var|<))", QRegularExpression::DotMatchesEverythingOption);
        auto mNp = npRe.match(html);
        if (mNp.hasMatch()) {
            QByteArray npJsonBytes = mNp.captured(1).trimmed().toUtf8();
            QJsonDocument npDoc = QJsonDocument::fromJson(npJsonBytes);
            if (npDoc.isObject()) {
                QJsonObject npObj = npDoc.object();
                if (html.contains("NP_GATE") && npObj.value("gate").isObject()) {
                    failAnalysis("Bu Diziwatch bölümü anti-bot / proof-of-work koruması (NP_GATE) kullandığı için otomatik indirilemiyor. Farklı bir anime veya klasik oynatıcılı bölüm deneyin.");
                    m_isAnalyzing = false;
                    emit analyzingChanged();
                    return;
                }
                QJsonArray sources = npObj.value("sources").toArray();
                QString masterUrl;
                if (!sources.isEmpty()) {
                    masterUrl = sources.first().toObject().value("master").toString();
                }

                if (!masterUrl.isEmpty()) {
                    QString npTitle = npObj.value("title").toString();
                    QString npSubtitle = npObj.value("subtitle").toString();
                    QString fullTitle = title;
                    if (!npTitle.isEmpty()) {
                        fullTitle = npTitle;
                        if (!npSubtitle.isEmpty()) {
                            fullTitle += " " + npSubtitle;
                        }
                    }

                    QString posterUrl = thumb;
                    QString npPoster = npObj.value("poster").toString();
                    if (!npPoster.isEmpty()) {
                        posterUrl = npPoster;
                    }

                    QString finalReferer = QUrl(iframeUrl).adjusted(QUrl::RemovePath | QUrl::RemoveQuery).toString();
                    if (!finalReferer.endsWith("/")) finalReferer += "/";

                    setupStreamMediaInfo(masterUrl, fullTitle, "Diziwatch", posterUrl, finalReferer);

                    if (m_currentInfo) {
                        m_currentInfo->setAvailableHeights({1080, 720, 480});
                        m_currentInfo->setMaxHeight(1080);
                        if (!m_pendingEpisodes.isEmpty()) {
                            m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
                        }
                        populateWebStreamOptions(m_currentInfo);
                    }
                    return;
                }
            }
        }

        QRegularExpression opRe(R"(openPlayer\s*\(\s*['"]([^'"]+)['"])");
        auto mOp = opRe.match(html);
        if (mOp.hasMatch()) {
            QString playlistToken = mOp.captured(1);
            QString sourceApiUrl = QString("https://%1/source2.php?v=%2")
                .arg(iframeUrl.host(), QString::fromUtf8(QUrl::toPercentEncoding(playlistToken)));

            fetchPichiveSource(sourceApiUrl, iframeUrl.toString(), title, thumb);
            return;
        }

        QRegularExpression directMasterRe(R"raw("(https?://[^"]+/nm\.php\?v=[^"]+)")raw");
        auto mDm = directMasterRe.match(html);
        if (mDm.hasMatch()) {
            QString masterUrl = mDm.captured(1);
            QString finalReferer = QUrl(iframeUrl).adjusted(QUrl::RemovePath | QUrl::RemoveQuery).toString();
            if (!finalReferer.endsWith("/")) finalReferer += "/";

            setupStreamMediaInfo(masterUrl, title, "Diziwatch", thumb, finalReferer);
            if (m_currentInfo) {
                m_currentInfo->setAvailableHeights({1080, 720, 480});
                m_currentInfo->setMaxHeight(1080);
                populateWebStreamOptions(m_currentInfo);
            }
            return;
        }

        failAnalysis("Video akisi (Pichive oynatici) cozulemedi.");
        m_isAnalyzing = false;
        emit analyzingChanged();
    });
}

void UrlAnalyzer::fetchPichiveSource(const QString &sourceUrl, const QString &iframeUrl, const QString &title, const QString &thumb) {
    QNetworkRequest request((QUrl(sourceUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "application/json, text/javascript, */*; q=0.01");
    request.setRawHeader("Referer", iframeUrl.toUtf8());
    request.setRawHeader("X-Requested-With", "XMLHttpRequest");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, iframeUrl, title, thumb]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode != 200 || data.isEmpty()) {
            failAnalysis(QString("Video akis listesi alinamadi (HTTP %1).").arg(statusCode));
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isObject()) {
            failAnalysis("Gecersiz video kaynagi.");
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        QJsonObject root = doc.object();
        QJsonArray playlist = root.value("playlist").toArray();
        if (playlist.isEmpty()) {
            failAnalysis("Bu video icin oynatma kaynagi bulunamadi.");
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        QJsonObject firstItem = playlist.first().toObject();
        QJsonArray sources = firstItem.value("sources").toArray();
        if (sources.isEmpty()) {
            failAnalysis("Video akisi bulunamadi.");
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        QJsonObject firstSource = sources.first().toObject();
        QString streamFile = firstSource.value("file").toString();
        if (streamFile.isEmpty()) {
            failAnalysis("Video dosyasi gecersiz.");
            m_isAnalyzing = false;
            emit analyzingChanged();
            return;
        }

        streamFile.replace("m.php", "master.m3u8");

        QString posterUrl = thumb;
        QString itemImage = firstItem.value("image").toString();
        if (posterUrl.isEmpty() && !itemImage.isEmpty()) {
            posterUrl = itemImage;
        }

        QString sourceTitle = firstSource.value("title").toString();
        QString cleanTitle = title;
        cleanTitle.replace(QStringLiteral("\\\""), QStringLiteral("\""));
        if (cleanTitle.contains(QStringLiteral("\\u"))) {
            QJsonDocument tDoc = QJsonDocument::fromJson(QByteArray("[\"") + cleanTitle.toUtf8() + QByteArray("\"]"));
            if (tDoc.isArray() && !tDoc.array().isEmpty()) {
                cleanTitle = tDoc.array().first().toString();
            }
        }

        QString finalReferer = QUrl(iframeUrl).adjusted(QUrl::RemovePath | QUrl::RemoveQuery).toString();
        if (!finalReferer.endsWith("/")) finalReferer += "/";

        setupStreamMediaInfo(streamFile, cleanTitle, "Diziwatch", posterUrl, finalReferer);

        if (m_currentInfo) {
            m_currentInfo->setAvailableHeights({1080, 480});
            m_currentInfo->setMaxHeight(1080);
            if (!m_pendingEpisodes.isEmpty()) {
                m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
            }
            populateWebStreamOptions(m_currentInfo);
        }
    });
}

void UrlAnalyzer::startSonanimeResolve(const QUrl &url) {
    m_pageReferer = "https://sonanime.com/";
    QString urlStr = url.toString().trimmed();

    QRegularExpression sonanimeUrlRe(R"(sonanime\.com/anime/([a-zA-Z0-9_\-]+)(?:/season/(\d+))?(?:/episode/(\d+))?)", QRegularExpression::CaseInsensitiveOption);
    auto match = sonanimeUrlRe.match(urlStr);

    QString animeSlug;
    int seasonNum = 1;
    int episodeNum = 1;

    if (match.hasMatch()) {
        animeSlug = match.captured(1).trimmed();
        if (!match.captured(2).trimmed().isEmpty()) {
            seasonNum = match.captured(2).toInt();
        }
        if (!match.captured(3).trimmed().isEmpty()) {
            episodeNum = match.captured(3).toInt();
        }
    }

    if (animeSlug.isEmpty()) {
        startWebPageScrape(url);
        return;
    }

    int targetSeason = (seasonNum > 0) ? seasonNum : 1;
    int targetEp = (episodeNum > 0) ? episodeNum : 1;

    QString apiUrl = QString("https://api.sonanime.com/api/anime/link/%1").arg(animeSlug);
    QNetworkRequest request((QUrl(apiUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "application/json, text/plain, */*");
    request.setRawHeader("Referer", "https://sonanime.com/");
    request.setRawHeader("Origin", "https://sonanime.com");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, animeSlug, targetSeason, targetEp]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode == 200 && !data.isEmpty()) {
            QJsonDocument doc = QJsonDocument::fromJson(data);
            if (doc.isObject()) {
                QJsonObject rootObj = doc.object();
                QString animeName = rootObj.value("anime_name").toString().trimmed();
                if (animeName.isEmpty()) {
                    animeName = rootObj.value("anime_name_en").toString().trimmed();
                }
                if (animeName.isEmpty()) {
                    animeName = animeSlug;
                }

                QString poster = rootObj.value("anime_photo").toString().trimmed();

                QJsonArray episodes = rootObj.value("episodes").toArray();
                if (!episodes.isEmpty()) {
                    QJsonObject matchedEp;
                    for (const QJsonValue &eVal : episodes) {
                        QJsonObject ep = eVal.toObject();
                        int s = ep.value("anime_season").toInt();
                        int epNum = ep.value("episode_number").toInt();
                        if (s == targetSeason && epNum == targetEp) {
                            matchedEp = ep;
                            break;
                        }
                    }

                    if (matchedEp.isEmpty()) {
                        for (const QJsonValue &eVal : episodes) {
                            QJsonObject ep = eVal.toObject();
                            int epNum = ep.value("episode_number").toInt();
                            if (epNum == targetEp) {
                                matchedEp = ep;
                                break;
                            }
                        }
                    }

                    // Fallback to first episode if still not found
                    if (matchedEp.isEmpty()) {
                        matchedEp = episodes.first().toObject();
                    }

                    int foundSeason = matchedEp.value("anime_season").toInt();
                    int foundEp = matchedEp.value("episode_number").toInt();
                    if (foundSeason <= 0) foundSeason = targetSeason;
                    if (foundEp <= 0) foundEp = targetEp;

                    QString bestUrl;
                    int maxHeight = 0;
                    QList<int> availableHeights;

                    static const struct {
                        const char *key;
                        int height;
                    } resMap[] = {
                        {"episode_link_1080", 1080},
                        {"episode_link_720", 720},
                        {"episode_link_480", 480},
                        {"episode_link_360", 360}
                    };

                    for (const auto &item : resMap) {
                        QString link = matchedEp.value(item.key).toString().trimmed();
                        if (!link.isEmpty()) {
                            availableHeights.append(item.height);
                            if (bestUrl.isEmpty()) {
                                bestUrl = link;
                                maxHeight = item.height;
                            }
                        }
                    }

                    if (!bestUrl.isEmpty()) {
                        m_isAnalyzing = false;
                        emit analyzingChanged();

                        if (m_currentInfo) {
                            m_currentInfo->deleteLater();
                        }
                        m_currentInfo = new MediaInfo(this);
                        m_currentInfo->setUrl(bestUrl);

                        QString formattedTitle = animeName;
                        if (foundSeason > 0 && foundEp > 0) {
                            formattedTitle += QString(" - %1. Sezon %2. Bölüm").arg(foundSeason).arg(foundEp);
                        } else if (foundEp > 0) {
                            formattedTitle += QString(" - %1. Bölüm").arg(foundEp);
                        }

                        m_currentInfo->setTitle(formattedTitle);
                        m_currentInfo->setAuthor("SonAnime");
                        m_currentInfo->setThumbnailUrl(poster);
                        m_currentInfo->setIsDirectFile(true);
                        m_currentInfo->setReferer("https://sonanime.com/");
                        m_currentInfo->setMaxHeight(maxHeight);
                        m_currentInfo->setAvailableHeights(availableHeights);

                        struct SonEpEntry {
                            int season;
                            int ep;
                            QString url;
                        };
                        QList<SonEpEntry> sonEntries;
                        int maxSeasonNum = 1;
                        for (const QJsonValue &eVal : episodes) {
                            QJsonObject epObj = eVal.toObject();
                            int s = epObj.value("anime_season").toInt(1);
                            int epNum = epObj.value("episode_number").toInt(0);
                            if (s <= 0) s = 1;
                            if (epNum <= 0) continue;
                            QString epBestUrl;
                            for (const auto &item : resMap) {
                                QString link = epObj.value(item.key).toString().trimmed();
                                if (!link.isEmpty()) { epBestUrl = link; break; }
                            }
                            if (!epBestUrl.isEmpty()) {
                                if (s > maxSeasonNum) maxSeasonNum = s;
                                sonEntries.append({s, epNum, epBestUrl});
                            }
                        }
                        std::sort(sonEntries.begin(), sonEntries.end(), [](const SonEpEntry &a, const SonEpEntry &b) {
                            if (a.season != b.season) return a.season < b.season;
                            return a.ep < b.ep;
                        });
                        QVariantList epList;
                        for (const auto &se : sonEntries) {
                            QVariantMap map;
                            map["season"] = se.season;
                            map["episode"] = se.ep;
                            map["title"] = QString("%1 - %2. Sezon %3. Bölüm").arg(animeName).arg(se.season).arg(se.ep);
                            map["label"] = (maxSeasonNum > 1) ? QString("S%1 B%2").arg(se.season).arg(se.ep) : QString("%1. Bölüm").arg(se.ep);
                            map["url"] = se.url;
                            map["isDirect"] = true;
                            map["referer"] = "https://sonanime.com/";
                            epList.append(map);
                        }
                        if (epList.size() > 1) {
                            m_currentInfo->setAvailableEpisodes(epList);
                        }

                        populateDirectFileOptions(m_currentInfo, 0, "video/mp4", formattedTitle + ".mp4");

                        emit mediaInfoChanged();
                        emit analysisSuccess(m_currentInfo);
                        return;
                    }
                }
            }
        }

        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis(QString("SonAnime: %1 için video akışı bulunamadı.").arg(animeSlug));
    });
}

void UrlAnalyzer::startOpenaniResolve(const QUrl &url) {
    m_pageReferer = "https://openani.me/";
    QString urlStr = url.toString().trimmed();

    QRegularExpression openaniRe(R"(openani\.me/anime/([^/?#]+)(?:/(\d+))?(?:/(\d+))?)", QRegularExpression::CaseInsensitiveOption);
    auto m = openaniRe.match(urlStr);

    QString slug;
    int seasonNum = 1;
    int episodeNum = 1;

    if (m.hasMatch()) {
        slug = m.captured(1).trimmed();
        if (!m.captured(2).trimmed().isEmpty()) {
            seasonNum = m.captured(2).toInt();
        }
        if (!m.captured(3).trimmed().isEmpty()) {
            episodeNum = m.captured(3).toInt();
        }
    }

    if (slug.isEmpty()) {
        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("Geçersiz OpenAnime bağlantısı.");
        return;
    }

    int targetSeason = (seasonNum > 0) ? seasonNum : 1;
    int targetEp = (episodeNum > 0) ? episodeNum : 1;

    QString pageUrl = QString("https://openani.me/anime/%1/%2/%3").arg(slug).arg(targetSeason).arg(targetEp);
    QNetworkRequest request((QUrl(pageUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://openani.me/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, slug, targetSeason, targetEp]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode >= 200 && statusCode < 400 && !data.isEmpty()) {
            QString html = QString::fromUtf8(data);

            QString animeName;
            int idxMeta = html.indexOf("animeMeta:{");
            if (idxMeta != -1) {
                QString metaSnippet = html.mid(idxMeta, 3000);
                static const QStringList nameKeys = {"turkish", "english", "romaji", "originalName", "japanese"};
                for (const QString &k : nameKeys) {
                    QRegularExpression kRe(QString(R"(%1\s*:\s*["']([^"']+)["'])").arg(k), QRegularExpression::CaseInsensitiveOption);
                    auto km = kRe.match(metaSnippet);
                    if (km.hasMatch() && !km.captured(1).trimmed().isEmpty()) {
                        animeName = km.captured(1).trimmed();
                        break;
                    }
                }
            }
            if (animeName.isEmpty()) {
                QRegularExpression nameRe(R"((?:turkish|english|romaji|originalName)\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
                auto nm = nameRe.match(html);
                if (nm.hasMatch()) {
                    animeName = nm.captured(1).trimmed();
                }
            }
            if (animeName.isEmpty()) {
                animeName = slug;
                animeName.replace('-', ' ');
                if (!animeName.isEmpty()) animeName[0] = animeName[0].toUpper();
            }

            QString poster;
            QRegularExpression bannerRe(R"(banner\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto bnm = bannerRe.match(html);
            if (bnm.hasMatch()) {
                poster = bnm.captured(1).trimmed();
            } else {
                QRegularExpression avatarRe(R"(avatar\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
                auto avm = avatarRe.match(html);
                if (avm.hasMatch()) poster = avm.captured(1).trimmed();
            }

            QString epName;
            QRegularExpression epNameRe(R"(episodeData\s*:\s*\{[^}]*?name\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto epm = epNameRe.match(html);
            if (epm.hasMatch()) {
                epName = epm.captured(1).trimmed();
            }

            QString cdnLink;
            QRegularExpression cdnRe(R"((?:CDN_LINK|DOWNLOAD_LINK)\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto cdnM = cdnRe.match(html);
            if (cdnM.hasMatch()) {
                cdnLink = cdnM.captured(1).trimmed();
            } else {
                QRegularExpression rndCdnRe(R"(random_cdn_host\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
                auto rndM = rndCdnRe.match(html);
                if (rndM.hasMatch()) {
                    cdnLink = rndM.captured(1).trimmed() + "/animes/";
                }
            }

            int idxFiles = html.indexOf("files:[");
            QString bestFile;
            int maxHeight = 0;
            qint64 bestSize = 0;
            QList<int> availableHeights;

            if (idxFiles != -1 && !cdnLink.isEmpty()) {
                int endFiles = html.indexOf(']', idxFiles);
                QString filesStr = (endFiles != -1) ? html.mid(idxFiles, endFiles - idxFiles + 1) : html.mid(idxFiles, 1500);

                QRegularExpression objRe(R"(\{([^{}]+)\})");
                auto it = objRe.globalMatch(filesStr);
                while (it.hasNext()) {
                    QString objStr = it.next().captured(1);

                    QRegularExpression resRe(R"(resolution\s*:\s*(\d+))", QRegularExpression::CaseInsensitiveOption);
                    QRegularExpression fileRe(R"(file\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
                    QRegularExpression sizeRe(R"(size\s*:\s*(\d+))", QRegularExpression::CaseInsensitiveOption);

                    auto rm = resRe.match(objStr);
                    auto fm = fileRe.match(objStr);
                    auto sm = sizeRe.match(objStr);

                    if (rm.hasMatch() && fm.hasMatch()) {
                        int res = rm.captured(1).toInt();
                        QString fpath = fm.captured(1).trimmed();
                        fpath = fpath.section('?', 0, 0); // Strip ?big=1 or query params
                        qint64 sz = sm.hasMatch() ? sm.captured(1).toLongLong() : 0;

                        availableHeights.append(res);
                        if (res > maxHeight || bestFile.isEmpty()) {
                            maxHeight = res;
                            bestFile = fpath;
                            bestSize = sz;
                        }
                    }
                }
            }

            if (!bestFile.isEmpty()) {
                QString cleanCdn = cdnLink.trimmed();
                while (cleanCdn.endsWith('/')) cleanCdn.chop(1);
                QString videoUrl = QString("%1/%2/%3/%4").arg(cleanCdn, slug, QString::number(targetSeason), bestFile);

                m_isAnalyzing = false;
                emit analyzingChanged();

                if (m_currentInfo) {
                    m_currentInfo->deleteLater();
                }
                m_currentInfo = new MediaInfo(this);
                m_currentInfo->setUrl(videoUrl);

                QString formattedTitle = animeName;
                formattedTitle += QString(" - %1. Sezon %2. Bölüm").arg(targetSeason).arg(targetEp);
                if (!epName.isEmpty() && epName != QString::number(targetEp)) {
                    formattedTitle += QString(" (%1)").arg(epName);
                }

                m_currentInfo->setTitle(formattedTitle);
                m_currentInfo->setAuthor("OpenAnime");
                m_currentInfo->setThumbnailUrl(poster);
                m_currentInfo->setIsDirectFile(true);
                m_currentInfo->setReferer("https://openani.me/");
                m_currentInfo->setMaxHeight(maxHeight);
                m_currentInfo->setAvailableHeights(availableHeights);

                struct OaSeasonInfo { int seasonNum; int epCount; };
                QList<OaSeasonInfo> oaSeasons;
                QSet<int> seenOaSeasons;

                QRegularExpression oaSeasonsBlockRe(R"(seasons\s*:\s*\[(\{\s*season_number\s*:[^\]]+)\])");
                auto oaSbMatch = oaSeasonsBlockRe.match(html);
                if (oaSbMatch.hasMatch()) {
                    QString block = oaSbMatch.captured(1);
                    QRegularExpression oaItemRe(R"(\{[^{}]*?season_number\s*:\s*(\d+)[^{}]*?episode_count\s*:\s*(\d+)[^{}]*?\})");
                    auto itS = oaItemRe.globalMatch(block);
                    while (itS.hasNext()) {
                        auto sm = itS.next();
                        int sNum = sm.captured(1).toInt();
                        int eCnt = sm.captured(2).toInt();
                        if (sNum > 0 && eCnt > 0 && !seenOaSeasons.contains(sNum)) {
                            seenOaSeasons.insert(sNum);
                            oaSeasons.append({sNum, eCnt});
                        }
                    }
                }

                QVariantList epList;
                if (!oaSeasons.isEmpty()) {
                    std::sort(oaSeasons.begin(), oaSeasons.end(), [](const OaSeasonInfo &a, const OaSeasonInfo &b) {
                        return a.seasonNum < b.seasonNum;
                    });
                    bool multiSeason = (oaSeasons.size() > 1 || oaSeasons.first().seasonNum > 1);
                    for (const auto &si : oaSeasons) {
                        for (int eNum = 1; eNum <= si.epCount; ++eNum) {
                            QVariantMap map;
                            map["season"] = si.seasonNum;
                            map["episode"] = eNum;
                            map["title"] = QString("%1 - %2. Sezon %3. Bölüm").arg(animeName).arg(si.seasonNum).arg(eNum);
                            map["label"] = multiSeason ? QString("S%1 B%2").arg(si.seasonNum).arg(eNum) : QString("%1. Bölüm").arg(eNum);
                            bool isCurrentResolved = (si.seasonNum == targetSeason && eNum == targetEp);
                            map["url"] = isCurrentResolved ? videoUrl : QString("https://openani.me/anime/%1/%2/%3").arg(slug).arg(si.seasonNum).arg(eNum);
                            map["isDirect"] = isCurrentResolved;
                            map["referer"] = "https://openani.me/";
                            epList.append(map);
                        }
                    }
                } else {
                    // Fallback: scan single-season episode links or episodeNumber occurrences in HTML
                    QSet<int> foundEpNums;
                    QRegularExpression oaEpLinkRe(QString(R"(/anime/%1/%2/(\d+))").arg(QRegularExpression::escape(slug)).arg(targetSeason));
                    auto oaIt = oaEpLinkRe.globalMatch(html);
                    while (oaIt.hasNext()) {
                        int eNum = oaIt.next().captured(1).toInt();
                        if (eNum > 0 && eNum <= 2000) foundEpNums.insert(eNum);
                    }
                    QRegularExpression oaEpJsonRe(R"(episodeNumber\s*:\s*(\d+))");
                    auto oaIt2 = oaEpJsonRe.globalMatch(html);
                    while (oaIt2.hasNext()) {
                        int eNum = oaIt2.next().captured(1).toInt();
                        if (eNum > 0 && eNum <= 2000) foundEpNums.insert(eNum);
                    }
                    QList<int> sortedEps = foundEpNums.values();
                    std::sort(sortedEps.begin(), sortedEps.end());
                    for (int eNum : sortedEps) {
                        QVariantMap map;
                        map["season"] = targetSeason;
                        map["episode"] = eNum;
                        map["title"] = QString("%1 - %2. Sezon %3. Bölüm").arg(animeName).arg(targetSeason).arg(eNum);
                        map["label"] = QString("%1. Bölüm").arg(eNum);
                        map["url"] = (eNum == targetEp) ? videoUrl : QString("https://openani.me/anime/%1/%2/%3").arg(slug).arg(targetSeason).arg(eNum);
                        map["isDirect"] = (eNum == targetEp);
                        map["referer"] = "https://openani.me/";
                        epList.append(map);
                    }
                }

                if (epList.size() > 1) {
                    m_currentInfo->setAvailableEpisodes(epList);
                }

                populateDirectFileOptions(m_currentInfo, bestSize, "video/mp4", formattedTitle + ".mp4");

                emit mediaInfoChanged();
                emit analysisSuccess(m_currentInfo);
                return;
            }
        }

        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis(QString("OpenAnime: %1 (Sezon %2, Bölüm %3) için video akışı bulunamadı.").arg(slug).arg(targetSeason).arg(targetEp));
    });
}

void UrlAnalyzer::resolveDoodstreamPass(const QUrl &embedUrl, const QString &passPath, const QString &token, const QString &title, const QString &thumb, const QString &authorName) {
    QUrl passUrl = embedUrl.resolved(QUrl(passPath));
    QNetworkRequest request(passUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Referer", embedUrl.toString().toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, embedUrl, token, title, thumb, authorName]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString data = QString::fromUtf8(reply->readAll()).trimmed();
        reply->deleteLater();

        if (statusCode >= 200 && statusCode < 400 && data.startsWith("http")) {
            static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
            QString randStr;
            for (int i = 0; i < 10; ++i) {
                randStr += chars[QRandomGenerator::global()->bounded((int)sizeof(chars) - 1)];
            }
            qint64 expiry = QDateTime::currentMSecsSinceEpoch();
            QString finalVideoUrl = data + randStr + "?token=" + token + "&expiry=" + QString::number(expiry);

            m_isAnalyzing = false;
            emit analyzingChanged();

            QString finalTitle = !m_overrideTitle.isEmpty() ? m_overrideTitle : (title.isEmpty() ? "PlayMogo Video" : title);
            QString finalAuthor = !m_overrideAuthor.isEmpty() ? m_overrideAuthor : authorName;
            QString finalThumb = !m_overrideThumb.isEmpty() ? m_overrideThumb : thumb;

            if (m_currentInfo) {
                m_currentInfo->deleteLater();
            }
            m_currentInfo = new MediaInfo(this);
            m_currentInfo->setUrl(finalVideoUrl);
            m_currentInfo->setTitle(finalTitle);
            m_currentInfo->setAuthor(finalAuthor);
            m_currentInfo->setThumbnailUrl(finalThumb);
            m_currentInfo->setIsDirectFile(true);
            m_currentInfo->setReferer(embedUrl.toString());

            populateDirectFileOptions(m_currentInfo, 0, "video/mp4", finalTitle + ".mp4");
            if (m_pendingEpisodes.size() > 1) {
                m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
            }

            emit mediaInfoChanged();
            emit analysisSuccess(m_currentInfo);
        } else {
            // Fallback to yt-dlp probe
            startYtDlpProbe(embedUrl.toString());
        }
    });
}

void UrlAnalyzer::startPlaymogoResolve(const QUrl &url) {
    m_pageReferer = "https://playmogo.com/";
    QString urlStr = url.toString().trimmed();

    QRegularExpression idRe(R"(playmogo\.com/(?:[evd]/|embed/)?([a-zA-Z0-9]+))", QRegularExpression::CaseInsensitiveOption);
    auto m = idRe.match(urlStr);
    QString embedId;
    if (m.hasMatch()) {
        embedId = m.captured(1).trimmed();
    }

    QUrl targetUrl = url;
    if (!embedId.isEmpty() && !urlStr.contains("/e/" + embedId)) {
        targetUrl = QUrl(QString("https://playmogo.com/e/%1").arg(embedId));
    }

    QNetworkRequest request(targetUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://playmogo.com/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, origTargetUrl = targetUrl]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        // doodstream.com/e/... redirects to playmogo.com/e/...; pass_md5 tokens are bound to the final host
        QUrl targetUrl = reply->url().isValid() ? reply->url() : origTargetUrl;
        reply->deleteLater();

        if (statusCode >= 200 && statusCode < 400 && !data.isEmpty()) {
            QString html = QString::fromUtf8(data);

            QString title;
            QRegularExpression titleRe(R"(<title[^>]*>(.*?)</title>)", QRegularExpression::CaseInsensitiveOption);
            auto tm = titleRe.match(html);
            if (tm.hasMatch()) {
                title = tm.captured(1).trimmed();
                title.remove(QRegularExpression(R"(\s*[-|]\s*(?:DoodStream|PlayMogo).*$)", QRegularExpression::CaseInsensitiveOption));
                title = title.trimmed();
            }

            QString thumb;
            QRegularExpression thumbRe(R"(splash/([a-zA-Z0-9_.]+\.(?:jpg|png|webp)))", QRegularExpression::CaseInsensitiveOption);
            auto thm = thumbRe.match(html);
            if (thm.hasMatch()) {
                thumb = "https://imgds.net/splash/" + thm.captured(1);
            }

            // Extract pass_md5 path
            QRegularExpression passRe(R"((?:/pass_md5/|/pass/)[a-zA-Z0-9\-_/]+)", QRegularExpression::CaseInsensitiveOption);
            auto pm = passRe.match(html);

            QString token;
            QRegularExpression tokenRe(R"((?:token\s*=\s*['"]|makePlay\(\)[^}]+token=)([a-zA-Z0-9]+))", QRegularExpression::CaseInsensitiveOption);
            auto tkm = tokenRe.match(html);
            if (tkm.hasMatch()) {
                token = tkm.captured(1);
            }

            if (pm.hasMatch()) {
                QString passPath = pm.captured(0);
                if (token.isEmpty()) {
                    QStringList parts = passPath.split('/', Qt::SkipEmptyParts);
                    if (parts.size() >= 3) {
                        token = parts.last();
                    }
                }
                resolveDoodstreamPass(targetUrl, passPath, token, title, thumb, "PlayMogo");
                return;
            }
        }

        // Fallback to yt-dlp probe
        startYtDlpProbe(targetUrl.toString());
    });
}

void UrlAnalyzer::startAnimecixResolve(const QUrl &url) {
    QString urlStr = url.toString();

    int titleId = 0;
    int seasonNum = 0;
    int episodeNum = 0;

    QRegularExpression titleRe(R"(animecix\.(?:tv|com|net)/titles/(\d+))", QRegularExpression::CaseInsensitiveOption);
    auto mTitle = titleRe.match(urlStr);
    if (mTitle.hasMatch()) {
        titleId = mTitle.captured(1).toInt();
    }

    QRegularExpression seasonRe(R"(/season/(\d+))", QRegularExpression::CaseInsensitiveOption);
    auto mSeason = seasonRe.match(urlStr);
    if (mSeason.hasMatch()) {
        seasonNum = mSeason.captured(1).toInt();
    }

    QRegularExpression epRe(R"(/episode/(\d+))", QRegularExpression::CaseInsensitiveOption);
    auto mEp = epRe.match(urlStr);
    if (mEp.hasMatch()) {
        episodeNum = mEp.captured(1).toInt();
    }

    if (titleId <= 0) {
        startWebPageScrape(url);
        return;
    }

    int targetSeason = (seasonNum > 0) ? seasonNum : 1;
    int targetEp = (episodeNum > 0) ? episodeNum : 1;
    bool isEpisodeSpecific = (seasonNum > 0 || episodeNum > 0);

    QString episodesApiUrl = QString("https://animecix.tv/secure/batch-download/%1/episodes").arg(titleId);
    QNetworkRequest request((QUrl(episodesApiUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "application/json, text/plain, */*");
    request.setRawHeader("Referer", url.toString().toUtf8());
    request.setRawHeader("sec-ch-ua", "\"Google Chrome\";v=\"131\", \"Chromium\";v=\"131\", \"Not_A Brand\";v=\"24\"");
    request.setRawHeader("sec-ch-ua-mobile", "?0");
    request.setRawHeader("sec-ch-ua-platform", "\"Windows\"");
    request.setRawHeader("Sec-Fetch-Dest", "empty");
    request.setRawHeader("Sec-Fetch-Mode", "cors");
    request.setRawHeader("Sec-Fetch-Site", "same-origin");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, titleId, targetSeason, targetEp, isEpisodeSpecific, url]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        QString animeTitle = "Anime";
        QString episodeName;
        QString poster;
        QString tauId;

        if (statusCode == 200 && !data.isEmpty()) {
            QJsonDocument doc = QJsonDocument::fromJson(data);
            if (doc.isObject()) {
                QJsonObject rootObj = doc.object();
                QJsonObject titleObj = rootObj.value("title").toObject();
                if (!titleObj.value("name").toString().trimmed().isEmpty()) {
                    animeTitle = titleObj.value("name").toString().trimmed();
                }
                if (!titleObj.value("poster").toString().trimmed().isEmpty()) {
                    poster = titleObj.value("poster").toString().trimmed();
                }

                QJsonArray seasons = rootObj.value("seasons").toArray();
                if (!seasons.isEmpty()) {
                    struct AcxEpItem { int season; int ep; QString name; };
                    QList<AcxEpItem> allAcxEps;
                    int maxAcxSeason = 1;

                    for (const QJsonValue &sVal : seasons) {
                        QJsonObject sObj = sVal.toObject();
                        int sNum = sObj.value("number").toInt(1);
                        if (sNum > maxAcxSeason) maxAcxSeason = sNum;
                        QJsonArray episodes = sObj.value("episodes").toArray();
                        for (const QJsonValue &epVal : episodes) {
                            QJsonObject epObj = epVal.toObject();
                            int eNum = epObj.value("episode").toInt(0);
                            QString eName = epObj.value("name").toString().trimmed();
                            if (eNum > 0) {
                                allAcxEps.append({sNum, eNum, eName});
                            }
                            if (sNum == targetSeason && eNum == targetEp) {
                                episodeName = eName;
                                QString epPoster = epObj.value("poster").toString().trimmed();
                                if (!epPoster.isEmpty()) {
                                    poster = epPoster;
                                }

                                QRegularExpression tauPosterRe(R"(tau-video/(?:poster|thb)/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);
                                auto m = tauPosterRe.match(poster);
                                if (m.hasMatch()) {
                                    tauId = m.captured(1);
                                }
                            }
                        }
                    }

                    std::sort(allAcxEps.begin(), allAcxEps.end(), [](const AcxEpItem &a, const AcxEpItem &b) {
                        if (a.season != b.season) return a.season < b.season;
                        return a.ep < b.ep;
                    });
                    QVariantList epList;
                    QSet<QString> seenAcx;
                    for (const auto &ae : allAcxEps) {
                        QString key = QString("%1_%2").arg(ae.season).arg(ae.ep);
                        if (seenAcx.contains(key)) continue;
                        seenAcx.insert(key);

                        QVariantMap map;
                        map["season"] = ae.season;
                        map["episode"] = ae.ep;
                        QString epTitle = QString("%1 - S%2E%3").arg(animeTitle).arg(ae.season, 2, 10, QChar('0')).arg(ae.ep, 2, 10, QChar('0'));
                        if (!ae.name.isEmpty()) epTitle += " - " + ae.name;
                        map["title"] = epTitle;
                        map["label"] = (maxAcxSeason > 1) ? QString("S%1 B%2").arg(ae.season).arg(ae.ep) : QString("%1. Bölüm").arg(ae.ep);
                        map["url"] = QString("https://animecix.tv/titles/%1/season/%2/episode/%3").arg(titleId).arg(ae.season).arg(ae.ep);
                        map["isDirect"] = false;
                        map["referer"] = "https://tau-video.xyz/";
                        epList.append(map);
                    }
                    m_pendingEpisodes = epList;
                }
            }
        }

        QString directTauId = tauId;

        auto processVideoCandidates = [this, animeTitle, targetSeason, targetEp, episodeName, poster, directTauId](const QJsonArray &candidates) -> bool {
            QStringList tauIds;
            if (!directTauId.isEmpty()) {
                tauIds.append(directTauId);
            }
            QStringList primaryFallbacks;
            QStringList driveFallbacks;

            for (const QJsonValue &cVal : candidates) {
                QJsonObject cObj = cVal.toObject();
                if (cObj.value("category").toString().toLower() == "trailer") continue;
                QString embedUrl = cObj.value("url").toString().trimmed();
                if (embedUrl.isEmpty()) continue;

                QRegularExpression tauEmbedRe(R"(tau-video\.xyz/embed/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);
                auto m = tauEmbedRe.match(embedUrl);
                if (m.hasMatch()) {
                    QString tid = m.captured(1);
                    if (!tauIds.contains(tid)) {
                        tauIds.append(tid);
                    }
                    continue;
                }

                if (embedUrl.contains("ok.ru") || embedUrl.contains("sibnet.ru") || embedUrl.contains("vidmoly.") ||
                    embedUrl.contains("dailymotion.com") || embedUrl.contains("mp4upload") || embedUrl.contains("dood") ||
                    embedUrl.contains("uqload")) {
                    if (!primaryFallbacks.contains(embedUrl)) {
                        primaryFallbacks.append(embedUrl);
                    }
                } else if (embedUrl.contains("drive.google.com") || embedUrl.contains("docs.google.com") || embedUrl.contains("google.com/file")) {
                    if (!driveFallbacks.contains(embedUrl)) {
                        driveFallbacks.append(embedUrl);
                    }
                }
            }

            QStringList fallbackEmbeds;
            for (int i = 1; i < tauIds.size(); ++i) {
                fallbackEmbeds.append(QString("https://tau-video.xyz/embed/%1").arg(tauIds.at(i)));
            }
            fallbackEmbeds.append(primaryFallbacks);
            fallbackEmbeds.append(driveFallbacks);

            if (!tauIds.isEmpty()) {
                startTauVideoResolve(tauIds.first(), animeTitle, targetSeason, targetEp, episodeName, poster, fallbackEmbeds);
                return true;
            }

            if (!fallbackEmbeds.isEmpty()) {
                m_analyzingUrl = fallbackEmbeds.first();
                startYtDlpProbe(fallbackEmbeds.first());
                return true;
            }

            return false;
        };

        QString epVideosUrl = QString("https://animecix.tv/secure/episode-videos?titleId=%1&season=%2&episode=%3")
                                  .arg(titleId).arg(targetSeason).arg(targetEp);
        QNetworkRequest evReq((QUrl(epVideosUrl)));
        evReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
        evReq.setRawHeader("Accept", "application/json, text/plain, */*");
        evReq.setRawHeader("Referer", url.toString().toUtf8());
        evReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

        QNetworkReply *evReply = m_netManager.get(evReq);
        evReply->ignoreSslErrors();
        m_currentReply = evReply;

        connect(evReply, &QNetworkReply::finished, this, [this, evReply, processVideoCandidates, titleId, animeTitle, targetSeason, targetEp, isEpisodeSpecific, episodeName, poster, url, directTauId]() {
            if (m_currentReply == evReply) {
                m_currentReply = nullptr;
            }
            int evStatus = evReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            QByteArray evData = evReply->readAll();
            evReply->deleteLater();

            if (evStatus == 200 && !evData.isEmpty()) {
                QJsonDocument evDoc = QJsonDocument::fromJson(evData);
                QJsonArray evItems;
                if (evDoc.isArray()) {
                    evItems = evDoc.array();
                } else if (evDoc.isObject()) {
                    evItems = evDoc.object().value("data").toArray();
                    if (evItems.isEmpty()) {
                        evItems = evDoc.object().value("videos").toArray();
                    }
                }
                if (!evItems.isEmpty() && processVideoCandidates(evItems)) {
                    return;
                }
            }

            // Step 3: Fallback to secure/videos?titleId={titleId}&page={page}&perPage=200 with multi-page scan
            auto allCandidates = std::make_shared<QJsonArray>();
            auto fetchPage = std::make_shared<std::function<void(int)>>();
            *fetchPage = [this, fetchPage, allCandidates, processVideoCandidates, titleId, animeTitle, targetSeason, targetEp, isEpisodeSpecific, episodeName, poster, url, directTauId](int page) {
                QString videosApiUrl = QString("https://animecix.tv/secure/videos?titleId=%1&page=%2&perPage=200").arg(titleId).arg(page);
                QNetworkRequest vReq((QUrl(videosApiUrl)));
                vReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
                vReq.setRawHeader("Accept", "application/json, text/plain, */*");
                vReq.setRawHeader("Referer", url.toString().toUtf8());
                vReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

                QNetworkReply *vReply = m_netManager.get(vReq);
                vReply->ignoreSslErrors();
                m_currentReply = vReply;

                connect(vReply, &QNetworkReply::finished, this, [this, fetchPage, allCandidates, processVideoCandidates, vReply, titleId, animeTitle, targetSeason, targetEp, isEpisodeSpecific, episodeName, poster, url, directTauId, page]() {
                    if (m_currentReply == vReply) {
                        m_currentReply = nullptr;
                    }
                    int vStatus = vReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    QByteArray vData = vReply->readAll();
                    vReply->deleteLater();

                    int lastPage = 1;
                    if (vStatus == 200 && !vData.isEmpty()) {
                        QJsonDocument vDoc = QJsonDocument::fromJson(vData);
                        if (vDoc.isObject()) {
                            QJsonObject vObj = vDoc.object();
                            QJsonObject pagination = vObj.value("pagination").toObject();
                            lastPage = pagination.value("last_page").toInt(1);
                            QJsonArray items = pagination.value("data").toArray();
                            if (items.isEmpty()) {
                                items = vObj.value("data").toArray();
                            }

                            bool foundTauOnPage = !directTauId.isEmpty();
                            QRegularExpression tauCheckRe(R"(tau-video\.xyz/embed/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);

                            for (const QJsonValue &itemVal : items) {
                                QJsonObject item = itemVal.toObject();
                                if (item.value("category").toString().toLower() != "trailer") {
                                    bool matches = !isEpisodeSpecific ||
                                                   (item.value("season_num").toInt() == targetSeason && item.value("episode_num").toInt() == targetEp);
                                    if (matches) {
                                        allCandidates->append(item);
                                        if (tauCheckRe.match(item.value("url").toString()).hasMatch()) {
                                            foundTauOnPage = true;
                                        }
                                    }
                                }
                            }

                            if (!foundTauOnPage && page < lastPage && page < 12) {
                                (*fetchPage)(page + 1);
                                return;
                            }

                            if (!allCandidates->isEmpty() && processVideoCandidates(*allCandidates)) {
                                return;
                            }
                        }
                    }

                    // Step 4: Fallback to secure/first-video?titleId={titleId}&season={targetSeason}
                    QString fvUrl = QString("https://animecix.tv/secure/first-video?titleId=%1&season=%2").arg(titleId).arg(targetSeason);
                    QNetworkRequest fvReq((QUrl(fvUrl)));
                    fvReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
                    fvReq.setRawHeader("Accept", "application/json, text/plain, */*");
                    fvReq.setRawHeader("Referer", url.toString().toUtf8());
                    fvReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

                    QNetworkReply *fvReply = m_netManager.get(fvReq);
                    fvReply->ignoreSslErrors();
                    m_currentReply = fvReply;

                    connect(fvReply, &QNetworkReply::finished, this, [this, fvReply, animeTitle, targetSeason, targetEp, isEpisodeSpecific, episodeName, poster, url, vStatus]() {
                        if (m_currentReply == fvReply) {
                            m_currentReply = nullptr;
                        }
                        int fvStatus = fvReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                        QByteArray fvData = fvReply->readAll();
                        fvReply->deleteLater();

                        QString fvTauId;
                        QString fvEpName = episodeName;
                        QString fvPoster = poster;

                        if (fvStatus == 200 && !fvData.isEmpty()) {
                            QJsonDocument fvDoc = QJsonDocument::fromJson(fvData);
                            if (fvDoc.isObject()) {
                                QJsonObject fvObj = fvDoc.object();
                                QString embedUrl = fvObj.value("url").toString();
                                QRegularExpression tauEmbedRe(R"(tau-video\.xyz/embed/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);
                                auto m = tauEmbedRe.match(embedUrl);
                                if (m.hasMatch()) {
                                    fvTauId = m.captured(1);
                                }
                                QJsonObject epObj = fvObj.value("episode").toObject();
                                if (fvEpName.isEmpty() && !epObj.value("name").toString().isEmpty()) {
                                    fvEpName = epObj.value("name").toString();
                                }
                                if (fvPoster.isEmpty() && !epObj.value("poster").toString().isEmpty()) {
                                    fvPoster = epObj.value("poster").toString();
                                }
                            }
                        }

                        if (!fvTauId.isEmpty() && (targetEp == 1 || !isEpisodeSpecific)) {
                            startTauVideoResolve(fvTauId, animeTitle, targetSeason, targetEp, fvEpName, fvPoster);
                        } else {
                            m_isAnalyzing = false;
                            emit analyzingChanged();
                            if (vStatus == 0 || fvStatus == 0) {
                                failAnalysis("Animecix: Bağlantı kurulamadı (Eduroam veya güvenlik duvarı engeli). Lütfen Cloudflare WARP açmayı deneyin.");
                            } else {
                                failAnalysis(QString("Animecix: %1. Sezon %2. Bölüm akışı bulunamadı (Eduroam ağında iseniz Cloudflare WARP açmayı deneyin).").arg(targetSeason).arg(targetEp));
                            }
                        }
                    });
                });
            };

            (*fetchPage)(1);
        });
    });
}

void UrlAnalyzer::startTauVideoResolve(const QString &tauId, const QString &animeTitle, int season, int episode, const QString &epName, const QString &poster, const QStringList &fallbackEmbeds, const QVariantList &episodeList) {
    Q_UNUSED(episodeList);
    QString tauApiUrl = QString("https://tau-video.xyz/api/video/%1").arg(tauId);
    QNetworkRequest request((QUrl(tauApiUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Referer", "https://tau-video.xyz/");
    request.setRawHeader("Accept", "application/json, text/plain, */*");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, tauId, animeTitle, season, episode, epName, poster, fallbackEmbeds]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode == 200 && !data.isEmpty()) {
            QJsonDocument doc = QJsonDocument::fromJson(data);
            if (doc.isObject()) {
                QJsonObject obj = doc.object();
                QJsonArray urls = obj.value("urls").toArray();

                QString bestUrl;
                int maxHeight = 0;
                qint64 bestSize = 0;
                QList<int> availableHeights;

                QRegularExpression resNumRe(R"((\d{3,4}))");
                for (const QJsonValue &uVal : urls) {
                    QJsonObject uObj = uVal.toObject();
                    QString uStr = uObj.value("url").toString().trimmed();
                    QString uLabel = uObj.value("label").toString().toLower();
                    qint64 uSize = uObj.value("size").toInteger();
                    if (!uStr.isEmpty()) {
                        int h = 0;
                        auto rm = resNumRe.match(uLabel);
                        if (rm.hasMatch()) {
                            h = rm.captured(1).toInt();
                        }
                        if (h > 0 && !availableHeights.contains(h)) {
                            availableHeights.append(h);
                        }
                        if (bestUrl.isEmpty() || h > maxHeight) {
                            bestUrl = uStr;
                            maxHeight = h;
                            bestSize = uSize;
                        }
                    }
                }

                if (!bestUrl.isEmpty()) {
                    m_isAnalyzing = false;
                    emit analyzingChanged();

                    if (m_currentInfo) {
                        m_currentInfo->deleteLater();
                    }
                    m_currentInfo = new MediaInfo(this);
                    m_currentInfo->setUrl(bestUrl);

                    QString formattedTitle = animeTitle;
                    if (season > 0 && episode > 0) {
                        formattedTitle += QString(" - S%1E%2")
                            .arg(season, 2, 10, QChar('0'))
                            .arg(episode, 2, 10, QChar('0'));
                    }
                    if (!epName.isEmpty()) {
                        formattedTitle += " - " + epName;
                    }

                    QString finalPoster = poster;
                    if (finalPoster.isEmpty()) {
                        QJsonObject thumbsObj = obj.value("thumbnails").toObject();
                        finalPoster = thumbsObj.value("20").toString().trimmed();
                        if (finalPoster.isEmpty()) {
                            finalPoster = thumbsObj.value("0").toString().trimmed();
                        }
                    }
                    finalPoster.replace("image.tmdb.org/t/p/original/", "image.tmdb.org/t/p/w500/");

                    m_currentInfo->setTitle(formattedTitle);
                    m_currentInfo->setAuthor("Animecix (Tau Video)");
                    m_currentInfo->setThumbnailUrl(finalPoster);
                    m_currentInfo->setIsDirectFile(true);
                    m_currentInfo->setReferer("https://tau-video.xyz/");
                    if (maxHeight > 0) {
                        m_currentInfo->setMaxHeight(maxHeight);
                    }
                    if (!availableHeights.isEmpty()) {
                        m_currentInfo->setAvailableHeights(availableHeights);
                    }

                    double durSec = obj.value("duration").toDouble();
                    if (durSec > 0) {
                        int m = static_cast<int>(durSec) / 60;
                        int s = static_cast<int>(durSec) % 60;
                        m_currentInfo->setDuration(QString("%1:%2").arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0')));
                    }

                    populateDirectFileOptions(m_currentInfo, bestSize, "video/mp4", formattedTitle + ".mp4");
                    if (m_pendingEpisodes.size() > 1) {
                        m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
                    }

                    emit mediaInfoChanged();
                    emit analysisSuccess(m_currentInfo);
                    return;
                }
            }
        }

        // Automatic fallback: If this Tau Video ID failed or was unavailable, try next Tau Video mirror or alternative embed
        if (!fallbackEmbeds.isEmpty()) {
            QString altUrl = fallbackEmbeds.first();
            QStringList remaining = fallbackEmbeds.mid(1);
            QRegularExpression tauEmbedRe(R"(tau-video\.xyz/embed/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);
            auto m = tauEmbedRe.match(altUrl);
            if (m.hasMatch()) {
                startTauVideoResolve(m.captured(1), animeTitle, season, episode, epName, poster, remaining);
                return;
            }

            std::cout << "[UrlAnalyzer] Tau-Video endpoint blocked or unavailable (HTTP " << statusCode
                      << "). Auto-switching to alternative mirror: " << altUrl.toStdString() << std::endl;
            m_analyzingUrl = altUrl;
            startYtDlpProbe(altUrl);
            return;
        }

        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("Animecix: Video sunucusuna ulaşılamadı (Eduroam / ağ engeli tespit edildi). Lütfen Cloudflare WARP açarak tekrar deneyin.");
    });
}

namespace {
QString cleanAniarsivEpisodeLabel(const QString &rawAd, const QString &animeTitle, int epNum) {
    QString clean = rawAd.trimmed();
    if (!animeTitle.isEmpty() && clean.startsWith(animeTitle, Qt::CaseInsensitive)) {
        clean = clean.mid(animeTitle.length()).trimmed();
        while (!clean.isEmpty() && (clean.front() == '-' || clean.front() == ':' || clean.front() == QChar(0x2013) || clean.front() == QChar(0x2014))) {
            clean = clean.mid(1).trimmed();
        }
    }
    return clean.isEmpty() ? QString("%1. Bölüm").arg(epNum) : clean;
}

int parseAniarsivEpisodeNumber(const QJsonObject &epObj, const QString &epSlug, int fallbackIdx) {
    int idxVal = epObj.value("index").toInt(0);
    if (idxVal > 0) return idxVal;

    static const QRegularExpression adNumRe(R"((\d+)\.\s*B[öo]l[üu]m)", QRegularExpression::CaseInsensitiveOption);
    auto mAd = adNumRe.match(epObj.value("ad").toString());
    if (mAd.hasMatch()) return mAd.captured(1).toInt();

    static const QRegularExpression slugNumRe(R"(-(\d+)-bolum\b)", QRegularExpression::CaseInsensitiveOption);
    auto mSlug = slugNumRe.match(epSlug);
    if (mSlug.hasMatch()) return mSlug.captured(1).toInt();

    return fallbackIdx;
}

QVariantList buildAniarsivEpisodeList(const QJsonArray &bolumler, const QString &animeTitle, int seasonNum) {
    QVariantList epList;
    for (int i = 0; i < bolumler.size(); ++i) {
        QJsonObject epObj = bolumler.at(i).toObject();
        QString epSlug = epObj.value("slug").toString().trimmed();
        if (epSlug.isEmpty()) continue;

        int epNum = parseAniarsivEpisodeNumber(epObj, epSlug, i + 1);
        QString rawAd = epObj.value("ad").toString().trimmed();
        QString cleanLabel = cleanAniarsivEpisodeLabel(rawAd, animeTitle, epNum);

        QString epTitle = QString("%1 - S%2E%3")
            .arg(animeTitle)
            .arg(seasonNum, 2, 10, QChar('0'))
            .arg(epNum, 2, 10, QChar('0'));
        if (!cleanLabel.isEmpty()) {
            epTitle += " - " + cleanLabel;
        }

        QVariantMap map;
        map["season"] = seasonNum;
        map["episode"] = epNum;
        map["title"] = epTitle;
        map["label"] = cleanLabel;
        map["url"] = QString("https://aniarsiv.com/izle/%1").arg(epSlug);
        map["isDirect"] = false;
        map["referer"] = "https://aniarsiv.com/";
        epList.append(map);
    }
    return epList;
}
} // namespace

void UrlAnalyzer::startAniarsivResolve(const QUrl &url) {
    m_pageReferer = "https://aniarsiv.com/";
    m_pendingEpisodes.clear();
    QString urlStr = url.toString().trimmed();

    static const QRegularExpression epUrlRe(R"(aniarsiv\.com/(?:#/)?izle/([^/?#]+))", QRegularExpression::CaseInsensitiveOption);
    auto mEp = epUrlRe.match(urlStr);
    if (mEp.hasMatch()) {
        QString episodeSlug = QUrl::fromPercentEncoding(mEp.captured(1).toUtf8()).trimmed();
        if (!episodeSlug.isEmpty()) {
            fetchAniarsivEpisode(episodeSlug);
            return;
        }
    }

    static const QRegularExpression animeUrlRe(R"(aniarsiv\.com/(?:#/)?anime/([^/?#]+))", QRegularExpression::CaseInsensitiveOption);
    auto mAnime = animeUrlRe.match(urlStr);
    if (!mAnime.hasMatch()) {
        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("AniArşiv: Lütfen bir anime veya bölüm sayfası bağlantısı girin (örn. aniarsiv.com/#/anime/...).");
        return;
    }

    QString animeSlug = QUrl::fromPercentEncoding(mAnime.captured(1).toUtf8()).trimmed();
    QString apiUrl = QString("https://aniarsiv.com/api/anime/%1").arg(QString::fromUtf8(QUrl::toPercentEncoding(animeSlug)));

    QNetworkRequest request((QUrl(apiUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "application/json, text/plain, */*");
    request.setRawHeader("Referer", "https://aniarsiv.com/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, animeSlug]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode != 200 || data.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis(QString("AniArşiv: Anime bilgileri alınamadı (HTTP %1).").arg(statusCode));
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isObject()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("AniArşiv: Geçersiz yanıt alındı.");
            return;
        }

        QJsonObject rootObj = doc.object();
        if (rootObj.value("is_dmca_blocked").toBool(false)) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("AniArşiv: Bu içerik telif hakkı (DMCA) bildirimi nedeniyle yayından kaldırılmıştır.");
            return;
        }

        QString animeTitle = rootObj.value("baslik").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = rootObj.value("ingilizce").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = rootObj.value("romaji").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = animeSlug;

        QString poster = rootObj.value("cover_image").toString().trimmed();
        if (poster.isEmpty()) {
            poster = QString("https://aniarsiv.com/api/poster/%1").arg(animeSlug);
        }

        int seasonNum = rootObj.value("currentSeason").toObject().value("seasonNumber").toInt(1);
        if (seasonNum <= 0) seasonNum = 1;

        QJsonArray bolumler = rootObj.value("bolumler").toArray();
        if (bolumler.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("AniArşiv: Bu anime için bölüm kaydı bulunamadı.");
            return;
        }

        m_pendingEpisodes = buildAniarsivEpisodeList(bolumler, animeTitle, seasonNum);
        QString firstEpSlug = bolumler.first().toObject().value("slug").toString().trimmed();
        if (firstEpSlug.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("AniArşiv: Bölüm bağlantısı okunamadı.");
            return;
        }

        fetchAniarsivEpisode(firstEpSlug, animeTitle, poster, seasonNum);
    });
}

void UrlAnalyzer::fetchAniarsivEpisode(const QString &episodeSlug, const QString &fallbackTitle, const QString &fallbackThumb, int fallbackSeason) {
    QString apiUrl = QString("https://aniarsiv.com/api/bolum/%1").arg(QString::fromUtf8(QUrl::toPercentEncoding(episodeSlug)));

    QNetworkRequest request((QUrl(apiUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "application/json, text/plain, */*");
    request.setRawHeader("Referer", "https://aniarsiv.com/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, episodeSlug, fallbackTitle, fallbackThumb, fallbackSeason]() {
        if (m_currentReply == reply) {
            m_currentReply = nullptr;
        }
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        reply->deleteLater();

        if (statusCode != 200 || data.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis(QString("AniArşiv: Bölüm bilgileri alınamadı (HTTP %1).").arg(statusCode));
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isObject()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("AniArşiv: Bölüm verisi okunamadı.");
            return;
        }

        QJsonObject rootObj = doc.object();
        QJsonObject animeObj = rootObj.value("anime").toObject();
        QJsonObject bolumObj = rootObj.value("bolum").toObject();

        if (rootObj.value("is_dmca_blocked").toBool(false) || animeObj.value("is_dmca_blocked").toBool(false)) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("AniArşiv: Bu bölüm telif hakkı (DMCA) bildirimi nedeniyle yayından kaldırılmıştır.");
            return;
        }

        QString animeTitle = animeObj.value("baslik").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = fallbackTitle;
        if (animeTitle.isEmpty()) animeTitle = animeObj.value("ingilizce").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = episodeSlug;

        QString animeSlug = animeObj.value("slug").toString().trimmed();
        QString poster = animeObj.value("cover_image").toString().trimmed();
        if (poster.isEmpty()) poster = fallbackThumb;
        if (poster.isEmpty() && !animeSlug.isEmpty()) {
            poster = QString("https://aniarsiv.com/api/poster/%1").arg(animeSlug);
        }

        int seasonNum = rootObj.value("currentSeason").toObject().value("seasonNumber").toInt(fallbackSeason > 0 ? fallbackSeason : 1);
        if (seasonNum <= 0) seasonNum = 1;

        int epNum = parseAniarsivEpisodeNumber(bolumObj, episodeSlug, 1);
        QString rawEpName = bolumObj.value("ad").toString().trimmed();
        QString cleanEpName = cleanAniarsivEpisodeLabel(rawEpName, animeTitle, epNum);

        if (m_pendingEpisodes.isEmpty()) {
            QJsonArray allEps = rootObj.value("all_bolumler").toArray();
            if (!allEps.isEmpty()) {
                m_pendingEpisodes = buildAniarsivEpisodeList(allEps, animeTitle, seasonNum);
            }
        }

        QString formattedTitle = QString("%1 - S%2E%3")
            .arg(animeTitle)
            .arg(seasonNum, 2, 10, QChar('0'))
            .arg(epNum, 2, 10, QChar('0'));
        if (!cleanEpName.isEmpty()) {
            formattedTitle += " - " + cleanEpName;
        }

        QJsonObject cdnObj = rootObj.value("cdn_video").toObject();
        if (!cdnObj.isEmpty()) {
            QString cdnUrl = cdnObj.value("video_url").toString().trimmed();
            if (cdnUrl.isEmpty() && !cdnObj.value("id").toString().trimmed().isEmpty()) {
                cdnUrl = QString("https://cdn.animearsiv.org/video/%1.mp4").arg(cdnObj.value("id").toString().trimmed());
            }
            bool isShort = cdnObj.value("is_short").toBool(false);
            double durSec = cdnObj.value("duration").toDouble(0);
            qint64 sizeBytes = cdnObj.value("size").toInteger(0);
            int height = cdnObj.value("height").toInt(1080);

            if (!cdnUrl.isEmpty() && !isShort && (durSec <= 0 || durSec > 6.0) && (sizeBytes <= 0 || sizeBytes > 500000)) {
                m_isAnalyzing = false;
                emit analyzingChanged();

                if (m_currentInfo) {
                    m_currentInfo->deleteLater();
                }
                m_currentInfo = new MediaInfo(this);
                m_currentInfo->setUrl(cdnUrl);
                m_currentInfo->setTitle(formattedTitle);
                m_currentInfo->setAuthor("AniArşiv (Özel Sunucu CDN)");
                m_currentInfo->setThumbnailUrl(poster);
                m_currentInfo->setIsDirectFile(true);
                m_currentInfo->setReferer("https://aniarsiv.com/");
                if (height > 0) {
                    m_currentInfo->setMaxHeight(height);
                    m_currentInfo->setAvailableHeights({height});
                }
                if (durSec > 0) {
                    int m = static_cast<int>(durSec) / 60;
                    int s = static_cast<int>(durSec) % 60;
                    m_currentInfo->setDuration(QString("%1:%2").arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0')));
                }

                populateDirectFileOptions(m_currentInfo, sizeBytes, "video/mp4", formattedTitle + ".mp4");
                if (m_pendingEpisodes.size() > 1) {
                    m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
                }

                emit mediaInfoChanged();
                emit analysisSuccess(m_currentInfo);
                return;
            }
        }

        // 2. Fallback to Tau Video and embed mirrors from links[]
        QStringList tauIds;
        QStringList tauFallbackUrls;
        QStringList primaryFallbacks;
        QStringList driveFallbacks;
        static const QRegularExpression tauEmbedRe(R"(tau-video\.xyz/embed/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);

        QJsonArray links = rootObj.value("links").toArray();
        for (const QJsonValue &lVal : links) {
            QJsonObject lObj = lVal.toObject();
            QString embedUrl = lObj.value("url").toString().trimmed();
            if (embedUrl.isEmpty()) embedUrl = lObj.value("raw_deger").toString().trimmed();
            if (embedUrl.isEmpty()) continue;

            if (embedUrl.contains("anizmplayer.com", Qt::CaseInsensitive) || embedUrl.contains("anizm.net", Qt::CaseInsensitive)) {
                continue;
            }

            auto mTau = tauEmbedRe.match(embedUrl);
            if (mTau.hasMatch()) {
                QString tid = mTau.captured(1);
                if (!tauIds.contains(tid)) {
                    tauIds.append(tid);
                    if (tauIds.size() > 1) {
                        tauFallbackUrls.append(embedUrl);
                    }
                }
                continue;
            }

            if (embedUrl.contains("ok.ru") || embedUrl.contains("voe.sx") || embedUrl.contains("my.mail.ru") ||
                embedUrl.contains("dailymotion.com") || embedUrl.contains("mp4upload") || embedUrl.contains("sendvid") ||
                embedUrl.contains("uqload") || embedUrl.contains("dood") || embedUrl.contains("sibnet.ru")) {
                if (!primaryFallbacks.contains(embedUrl)) {
                    primaryFallbacks.append(embedUrl);
                }
            } else if (embedUrl.contains("drive.google.com") || embedUrl.contains("docs.google.com")) {
                if (!driveFallbacks.contains(embedUrl)) {
                    driveFallbacks.append(embedUrl);
                }
            }
        }

        QStringList combinedFallbacks = tauFallbackUrls + primaryFallbacks + driveFallbacks;
        if (!tauIds.isEmpty()) {
            startTauVideoResolve(tauIds.first(), animeTitle, seasonNum, epNum, cleanEpName, poster, combinedFallbacks, m_pendingEpisodes);
            return;
        }

        if (!combinedFallbacks.isEmpty()) {
            QString firstFallback = combinedFallbacks.first();
            m_analyzingUrl = firstFallback;
            if (firstFallback.contains("dood", Qt::CaseInsensitive)) {
                startPlaymogoResolve(QUrl(firstFallback));
            } else {
                startYtDlpProbe(firstFallback);
            }
            return;
        }

        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("AniArşiv: Bu bölüm için indirilebilir video kaynağı bulunamadı.");
    });
}

namespace {
QJsonObject deobfuscateZokoPayload(const QString &base64Blob) {
    QByteArray raw = QByteArray::fromBase64(base64Blob.trimmed().toLatin1());
    if (raw.isEmpty()) return QJsonObject();
    static const QByteArray key("otaku-embed-v1");
    for (int i = 0; i < raw.size(); ++i) {
        raw[i] = static_cast<char>(static_cast<unsigned char>(raw[i]) ^ static_cast<unsigned char>(key[i % key.size()]));
    }
    QJsonDocument doc = QJsonDocument::fromJson(raw);
    return doc.isObject() ? doc.object() : QJsonObject();
}

QJsonObject extractHianimesInitialDetails(const QString &html) {
    static const QRegularExpression pushRe(R"raw(self\.__next_f\.push\(\[1,("(?:\\.|[^"\\])*")\]\))raw");
    auto it = pushRe.globalMatch(html);
    while (it.hasNext()) {
        auto m = it.next();
        QString quoted = m.captured(1);
        if (!quoted.contains("initialDetails")) continue;

        QByteArray wrapped = "[" + quoted.toUtf8() + "]";
        QJsonDocument strDoc = QJsonDocument::fromJson(wrapped);
        if (!strDoc.isArray() || strDoc.array().isEmpty()) continue;

        QString chunk = strDoc.array().first().toString();
        int keyIdx = chunk.indexOf("\"initialDetails\":");
        if (keyIdx < 0) continue;

        int braceStart = chunk.indexOf('{', keyIdx + 16);
        if (braceStart < 0) continue;

        int depth = 0;
        bool inStr = false;
        bool esc = false;
        int braceEnd = -1;
        for (int i = braceStart; i < chunk.length(); ++i) {
            QChar ch = chunk.at(i);
            if (inStr) {
                if (esc) {
                    esc = false;
                } else if (ch == '\\') {
                    esc = true;
                } else if (ch == '"') {
                    inStr = false;
                }
            } else {
                if (ch == '"') {
                    inStr = true;
                } else if (ch == '{') {
                    ++depth;
                } else if (ch == '}') {
                    --depth;
                    if (depth == 0) {
                        braceEnd = i;
                        break;
                    }
                }
            }
        }

        if (braceEnd > braceStart) {
            QString jsonSub = chunk.mid(braceStart, braceEnd - braceStart + 1);
            QJsonDocument objDoc = QJsonDocument::fromJson(jsonSub.toUtf8());
            if (objDoc.isObject()) {
                QJsonObject obj = objDoc.object();
                if (!obj.isEmpty()) return obj;
            }
        }
    }
    return QJsonObject();
}

QString decodeHtmlEntitiesBasic(QString s) {
    s.replace("&amp;", "&");
    s.replace("&quot;", "\"");
    s.replace("&#039;", "'");
    s.replace("&#39;", "'");
    s.replace("&apos;", "'");
    s.replace("&lt;", "<");
    s.replace("&gt;", ">");
    s.replace("&nbsp;", " ");
    return s.trimmed();
}

QVariantList parseTurkanimeEpisodeList(const QString &html, const QString &animeTitle) {
    QVariantList epList;
    QSet<QString> seenUrls;
    static const QRegularExpression epItemRe(
        R"(<a\s+href=["'](https?://(?:www\.)?turkanime\.to/video/[^"']+)["'][^>]*class=["'][^"']*menum-satir[^"']*["'][^>]*>[\s\S]*?<span\s+class=["']menum-ad["']>([^<]+)</span>)",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression numRe(R"((\d+))");

    auto it = epItemRe.globalMatch(html);
    int idx = 0;
    while (it.hasNext()) {
        auto m = it.next();
        QString epUrl = decodeHtmlEntitiesBasic(m.captured(1));
        if (epUrl.isEmpty() || seenUrls.contains(epUrl)) continue;
        seenUrls.insert(epUrl);
        ++idx;

        QString label = decodeHtmlEntitiesBasic(m.captured(2));
        int epNum = idx;
        auto nm = numRe.match(label);
        if (nm.hasMatch()) {
            epNum = nm.captured(1).toInt();
        }

        QString epTitle = animeTitle.isEmpty()
            ? label
            : QString("%1 - S01E%2 - %3").arg(animeTitle).arg(epNum, 2, 10, QChar('0')).arg(label);

        QVariantMap map;
        map["season"] = 1;
        map["episode"] = epNum;
        map["title"] = epTitle;
        map["label"] = label.isEmpty() ? QString("%1. Bölüm").arg(epNum) : label;
        map["url"] = epUrl;
        map["isDirect"] = false;
        map["referer"] = "https://turkanime.to/";
        epList.append(map);
    }
    return epList;
}

// Unpacks Dean Edwards p,a,c,k,e,d obfuscated JS (used by Uqload and many XFileSharing hosts)
QString unpackDeanEdwards(const QString &html) {
    static const QRegularExpression packRe(
        R"(\}\('((?:\\.|[^'\\])*)',\s*(\d+),\s*(\d+),\s*'((?:\\.|[^'\\])*)'\.split\('\|'\))",
        QRegularExpression::DotMatchesEverythingOption);
    auto m = packRe.match(html);
    if (!m.hasMatch()) return QString();

    QString p = m.captured(1);
    p.replace("\\'", "'");
    p.replace("\\\\", "\\");
    int radix = m.captured(2).toInt();
    QStringList k = m.captured(4).split('|');
    if (radix < 2 || radix > 62) return QString();

    static const QString digits = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const QRegularExpression wordRe(R"(\b[0-9a-zA-Z]+\b)");
    QString out;
    out.reserve(p.size() * 2);
    int last = 0;
    auto it = wordRe.globalMatch(p);
    while (it.hasNext()) {
        auto wm = it.next();
        out += p.mid(last, wm.capturedStart() - last);
        QString w = wm.captured(0);
        qint64 val = 0;
        bool ok = true;
        for (QChar ch : w) {
            int d = digits.indexOf(ch);
            if (d < 0 || d >= radix) { ok = false; break; }
            val = val * radix + d;
            if (val > 1000000) { ok = false; break; }
        }
        if (ok && val < k.size() && !k.at(static_cast<int>(val)).isEmpty()) {
            out += k.at(static_cast<int>(val));
        } else {
            out += w;
        }
        last = wm.capturedEnd();
    }
    out += p.mid(last);
    return out;
}

int scoreTurkanimeHostLabel(const QString &rawLabel) {
    QString u = rawLabel.toUpper();
    if (u.contains("TAU")) return 0;
    if (u.contains("MAIL.RU") || u.contains("OK.RU") || u.contains("ODNOKLASSNIKI") ||
        u.contains("SENDVID") || u.contains("VIDEA") || u.contains("DAILYMOTION")) return 1;
    if (u.contains("SIBNET") || u.contains("UQLOAD")) return 2;
    if (u.contains("DOOD") || u.contains("DRIVE") || u.contains("GDRIVE") ||
        u.contains("VOE") || u.contains("MP4UPLOAD")) return 3;
    if (u.contains("YOURUPLOAD")) return 5;
    if (u.contains("MEDIA.CM")) return 99;
    return 4;
}
} // namespace

void UrlAnalyzer::startHianimesResolve(const QUrl &url) {
    m_pageReferer = "https://hianimes.se/";
    QString urlStr = url.toString().trimmed();

    static const QRegularExpression detailsRe(R"(hianimes\.[a-z]+/details/([^/?#]+))", QRegularExpression::CaseInsensitiveOption);
    auto mDet = detailsRe.match(urlStr);
    if (mDet.hasMatch()) {
        QString detailSlug = QUrl::fromPercentEncoding(mDet.captured(1).toUtf8()).trimmed();
        if (detailSlug.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("HiAnime: Geçersiz anime bağlantısı.");
            return;
        }

        QNetworkRequest smReq(QUrl("https://hianimes.se/sitemap.xml"));
        smReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
        smReq.setRawHeader("Referer", "https://hianimes.se/");
        smReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

        QNetworkReply *reply = m_netManager.get(smReq);
        reply->ignoreSslErrors();
        m_currentReply = reply;

        connect(reply, &QNetworkReply::finished, this, [this, reply, detailSlug]() {
            if (m_currentReply == reply) m_currentReply = nullptr;
            int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            QByteArray data = reply->readAll();
            reply->deleteLater();

            if (statusCode != 200 || data.isEmpty()) {
                m_isAnalyzing = false;
                emit analyzingChanged();
                failAnalysis(QString("HiAnime: Bölüm listesi alınamadı (HTTP %1).").arg(statusCode));
                return;
            }

            QString xml = QString::fromUtf8(data);
            static const QRegularExpression locRe(R"(<loc>([^<]+)</loc>)", QRegularExpression::CaseInsensitiveOption);
            QStringList locs;
            auto it = locRe.globalMatch(xml);
            while (it.hasNext()) {
                locs.append(decodeHtmlEntitiesBasic(it.next().captured(1)));
            }

            QString targetLower = detailSlug.toLower();
            QString watchUrl;
            for (int i = 0; i < locs.size(); ++i) {
                QString locDecoded = QUrl::fromPercentEncoding(locs.at(i).toUtf8());
                if (locDecoded.contains("/details/", Qt::CaseInsensitive)) {
                    QString slugPart = locDecoded.section("/details/", 1).section('/', 0, 0).toLower();
                    if (slugPart == targetLower) {
                        if (i + 1 < locs.size() && locs.at(i + 1).contains("/watch/", Qt::CaseInsensitive)) {
                            watchUrl = locs.at(i + 1);
                            break;
                        }
                    }
                }
            }

            if (watchUrl.isEmpty()) {
                // Fallback match by normalized alphanumeric prefix before the 6-char trailing ID
                QString basePrefix = targetLower;
                static const QRegularExpression suffixIdRe(R"(-[a-z0-9]{6}$)");
                basePrefix.remove(suffixIdRe);
                basePrefix.remove(QRegularExpression(R"([^a-z0-9\-])"));
                if (!basePrefix.isEmpty()) {
                    for (const QString &loc : locs) {
                        if (loc.contains("/watch/" + basePrefix + "-episode-1-", Qt::CaseInsensitive)) {
                            watchUrl = loc;
                            break;
                        }
                    }
                }
            }

            if (watchUrl.isEmpty()) {
                m_isAnalyzing = false;
                emit analyzingChanged();
                failAnalysis("HiAnime: Bu anime için izleme sayfası bulunamadı. Lütfen doğrudan bölüm (/watch/...) bağlantısını deneyin.");
                return;
            }

            startHianimesResolve(QUrl(watchUrl));
        });
        return;
    }

    static const QRegularExpression watchRe(R"(hianimes\.[a-z]+/watch/([^/?#]+))", QRegularExpression::CaseInsensitiveOption);
    auto mWatch = watchRe.match(urlStr);
    if (!mWatch.hasMatch()) {
        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("HiAnime: Lütfen bir anime (/details/...) veya bölüm (/watch/...) bağlantısı girin.");
        return;
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://hianimes.se/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, epSlug = mWatch.captured(1)]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString html = QString::fromUtf8(reply->readAll());
        reply->deleteLater();

        if (statusCode != 200 || html.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis(QString("HiAnime: Bölüm sayfası yüklenemedi (HTTP %1).").arg(statusCode));
            return;
        }

        QJsonObject initObj = extractHianimesInitialDetails(html);
        QJsonObject epObj = initObj.value("episode").toObject();
        QJsonObject animeObj = initObj.value("anime").toObject();

        if (epObj.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("HiAnime: Bölüm akış verisi bulunamadı.");
            return;
        }

        QString animeTitle = animeObj.value("title").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = animeObj.value("Japanese").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = epObj.value("title").toString().trimmed();
        if (animeTitle.isEmpty()) animeTitle = epSlug;

        QString poster = animeObj.value("image").toString().trimmed();
        int malId = animeObj.value("mal_id").toInt(0);
        int totalEps = animeObj.value("totalEpisodes").toInt(0);
        int epNum = epObj.value("episodeNumber").toInt(1);
        if (epNum <= 0) epNum = 1;

        QJsonObject linkObj = epObj.value("link").toObject();
        QJsonArray subArr = linkObj.value("sub").toArray();
        QJsonArray dubArr = linkObj.value("dub").toArray();

        QStringList zokoCandidates;
        QStringList otherCandidates;
        auto collectLinks = [&](const QJsonArray &arr) {
            for (const QJsonValue &v : arr) {
                QString u = v.toString().trimmed();
                if (u.isEmpty()) continue;
                if (u.contains("zokoanime.video/stream/", Qt::CaseInsensitive)) {
                    if (!zokoCandidates.contains(u)) zokoCandidates.append(u);
                } else {
                    if (!otherCandidates.contains(u)) otherCandidates.append(u);
                }
            }
        };
        collectLinks(subArr);
        collectLinks(dubArr);

        if (m_pendingEpisodes.isEmpty() && malId > 0 && totalEps > 1) {
            QString audioType = !subArr.isEmpty() ? "sub" : "dub";
            QVariantList epList;
            for (int ep = 1; ep <= totalEps; ++ep) {
                QVariantMap map;
                map["season"] = 1;
                map["episode"] = ep;
                map["title"] = QString("%1 - S01E%2").arg(animeTitle).arg(ep, 2, 10, QChar('0'));
                map["label"] = QString("Episode %1").arg(ep);
                map["url"] = QString("https://zokoanime.video/stream/mal/%1/%2/%3").arg(malId).arg(ep).arg(audioType);
                map["isDirect"] = false;
                map["referer"] = "https://zokoanime.video/";
                epList.append(map);
            }
            m_pendingEpisodes = epList;
        }

        QString formattedTitle = QString("%1 - S01E%2").arg(animeTitle).arg(epNum, 2, 10, QChar('0'));
        QStringList allCandidates = zokoCandidates + otherCandidates;
        if (allCandidates.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("HiAnime: Bu bölüm için aktif video sunucusu bulunamadı.");
            return;
        }

        QString firstUrl = allCandidates.first();
        QStringList rest = allCandidates.mid(1);
        if (firstUrl.contains("zokoanime.video/stream/", Qt::CaseInsensitive)) {
            resolveZokoAnimeStream(firstUrl, formattedTitle, poster, rest);
        } else {
            m_overrideTitle = formattedTitle;
            m_overrideAuthor = "HiAnime";
            m_overrideThumb = poster;
            m_pageReferer = "https://hianimes.se/";
            startYtDlpProbe(firstUrl);
        }
    });
}

void UrlAnalyzer::resolveZokoAnimeStream(const QString &zokoUrl, const QString &title, const QString &poster, const QStringList &fallbackLinks) {
    QNetworkRequest request((QUrl(zokoUrl)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://hianimes.se/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, title, poster, fallbackLinks]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString html = QString::fromUtf8(reply->readAll());
        reply->deleteLater();

        if (statusCode == 200 && !html.isEmpty()) {
            static const QRegularExpression pRe(R"raw(window\.__P\s*=\s*"([^"]+)")raw");
            auto m = pRe.match(html);
            if (m.hasMatch()) {
                QJsonObject payload = deobfuscateZokoPayload(m.captured(1));
                QString streamUrl = payload.value("src").toString().trimmed();
                if (streamUrl.isEmpty()) {
                    streamUrl = payload.value("backup_src").toString().trimmed();
                }

                if (!streamUrl.isEmpty()) {
                    m_isAnalyzing = false;
                    emit analyzingChanged();

                    if (m_currentInfo) {
                        m_currentInfo->deleteLater();
                    }
                    m_currentInfo = new MediaInfo(this);
                    m_currentInfo->setUrl(streamUrl);
                    m_currentInfo->setTitle(title);
                    m_currentInfo->setAuthor("HiAnime (ZokoAnime HLS)");
                    QString finalPoster = !poster.isEmpty() ? poster : payload.value("poster").toString().trimmed();
                    m_currentInfo->setThumbnailUrl(finalPoster);
                    m_currentInfo->setIsDirectFile(false);
                    m_currentInfo->setReferer("https://zokoanime.video/");
                    m_currentInfo->setMaxHeight(1080);
                    m_currentInfo->setAvailableHeights({1080, 720, 360});

                    populateWebStreamOptions(m_currentInfo);
                    if (m_pendingEpisodes.size() > 1) {
                        m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
                    }

                    emit mediaInfoChanged();
                    emit analysisSuccess(m_currentInfo);
                    return;
                }
            }
        }

        if (!fallbackLinks.isEmpty()) {
            QString nextUrl = fallbackLinks.first();
            QStringList rest = fallbackLinks.mid(1);
            if (nextUrl.contains("zokoanime.video/stream/", Qt::CaseInsensitive)) {
                resolveZokoAnimeStream(nextUrl, title, poster, rest);
                return;
            }
        }

        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis(QString("HiAnime: Video akışı çözümlenemedi (HTTP %1).").arg(statusCode));
    });
}

void UrlAnalyzer::startTurkanimeResolve(const QUrl &url) {
    m_pageReferer = "https://turkanime.to/";
    m_pendingEpisodes.clear();
    QString urlStr = url.toString().trimmed();

    if (urlStr.contains("/video/", Qt::CaseInsensitive)) {
        fetchTurkanimeVideoPage(url);
        return;
    }

    if (!urlStr.contains("/anime/", Qt::CaseInsensitive) || urlStr.contains("/anime/sezon/", Qt::CaseInsensitive)) {
        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("TürkAnime TV: Lütfen bir anime (/anime/...) veya bölüm (/video/...) bağlantısı girin.");
        return;
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://turkanime.to/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString html = QString::fromUtf8(reply->readAll());
        reply->deleteLater();

        if (statusCode != 200 || html.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis(QString("TürkAnime TV: Anime sayfası yüklenemedi (HTTP %1).").arg(statusCode));
            return;
        }

        QString animeTitle;
        static const QRegularExpression h1Re(R"(<h1[^>]*class=["'][^"']*panel-title[^"']*["'][^>]*>([\s\S]*?)</h1>)", QRegularExpression::CaseInsensitiveOption);
        auto mH1 = h1Re.match(html);
        if (mH1.hasMatch()) {
            QString rawH1 = mH1.captured(1);
            rawH1.remove(QRegularExpression(R"(<[^>]+>)"));
            animeTitle = decodeHtmlEntitiesBasic(rawH1);
        }
        if (animeTitle.isEmpty()) {
            static const QRegularExpression ogTitleRe(R"(property=["']og:title["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto mOg = ogTitleRe.match(html);
            if (mOg.hasMatch()) {
                animeTitle = decodeHtmlEntitiesBasic(mOg.captured(1)).section('|', 0, 0).trimmed();
                if (animeTitle.endsWith(" izle", Qt::CaseInsensitive)) animeTitle.chop(5);
            }
        }

        QString poster;
        static const QRegularExpression afisRe(R"(<img[^>]*class=["'][^"']*anime-detay-afis-gorsel[^"']*["'][^>]*src=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto mAfis = afisRe.match(html);
        if (mAfis.hasMatch()) {
            poster = decodeHtmlEntitiesBasic(mAfis.captured(1));
        }
        if (poster.isEmpty()) {
            static const QRegularExpression ogImgRe(R"(property=["']og:image["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto mImg = ogImgRe.match(html);
            if (mImg.hasMatch()) poster = decodeHtmlEntitiesBasic(mImg.captured(1));
        }

        m_pendingEpisodes = parseTurkanimeEpisodeList(html, animeTitle);
        QString firstVideoUrl;
        if (!m_pendingEpisodes.isEmpty()) {
            firstVideoUrl = m_pendingEpisodes.first().toMap().value("url").toString().trimmed();
        }
        if (firstVideoUrl.isEmpty()) {
            static const QRegularExpression devamRe(R"(<a\s+href=["'](https?://(?:www\.)?turkanime\.to/video/[^"']+)["'][^>]*class=["'][^"']*izle-devam[^"']*["'])", QRegularExpression::CaseInsensitiveOption);
            auto mDev = devamRe.match(html);
            if (mDev.hasMatch()) firstVideoUrl = decodeHtmlEntitiesBasic(mDev.captured(1));
        }

        if (firstVideoUrl.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("TürkAnime TV: Bu anime için henüz bölüm eklenmemiş.");
            return;
        }

        fetchTurkanimeVideoPage(QUrl(firstVideoUrl), animeTitle, poster);
    });
}

void UrlAnalyzer::fetchTurkanimeVideoPage(const QUrl &videoUrl, const QString &fallbackAnimeTitle, const QString &fallbackPoster) {
    QNetworkRequest request(videoUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://turkanime.to/");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, videoUrl, fallbackAnimeTitle, fallbackPoster]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString html = QString::fromUtf8(reply->readAll());
        reply->deleteLater();

        if (statusCode != 200 || html.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis(QString("TürkAnime TV: Bölüm sayfası yüklenemedi (HTTP %1).").arg(statusCode));
            return;
        }

        QString animeTitle = fallbackAnimeTitle;
        static const QRegularExpression yolAdRe(R"(<span\s+class=["']izle-yol-ad["']>([^<]+)</span>)", QRegularExpression::CaseInsensitiveOption);
        auto mYolAd = yolAdRe.match(html);
        if (animeTitle.isEmpty() && mYolAd.hasMatch()) {
            animeTitle = decodeHtmlEntitiesBasic(mYolAd.captured(1));
        }

        QString epPart;
        static const QRegularExpression yolBolumRe(R"(<span\s+class=["']izle-yol-bolum["']>([^<]+)</span>)", QRegularExpression::CaseInsensitiveOption);
        auto mYolBolum = yolBolumRe.match(html);
        if (mYolBolum.hasMatch()) {
            epPart = decodeHtmlEntitiesBasic(mYolBolum.captured(1));
        }

        QString poster = fallbackPoster;
        if (poster.isEmpty()) {
            static const QRegularExpression ogImgRe(R"(property=["']og:image["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto mImg = ogImgRe.match(html);
            if (mImg.hasMatch()) poster = decodeHtmlEntitiesBasic(mImg.captured(1));
        }

        if (m_pendingEpisodes.isEmpty()) {
            m_pendingEpisodes = parseTurkanimeEpisodeList(html, animeTitle);
        }

        QString formattedTitle = animeTitle;
        if (!epPart.isEmpty()) {
            static const QRegularExpression epNumRe(R"((\d+))");
            auto nm = epNumRe.match(epPart);
            if (nm.hasMatch()) {
                int epNum = nm.captured(1).toInt();
                formattedTitle = QString("%1 - S01E%2 - %3")
                    .arg(animeTitle.isEmpty() ? QString("TürkAnime") : animeTitle)
                    .arg(epNum, 2, 10, QChar('0'))
                    .arg(epPart);
            } else if (!formattedTitle.isEmpty()) {
                formattedTitle += " - " + epPart;
            } else {
                formattedTitle = epPart;
            }
        }
        if (formattedTitle.isEmpty()) {
            formattedTitle = "TürkAnime Bölüm";
        }

        struct SourceBtn {
            QString url;
            int score;
        };
        QList<SourceBtn> candidates;
        QSet<QString> seenSources;

        static const QRegularExpression btnRe(R"(data-source=["']([^"']+)["'][^>]*>([\s\S]*?)</button>)", QRegularExpression::CaseInsensitiveOption);
        auto it = btnRe.globalMatch(html);
        while (it.hasNext()) {
            auto m = it.next();
            QString srcUrl = decodeHtmlEntitiesBasic(m.captured(1));
            if (srcUrl.isEmpty() || seenSources.contains(srcUrl)) continue;
            seenSources.insert(srcUrl);

            QString btnText = m.captured(2);
            btnText.remove(QRegularExpression(R"(<[^>]+>)"));
            candidates.append({srcUrl, scoreTurkanimeHostLabel(decodeHtmlEntitiesBasic(btnText))});
        }

        if (candidates.isEmpty()) {
            static const QRegularExpression frameRe(R"(<div\s+class=["']video-frame["'][\s\S]*?<iframe[^>]+src=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto mf = frameRe.match(html);
            if (mf.hasMatch()) {
                QString srcUrl = decodeHtmlEntitiesBasic(mf.captured(1));
                if (!srcUrl.isEmpty()) {
                    candidates.append({srcUrl, 4});
                }
            }
        }

        std::stable_sort(candidates.begin(), candidates.end(), [](const SourceBtn &a, const SourceBtn &b) {
            return a.score < b.score;
        });

        QStringList sortedUrls;
        for (const SourceBtn &c : candidates) {
            if (c.score < 99 || candidates.size() == 1) {
                sortedUrls.append(c.url);
            }
        }

        if (sortedUrls.isEmpty()) {
            m_isAnalyzing = false;
            emit analyzingChanged();
            failAnalysis("TürkAnime TV: Bu bölüm için oynatılabilir kaynak bulunamadı.");
            return;
        }

        resolveTurkanimeEmbeds(sortedUrls, videoUrl, formattedTitle, poster);
    });
}

void UrlAnalyzer::resolveTurkanimeEmbeds(const QStringList &embedUrls, const QUrl &videoPageUrl, const QString &formattedTitle, const QString &poster) {
    if (embedUrls.isEmpty()) {
        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("TürkAnime TV: Bu bölümdeki video kaynakları çözümlenemedi.");
        return;
    }

    QString currentEmbed = embedUrls.first();
    QStringList remaining = embedUrls.mid(1);

    QNetworkRequest request((QUrl(currentEmbed)));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", videoPageUrl.toString().toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager.get(request);
    reply->ignoreSslErrors();
    m_currentReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, remaining, videoPageUrl, formattedTitle, poster]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString html = QString::fromUtf8(reply->readAll());
        reply->deleteLater();

        if (statusCode != 200 || html.isEmpty()) {
            resolveTurkanimeEmbeds(remaining, videoPageUrl, formattedTitle, poster);
            return;
        }

        static const QRegularExpression iframeRe(R"(<iframe[^>]+(?:data-src|src)=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto m = iframeRe.match(html);
        QString realUrl = m.hasMatch() ? decodeHtmlEntitiesBasic(m.captured(1)) : QString();
        if (realUrl.startsWith("//")) realUrl = "https:" + realUrl;

        if (realUrl.isEmpty() || realUrl.contains("media.cm/", Qt::CaseInsensitive)) {
            resolveTurkanimeEmbeds(remaining, videoPageUrl, formattedTitle, poster);
            return;
        }

        static const QRegularExpression tauRe(R"(tau-video\.xyz/embed/([a-f0-9]{24}))", QRegularExpression::CaseInsensitiveOption);
        auto mTau = tauRe.match(realUrl);
        if (mTau.hasMatch()) {
            startTauVideoResolve(mTau.captured(1), formattedTitle, 0, 0, "", poster, {}, m_pendingEpisodes);
            return;
        }

        if (realUrl.contains("sibnet.ru/", Qt::CaseInsensitive)) {
            QNetworkRequest sibReq((QUrl(realUrl)));
            sibReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
            sibReq.setRawHeader("Referer", "https://turkanime.to/");
            sibReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply *sibReply = m_netManager.get(sibReq);
            sibReply->ignoreSslErrors();
            m_currentReply = sibReply;

            connect(sibReply, &QNetworkReply::finished, this, [this, sibReply, remaining, videoPageUrl, formattedTitle, poster]() {
                if (m_currentReply == sibReply) m_currentReply = nullptr;
                QString sibHtml = QString::fromUtf8(sibReply->readAll());
                sibReply->deleteLater();

                static const QRegularExpression sibSrcRe(R"(src\s*:\s*["'](/v/[^"']+\.mp4[^"']*)["'])", QRegularExpression::CaseInsensitiveOption);
                auto ms = sibSrcRe.match(sibHtml);
                if (ms.hasMatch()) {
                    QString mp4Url = "https://video.sibnet.ru" + ms.captured(1).trimmed();
                    m_isAnalyzing = false;
                    emit analyzingChanged();
                    if (m_currentInfo) m_currentInfo->deleteLater();
                    m_currentInfo = new MediaInfo(this);
                    m_currentInfo->setUrl(mp4Url);
                    m_currentInfo->setTitle(formattedTitle);
                    m_currentInfo->setAuthor("TürkAnime TV (Sibnet)");
                    m_currentInfo->setThumbnailUrl(poster);
                    m_currentInfo->setIsDirectFile(true);
                    m_currentInfo->setReferer("https://video.sibnet.ru/");
                    populateDirectFileOptions(m_currentInfo, 0, "video/mp4", formattedTitle + ".mp4");
                    if (m_pendingEpisodes.size() > 1) m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
                    emit mediaInfoChanged();
                    emit analysisSuccess(m_currentInfo);
                    return;
                }
                resolveTurkanimeEmbeds(remaining, videoPageUrl, formattedTitle, poster);
            });
            return;
        }

        if (realUrl.contains("yourupload.com/", Qt::CaseInsensitive)) {
            QNetworkRequest yuReq((QUrl(realUrl)));
            yuReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
            yuReq.setRawHeader("Referer", "https://turkanime.to/");
            yuReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply *yuReply = m_netManager.get(yuReq);
            yuReply->ignoreSslErrors();
            m_currentReply = yuReply;

            connect(yuReply, &QNetworkReply::finished, this, [this, yuReply, remaining, videoPageUrl, formattedTitle, poster]() {
                if (m_currentReply == yuReply) m_currentReply = nullptr;
                QString yuHtml = QString::fromUtf8(yuReply->readAll());
                yuReply->deleteLater();

                static const QRegularExpression yuFileRe(R"((?:property=["']og:video["']\s+content=|file\s*:)\s*["'](https?://[^"']+\.mp4[^"']*)["'])", QRegularExpression::CaseInsensitiveOption);
                auto my = yuFileRe.match(yuHtml);
                if (my.hasMatch()) {
                    QString mp4Url = decodeHtmlEntitiesBasic(my.captured(1));
                    QUrl parsedMp4(mp4Url);
                    if (parsedMp4.port(443) == 443 || remaining.isEmpty()) {
                        m_isAnalyzing = false;
                        emit analyzingChanged();
                        if (m_currentInfo) m_currentInfo->deleteLater();
                        m_currentInfo = new MediaInfo(this);
                        m_currentInfo->setUrl(mp4Url);
                        m_currentInfo->setTitle(formattedTitle);
                        m_currentInfo->setAuthor("TürkAnime TV (YourUpload)");
                        m_currentInfo->setThumbnailUrl(poster);
                        m_currentInfo->setIsDirectFile(true);
                        m_currentInfo->setReferer("https://www.yourupload.com/");
                        populateDirectFileOptions(m_currentInfo, 0, "video/mp4", formattedTitle + ".mp4");
                        if (m_pendingEpisodes.size() > 1) m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
                        emit mediaInfoChanged();
                        emit analysisSuccess(m_currentInfo);
                        return;
                    }
                }
                resolveTurkanimeEmbeds(remaining, videoPageUrl, formattedTitle, poster);
            });
            return;
        }

        // 4. Uqload (Dean Edwards packed JWPlayer config -> HLS master.m3u8)
        if (realUrl.contains("uqload.", Qt::CaseInsensitive)) {
            QNetworkRequest uqReq((QUrl(realUrl)));
            uqReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
            uqReq.setRawHeader("Referer", "https://turkanime.to/");
            uqReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply *uqReply = m_netManager.get(uqReq);
            uqReply->ignoreSslErrors();
            m_currentReply = uqReply;

            connect(uqReply, &QNetworkReply::finished, this, [this, uqReply, realUrl, remaining, videoPageUrl, formattedTitle, poster]() {
                if (m_currentReply == uqReply) m_currentReply = nullptr;
                QString finalEmbedUrl = uqReply->url().isValid() ? uqReply->url().toString() : realUrl;
                QString uqHtml = QString::fromUtf8(uqReply->readAll());
                uqReply->deleteLater();

                QString unpacked = unpackDeanEdwards(uqHtml);
                QString searchBody = unpacked.isEmpty() ? uqHtml : (unpacked + "\n" + uqHtml);
                searchBody.replace(R"(\/)", "/");

                static const QRegularExpression hlsRe(R"((https?://[^"'\s\\<>]+\.m3u8[^"'\s\\<>]*))", QRegularExpression::CaseInsensitiveOption);
                auto mh = hlsRe.match(searchBody);
                if (mh.hasMatch()) {
                    setupStreamMediaInfo(mh.captured(1), formattedTitle, "TürkAnime TV (Uqload)", poster, finalEmbedUrl);
                    return;
                }

                static const QRegularExpression mp4Re(R"((https?://[^"'\s\\<>]+\.mp4[^"'\s\\<>]*))", QRegularExpression::CaseInsensitiveOption);
                auto mm = mp4Re.match(searchBody);
                if (mm.hasMatch()) {
                    m_isAnalyzing = false;
                    emit analyzingChanged();
                    if (m_currentInfo) m_currentInfo->deleteLater();
                    m_currentInfo = new MediaInfo(this);
                    m_currentInfo->setUrl(mm.captured(1));
                    m_currentInfo->setTitle(formattedTitle);
                    m_currentInfo->setAuthor("TürkAnime TV (Uqload)");
                    m_currentInfo->setThumbnailUrl(poster);
                    m_currentInfo->setIsDirectFile(true);
                    m_currentInfo->setReferer(finalEmbedUrl);
                    populateDirectFileOptions(m_currentInfo, 0, "video/mp4", formattedTitle + ".mp4");
                    if (m_pendingEpisodes.size() > 1) m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
                    emit mediaInfoChanged();
                    emit analysisSuccess(m_currentInfo);
                    return;
                }
                resolveTurkanimeEmbeds(remaining, videoPageUrl, formattedTitle, poster);
            });
            return;
        }

        if (realUrl.contains("dood", Qt::CaseInsensitive) || realUrl.contains("ds2play.", Qt::CaseInsensitive) ||
            realUrl.contains("playmogo.", Qt::CaseInsensitive)) {
            m_overrideTitle = formattedTitle;
            m_overrideAuthor = "TürkAnime TV";
            m_overrideThumb = poster;
            m_turkanimeFallbackEmbeds = remaining;
            m_turkanimeVideoPageUrl = videoPageUrl;
            m_ytDlpRetried = true; // PlayMogo is unsupported by yt-dlp; skip its retry and roll over immediately
            startPlaymogoResolve(QUrl(realUrl));
            return;
        }

        m_overrideTitle = formattedTitle;
        m_overrideAuthor = "TürkAnime TV";
        m_overrideThumb = poster;
        m_turkanimeFallbackEmbeds = remaining;
        m_turkanimeVideoPageUrl = videoPageUrl;
        m_pageReferer = "https://turkanime.to/";
        m_ytDlpRetried = false;
        startYtDlpProbe(realUrl);
    });
}

static QNetworkRequest tranimeizleRequest(const QUrl &url, const QString &referer) {
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/json,text/plain,*/*");
    request.setRawHeader("Referer", referer.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return request;
}

// Lower is better; -1 means yt-dlp cannot use that player (the site's own AitrVip stream is session-locked).
static int scoreTranimeizleProvider(const QString &provider) {
    static const QStringList preferred = { "mailru", "gdrive", "ok.ru", "sendvid", "sibnet", "mp4upload", "vidmoly" };
    return static_cast<int>(preferred.indexOf(provider.toLower()));
}

void UrlAnalyzer::failTranimeizle(const QString &message) {
    m_tranimeizleVideoIds.clear();
    m_isAnalyzing = false;
    emit analyzingChanged();
    failAnalysis("TRAnimeİzle: " + message);
}

void UrlAnalyzer::startTranimeizleResolve(const QUrl &url) {
    m_pageReferer = url.scheme() + "://" + url.authority() + "/";

    static const QRegularExpression animeRe(R"(^/anime/([^/]+))", QRegularExpression::CaseInsensitiveOption);
    const auto animeMatch = animeRe.match(url.path());
    if (!animeMatch.hasMatch()) {
        fetchTranimeizleEpisode(url);
        return;
    }

    // Series page: load the episode list, then resolve the first episode
    const QUrl listUrl(m_pageReferer + "api/anime/" + animeMatch.captured(1) + "/episodes?limit=3000");
    QNetworkReply *reply = m_netManager.get(tranimeizleRequest(listUrl, m_pageReferer));
    m_currentReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonArray items = QJsonDocument::fromJson(reply->readAll()).object().value("items").toArray();
        reply->deleteLater();

        for (const QJsonValue &value : items) {
            const QJsonObject item = value.toObject();
            const QString slug = item.value("slug").toString();
            if (slug.isEmpty()) continue;
            QString title = item.value("title").toString().trimmed();
            if (title.endsWith(" İzle")) title.chop(5);

            QVariantMap episode;
            episode["season"] = 1;
            episode["episode"] = item.value("number").toInt(static_cast<int>(m_pendingEpisodes.size()) + 1);
            episode["label"] = title;
            episode["title"] = title;
            episode["url"] = m_pageReferer + slug;
            episode["isDirect"] = false;
            m_pendingEpisodes.append(episode);
        }

        if (m_pendingEpisodes.isEmpty()) {
            failTranimeizle(QString("Bölüm listesi alınamadı (HTTP %1).").arg(statusCode));
            return;
        }
        fetchTranimeizleEpisode(QUrl(m_pendingEpisodes.first().toMap().value("url").toString()));
    });
}

void UrlAnalyzer::fetchTranimeizleEpisode(const QUrl &episodeUrl) {
    QNetworkReply *reply = m_netManager.get(tranimeizleRequest(episodeUrl, m_pageReferer));
    m_currentReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString html = QString::fromUtf8(reply->readAll());
        reply->deleteLater();

        // Nuxt payload: a flat array in which objects and lists refer to their values by index
        static const QRegularExpression dataRe(R"(id="__NUXT_DATA__"[^>]*>(.*?)</script>)", QRegularExpression::DotMatchesEverythingOption);
        const QJsonArray data = QJsonDocument::fromJson(dataRe.match(html).captured(1).toUtf8()).array();
        QJsonObject episode;
        for (const QJsonValue &value : data) {
            const QJsonValue index = value.toObject().value("episode-watch");
            if (index.isDouble()) {
                episode = data.at(index.toInt()).toObject();
                break;
            }
        }
        if (episode.isEmpty()) {
            failTranimeizle(QString("Bölüm sayfası okunamadı (HTTP %1).").arg(statusCode));
            return;
        }
        auto field = [&data](const QJsonObject &object, const QString &key) {
            return data.at(object.value(key).toInt(-1));
        };

        m_overrideTitle = field(episode, "title").toString().trimmed();
        if (m_overrideTitle.endsWith(" İzle")) m_overrideTitle.chop(5);
        m_overrideAuthor = "TRAnimeİzle";
        const QString thumb = field(episode, "thumbnailUrl").toString();
        m_overrideThumb = thumb.startsWith('/') ? m_pageReferer + thumb.mid(1) : thumb;

        QList<QPair<int, QString>> sources;
        const QJsonArray videos = field(episode, "videos").toArray();
        for (const QJsonValue &index : videos) {
            const QJsonObject video = data.at(index.toInt(-1)).toObject();
            const int score = scoreTranimeizleProvider(field(video, "providerName").toString());
            const QString id = field(video, "id").toString();
            if (score >= 0 && !id.isEmpty()) sources.append({score, id});
        }
        std::stable_sort(sources.begin(), sources.end(), [](const auto &a, const auto &b) { return a.first < b.first; });

        m_tranimeizleVideoIds.clear();
        for (const auto &source : sources) {
            m_tranimeizleVideoIds.append(source.second);
        }
        m_tranimeizleVideoIds = m_tranimeizleVideoIds.mid(0, 5); // the site throttles clients that ask for many links
        if (m_tranimeizleVideoIds.isEmpty()) {
            failTranimeizle("Bu bölümde desteklenen bir oynatıcı yok.");
            return;
        }
        resolveNextTranimeizleSource();
    });
}

void UrlAnalyzer::resolveNextTranimeizleSource() {
    const QUrl watchUrl(m_pageReferer + "api/watch/" + m_tranimeizleVideoIds.takeFirst());
    QNetworkReply *reply = m_netManager.get(tranimeizleRequest(watchUrl, m_pageReferer));
    m_currentReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (m_currentReply == reply) m_currentReply = nullptr;
        const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString embedUrl = QString::fromUtf8(reply->readAll()).trimmed();
        reply->deleteLater();

        // Real answers are a bare link. Anything else means the site is refusing us, so stop instead of retrying.
        if (statusCode != 200 || !embedUrl.startsWith("http")) {
            failTranimeizle(QString("Site video adresini vermedi (HTTP %1). Çok sık istek atılınca geçici olarak kısıtlıyor, bir süre sonra tekrar deneyin.").arg(statusCode));
            return;
        }

        // Some players are wrapped as https://<wrapper>/embed2/?id=<real embed link>
        static const QRegularExpression wrapperRe(R"([?&]id=(https?://.+)$)");
        const auto wrapped = wrapperRe.match(embedUrl);
        if (wrapped.hasMatch()) embedUrl = wrapped.captured(1);
        static const QRegularExpression vidmolyRe(R"(vidmoly\.\w+/(?:w/|embed-)?(\w+))");
        const auto vidmoly = vidmolyRe.match(embedUrl);
        if (vidmoly.hasMatch()) embedUrl = "https://vidmoly.me/embed-" + vidmoly.captured(1) + ".html";

        m_ytDlpRetried = false;
        startYtDlpProbe(embedUrl); // on failure onYtDlpFinished() moves on to the next source
    });
}

void UrlAnalyzer::startYouTubeOembedProbe(const QUrl &url) {
    QString encodedUrl = QUrl::toPercentEncoding(url.toString());
    QString oembedUrlStr = "https://www.youtube.com/oembed?url=" + encodedUrl + "&format=json";

    QUrl oembedUrl(oembedUrlStr);
    QNetworkRequest request(oembedUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) YuYuInstaller/1.3.3");

    m_currentReply = m_netManager.get(request);
    connect(m_currentReply, &QNetworkReply::finished, this, &UrlAnalyzer::onOembedFinished);
}

void UrlAnalyzer::onOembedFinished() {
    if (!m_currentReply) return;

    int statusCode = m_currentReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray data = m_currentReply->readAll();
    m_currentReply->deleteLater();
    m_currentReply = nullptr;

    if (statusCode == 200 && !data.isEmpty()) {
        QJsonDocument doc = QJsonDocument::fromJson(data);
        if (doc.isObject()) {
            QJsonObject obj = doc.object();
            QString title = obj.value("title").toString().trimmed();
            QString author = obj.value("author_name").toString().trimmed();
            QString thumb = obj.value("thumbnail_url").toString().trimmed();

            if (!title.isEmpty()) {
                m_isAnalyzing = false;
                emit analyzingChanged();

                if (m_currentInfo) {
                    m_currentInfo->deleteLater();
                }
                m_currentInfo = new MediaInfo(this);
                m_currentInfo->setUrl(m_analyzingUrl);
                m_currentInfo->setTitle(title);
                m_currentInfo->setAuthor(author);
                m_currentInfo->setThumbnailUrl(thumb);
                m_currentInfo->setIsDirectFile(false);
                m_currentInfo->setMaxHeight(1080);

                populateWebStreamOptions(m_currentInfo);

                emit mediaInfoChanged();
                emit analysisSuccess(m_currentInfo);
                return;
            }
        }
    }

    m_isAnalyzing = false;
    emit analyzingChanged();
    failAnalysis("YouTube video bilgisi alınamadı. (Okul/yurt ağı engeli varsa WARP açmayı deneyin.)");
}

void UrlAnalyzer::startWebPageScrape(const QUrl &url) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Accept-Language", "tr-TR,tr;q=0.9,en-US;q=0.8,en;q=0.7");

    m_currentReply = m_netManager.get(request);
    connect(m_currentReply, &QNetworkReply::finished, this, &UrlAnalyzer::onWebPageScrapeFinished);
}

void UrlAnalyzer::onWebPageScrapeFinished() {
    if (!m_currentReply) return;

    QUrl finalUrl = m_currentReply->url();
    int httpCode = m_currentReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray htmlBytes = m_currentReply->readAll();
    m_currentReply->deleteLater();
    m_currentReply = nullptr;

    if (httpCode >= 200 && httpCode < 400 && !htmlBytes.isEmpty()) {
        QString html = QString::fromUtf8(htmlBytes);
        parseHtmlForMedia(html, finalUrl);
    } else {
        // Fallback to yt-dlp probe
        startYtDlpProbe(m_analyzingUrl);
    }
}

void UrlAnalyzer::parseHtmlForMedia(const QString &html, const QUrl &baseUrl) {
    m_pageReferer = baseUrl.toString();
    QString unescapedHtml = html;
    unescapedHtml.replace(R"(\/)", "/");

    QString title;
    QRegularExpression titleRe(R"(<title[^>]*>(.*?)</title>)", QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    auto titleMatch = titleRe.match(unescapedHtml);
    if (titleMatch.hasMatch()) {
        title = titleMatch.captured(1).trimmed();
        title.replace("&amp;", "&").replace("&#039;", "'").replace("&quot;", "\"");
        title.remove(QRegularExpression(R"(\s*[-|]\s*Animecix.*$)", QRegularExpression::CaseInsensitiveOption));
        title.remove(QRegularExpression(R"(\s*[-|]\s*Dizipal.*$)", QRegularExpression::CaseInsensitiveOption));
        title.remove(QRegularExpression(R"(\s*[-|]\s*Doeda.*$)", QRegularExpression::CaseInsensitiveOption));
        title.remove(QRegularExpression(R"(\s*izle.*$)", QRegularExpression::CaseInsensitiveOption));
        title = title.trimmed();
    }
    if (title.isEmpty()) {
        QRegularExpression ogTitleRe(R"(<meta[^>]+property=["']og:title["'][^>]+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto ogMatch = ogTitleRe.match(unescapedHtml);
        if (ogMatch.hasMatch()) {
            title = ogMatch.captured(1).trimmed();
        }
    }
    if (title.isEmpty()) {
        title = "Web_Video_" + QString::number(QDateTime::currentSecsSinceEpoch());
    }

    QString thumb;
    QRegularExpression thumbRe(R"(<meta[^>]+property=["']og:image["'][^>]+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto thumbMatch = thumbRe.match(unescapedHtml);
    if (thumbMatch.hasMatch()) {
        thumb = thumbMatch.captured(1).trimmed();
    }
    if (thumb.isEmpty()) {
        QRegularExpression posterRe(R"(poster\s*[:=]\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto posterMatch = posterRe.match(unescapedHtml);
        if (posterMatch.hasMatch()) {
            thumb = posterMatch.captured(1).trimmed();
        }
    }

    if (unescapedHtml.contains("videoPlayerData")) {
        QRegularExpression vpdRe(R"(videoPlayerData\s*\(\s*JSON\.parse\(\s*['"](.*?)['"]\s*\))", QRegularExpression::CaseInsensitiveOption);
        auto vpdMatch = vpdRe.match(unescapedHtml);
        if (vpdMatch.hasMatch()) {
            QString rawJsonStr = vpdMatch.captured(1);
            rawJsonStr.replace("\\\"", "\"").replace("\\/", "/");
            QJsonDocument vpdDoc = QJsonDocument::fromJson(rawJsonStr.toUtf8());
            if (vpdDoc.isObject()) {
                QJsonObject vpdObj = vpdDoc.object();
                for (auto itKey = vpdObj.begin(); itKey != vpdObj.end(); ++itKey) {
                    if (itKey.value().isArray()) {
                        for (const auto &itemVal : itKey.value().toArray()) {
                            if (itemVal.isObject()) {
                                QJsonObject itemObj = itemVal.toObject();
                                QString link = itemObj.value("link").toString();
                                QString b64Tpl = itemObj.value("template").toString();
                                if (!b64Tpl.isEmpty() && !link.isEmpty()) {
                                    QByteArray decodedTpl = QByteArray::fromBase64(b64Tpl.toUtf8());
                                    QString tplStr = QString::fromUtf8(decodedTpl);
                                    tplStr.replace("{url}", link);
                                    QRegularExpression srcRe(R"((?:src|data-src)=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
                                    auto sm = srcRe.match(tplStr);
                                    if (sm.hasMatch()) {
                                        QString playerUrl = sm.captured(1);
                                        fetchIframeContent(QUrl(playerUrl), title, thumb, "FullHDFilmizle Player");
                                        return;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // 2.25. Check for DoodStream / PlayMogo pass_md5 in HTML
    if (unescapedHtml.contains("/pass_md5/") || unescapedHtml.contains("/pass/")) {
        QRegularExpression passMd5Re(R"((?:/pass_md5/|/pass/)[a-zA-Z0-9\-_/]+)", QRegularExpression::CaseInsensitiveOption);
        auto passMatch = passMd5Re.match(unescapedHtml);
        if (passMatch.hasMatch()) {
            QString passStr = passMatch.captured(0);
            QString tokenStr;
            QRegularExpression tokenRe(R"((?:token\s*=\s*['"]|makePlay\(\)[^}]+token=)([a-zA-Z0-9]+))", QRegularExpression::CaseInsensitiveOption);
            auto tkm = tokenRe.match(unescapedHtml);
            if (tkm.hasMatch()) {
                tokenStr = tkm.captured(1);
            } else {
                QStringList parts = passStr.split('/', Qt::SkipEmptyParts);
                if (parts.size() >= 3) tokenStr = parts.last();
            }
            resolveDoodstreamPass(baseUrl, passStr, tokenStr, title, thumb, "PlayMogo");
            return;
        }
    }

    if (unescapedHtml.contains("ajax_sources.php") || baseUrl.path().contains("play.php") || baseUrl.host().contains("canlitv")) {
        QUrlQuery q(baseUrl);
        QString vid = q.queryItemValue("vid");
        if (vid.isEmpty()) {
            QRegularExpression vidRe(R"((?:vid|hash)\s*[:=]\s*["']([a-f0-9]{20,})["'])", QRegularExpression::CaseInsensitiveOption);
            auto vm = vidRe.match(unescapedHtml);
            if (vm.hasMatch()) vid = vm.captured(1);
        }
        if (!vid.isEmpty()) {
            resolveCanliTvAjax(baseUrl, vid, title, thumb);
            return;
        }
    }

    QRegularExpression kvsUrlRe(R"(/(?:video|embed)/(\d+)(?:/([^/?#]+))?)", QRegularExpression::CaseInsensitiveOption);
    auto kvsMatch = kvsUrlRe.match(baseUrl.path());
    if (kvsMatch.hasMatch() && (unescapedHtml.contains("videofile.php") || unescapedHtml.contains("base164") ||
        unescapedHtml.contains("kt_player") || unescapedHtml.contains("constants") ||
        baseUrl.host().contains("xmilf"))) {
        QString videoId = kvsMatch.captured(1);
        QString videoDir = kvsMatch.captured(2);
        startKvsResolve(baseUrl, videoId, videoDir, title, thumb);
        return;
    } else {
        QRegularExpression constVidRe(R"(video_id["':\s]+(\d+))", QRegularExpression::CaseInsensitiveOption);
        auto constMatch = constVidRe.match(unescapedHtml);
        if (constMatch.hasMatch() && (unescapedHtml.contains("videofile.php") || unescapedHtml.contains("base164") || baseUrl.host().contains("xmilf"))) {
            QString videoId = constMatch.captured(1);
            QRegularExpression constDirRe(R"(video_dir["':\s]+["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
            auto dirMatch = constDirRe.match(unescapedHtml);
            QString videoDir = dirMatch.hasMatch() ? dirMatch.captured(1) : "";
            startKvsResolve(baseUrl, videoId, videoDir, title, thumb);
            return;
        }
    }

    QRegularExpression mediaDefRe(R"raw("videoUrl"\s*:\s*"([^"]+)")raw", QRegularExpression::CaseInsensitiveOption);
    auto mediaDefMatch = mediaDefRe.match(unescapedHtml);
    if (mediaDefMatch.hasMatch()) {
        QString streamUrl = mediaDefMatch.captured(1).trimmed();
        if (streamUrl.startsWith("//")) streamUrl = "https:" + streamUrl;
        else if (streamUrl.startsWith("/")) streamUrl = baseUrl.resolved(QUrl(streamUrl)).toString();

        if (streamUrl.contains("/media/hls/") || streamUrl.contains("/media/mp4/")) {
            resolveMindGeekHls(QUrl(streamUrl), baseUrl, title, thumb);
            return;
        }

        setupStreamMediaInfo(streamUrl, title, "Embedded Stream", thumb, baseUrl.toString());
        return;
    }

    // 3.9. Unpack Dean Edwards p,a,c,k,e,d obfuscated player config if present (e.g. Uqload direct embed links)
    QString unpackedPageJs = unpackDeanEdwards(html);
    if (!unpackedPageJs.isEmpty()) {
        unpackedPageJs.replace(R"(\/)", "/");
        unescapedHtml += "\n" + unpackedPageJs;
    }

    QRegularExpression m3u8Re(R"((https?://[^"'\s<>]+\.m3u8[^"'\s<>]*))", QRegularExpression::CaseInsensitiveOption);
    auto m3u8Match = m3u8Re.match(unescapedHtml);
    if (m3u8Match.hasMatch()) {
        QString streamUrl = m3u8Match.captured(1).trimmed();
        setupStreamMediaInfo(streamUrl, title, "HLS Stream (M3U8)", thumb, baseUrl.toString());
        return;
    }

    QRegularExpression mp4Re(R"((https?://[^"'\s<>]+\.(?:mp4|webm|mkv)[^"'\s<>]*))", QRegularExpression::CaseInsensitiveOption);
    auto mp4Match = mp4Re.match(unescapedHtml);
    if (mp4Match.hasMatch()) {
        QString streamUrl = mp4Match.captured(1).trimmed();
        setupStreamMediaInfo(streamUrl, title, "Direct Video Stream", thumb, baseUrl.toString());
        return;
    }

    QRegularExpression html5Re(R"(<(?:video|source)[^>]+src=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto html5Match = html5Re.match(unescapedHtml);
    if (html5Match.hasMatch()) {
        QString src = html5Match.captured(1).trimmed();
        if (src.startsWith("//")) src = "https:" + src;
        else if (src.startsWith("/")) src = baseUrl.resolved(QUrl(src)).toString();
        if (src.contains(".mp4") || src.contains(".m3u8") || src.contains("/media/") || src.contains("video")) {
            setupStreamMediaInfo(src, title, "HTML5 Video Stream", thumb, baseUrl.toString());
            return;
        }
    }

    QRegularExpression jsPlayerRe(R"((?:file|video_url|videoUrl|player\.src)\s*[:(]\s*["'](https?://[^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto jsMatch = jsPlayerRe.match(unescapedHtml);
    if (jsMatch.hasMatch()) {
        QString src = jsMatch.captured(1).trimmed();
        QString lowerSrc = src.toLower();
        bool isIgnored = lowerSrc.endsWith(".swf") || lowerSrc.endsWith(".js") || lowerSrc.endsWith(".css") ||
                         lowerSrc.endsWith(".png") || lowerSrc.endsWith(".jpg") || lowerSrc.endsWith(".jpeg") ||
                         lowerSrc.endsWith(".gif") || lowerSrc.endsWith(".svg") || lowerSrc.endsWith(".webp") ||
                         lowerSrc.contains("jwplayer.flash") || lowerSrc.contains(".xml") || lowerSrc.contains("vast.");
        if (!isIgnored) {
            setupStreamMediaInfo(src, title, "Player Stream", thumb, baseUrl.toString());
            return;
        }
    }

    QRegularExpression metaVidRe(R"(<meta[^>]+(?:property|name)=["'](?:og:video|og:video:url|og:video:secure_url|twitter:player:stream)["'][^>]+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto metaVidMatch = metaVidRe.match(unescapedHtml);
    if (metaVidMatch.hasMatch()) {
        QString src = metaVidMatch.captured(1).trimmed();
        if (src.startsWith("//")) src = "https:" + src;
        else if (src.startsWith("/")) src = baseUrl.resolved(QUrl(src)).toString();
        if (src.contains(".mp4") || src.contains(".m3u8") || src.contains("/media/") || src.contains("video")) {
            setupStreamMediaInfo(src, title, "Web Video Stream", thumb, baseUrl.toString());
            return;
        }
    }

    QRegularExpression iframeRe(R"(<iframe[^>]+(?:src|data-src)=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto it = iframeRe.globalMatch(unescapedHtml);
    QString foundIframe;
    QString providerName = "Online Video Player";

    while (it.hasNext()) {
        auto m = it.next();
        QString src = m.captured(1).trimmed();
        if (src.startsWith("//")) src = "https:" + src;
        else if (src.startsWith("/")) src = baseUrl.resolved(QUrl(src)).toString();

        QString lowerSrc = src.toLower();
        if (lowerSrc.contains("vidmoly")) {
            foundIframe = src;
            providerName = "Vidmoly Player";
            break;
        } else if (lowerSrc.contains("sibnet")) {
            foundIframe = src;
            providerName = "Sibnet Player";
            break;
        } else if (lowerSrc.contains("canlitv") || lowerSrc.contains("play.php")) {
            foundIframe = src;
            providerName = "CanliTV Player";
            break;
        } else if (lowerSrc.contains("streamtape") || lowerSrc.contains("dood") ||
                   lowerSrc.contains("playmogo") || lowerSrc.contains("filemoon") ||
                   lowerSrc.contains("voe") || lowerSrc.contains("dailymotion")) {
            foundIframe = src;
            providerName = lowerSrc.contains("playmogo") ? "PlayMogo Player" : "Embedded Player";
            break;
        } else if (foundIframe.isEmpty() && (lowerSrc.contains("embed") || lowerSrc.contains("player") || lowerSrc.contains("video"))) {
            foundIframe = src;
            providerName = "Embedded Video Player";
        }
    }

    if (!foundIframe.isEmpty()) {
        fetchIframeContent(QUrl(foundIframe), title, thumb, providerName);
        return;
    }

    // 10. Fallback: Try dynamic yt-dlp probe with referer
    startYtDlpProbe(m_analyzingUrl);
}

void UrlAnalyzer::fetchIframeContent(const QUrl &iframeUrl, const QString &title, const QString &thumb, const QString &providerName) {
    m_pendingIframeUrl = iframeUrl;
    m_pendingTitle = title;
    m_pendingThumb = thumb;
    m_pendingProvider = providerName;

    QNetworkRequest request(iframeUrl);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", m_analyzingUrl.toUtf8());

    m_currentReply = m_netManager.get(request);
    connect(m_currentReply, &QNetworkReply::finished, this, &UrlAnalyzer::onIframeFetchFinished);
}

void UrlAnalyzer::onIframeFetchFinished() {
    if (!m_currentReply) return;

    QUrl finalUrl = m_currentReply->url();
    int httpCode = m_currentReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray htmlBytes = m_currentReply->readAll();
    m_currentReply->deleteLater();
    m_currentReply = nullptr;

    if (httpCode >= 200 && httpCode < 400 && !htmlBytes.isEmpty()) {
        QString html = QString::fromUtf8(htmlBytes);
        QString unescaped = html;
        QString unpackedIframeJs = unpackDeanEdwards(html);
        if (!unpackedIframeJs.isEmpty()) {
            unescaped += "\n" + unpackedIframeJs;
        }
        unescaped.replace(R"(\/)", "/");

        if (unescaped.contains("ajax_sources.php") || finalUrl.path().contains("play.php")) {
            QUrlQuery q(finalUrl);
            QString vid = q.queryItemValue("vid");
            if (vid.isEmpty()) {
                QRegularExpression vidRe(R"((?:vid|hash)\s*[:=]\s*["']([a-f0-9]+)["'])", QRegularExpression::CaseInsensitiveOption);
                auto vm = vidRe.match(unescaped);
                if (vm.hasMatch()) vid = vm.captured(1);
            }
            if (!vid.isEmpty()) {
                resolveCanliTvAjax(finalUrl, vid, m_pendingTitle, m_pendingThumb);
                return;
            }
        }

        // 0.5. Check for DoodStream / PlayMogo pass_md5 in iframe HTML
        if (unescaped.contains("/pass_md5/") || unescaped.contains("/pass/")) {
            QRegularExpression passMd5Re(R"((?:/pass_md5/|/pass/)[a-zA-Z0-9\-_/]+)", QRegularExpression::CaseInsensitiveOption);
            auto passMatch = passMd5Re.match(unescaped);
            if (passMatch.hasMatch()) {
                QString passStr = passMatch.captured(0);
                QString tokenStr;
                QRegularExpression tokenRe(R"((?:token\s*=\s*['"]|makePlay\(\)[^}]+token=)([a-zA-Z0-9]+))", QRegularExpression::CaseInsensitiveOption);
                auto tkm = tokenRe.match(unescaped);
                if (tkm.hasMatch()) {
                    tokenStr = tkm.captured(1);
                } else {
                    QStringList parts = passStr.split('/', Qt::SkipEmptyParts);
                    if (parts.size() >= 3) tokenStr = parts.last();
                }
                resolveDoodstreamPass(finalUrl, passStr, tokenStr, m_pendingTitle, m_pendingThumb, m_pendingProvider);
                return;
            }
        }

        QRegularExpression mediaDefRe(R"raw("videoUrl"\s*:\s*"([^"]+)")raw", QRegularExpression::CaseInsensitiveOption);
        auto mediaDefMatch = mediaDefRe.match(unescaped);
        if (mediaDefMatch.hasMatch()) {
            QString streamUrl = mediaDefMatch.captured(1).trimmed();
            if (streamUrl.startsWith("//")) streamUrl = "https:" + streamUrl;
            else if (streamUrl.startsWith("/")) streamUrl = finalUrl.resolved(QUrl(streamUrl)).toString();

            if (streamUrl.contains("/media/hls/") || streamUrl.contains("/media/mp4/")) {
                resolveMindGeekHls(QUrl(streamUrl), finalUrl, m_pendingTitle, m_pendingThumb);
                return;
            }

            setupStreamMediaInfo(streamUrl, m_pendingTitle, m_pendingProvider, m_pendingThumb, finalUrl.toString());
            return;
        }

        QRegularExpression m3u8Re(R"((https?://[^"'\s<>]+\.m3u8[^"'\s<>]*))", QRegularExpression::CaseInsensitiveOption);
        auto m3u8Match = m3u8Re.match(unescaped);
        if (m3u8Match.hasMatch()) {
            setupStreamMediaInfo(m3u8Match.captured(1).trimmed(), m_pendingTitle, m_pendingProvider, m_pendingThumb, finalUrl.toString());
            return;
        }

        QRegularExpression mp4Re(R"((https?://[^"'\s<>]+\.(?:mp4|webm|mkv)[^"'\s<>]*))", QRegularExpression::CaseInsensitiveOption);
        auto mp4Match = mp4Re.match(unescaped);
        if (mp4Match.hasMatch()) {
            setupStreamMediaInfo(mp4Match.captured(1).trimmed(), m_pendingTitle, m_pendingProvider, m_pendingThumb, finalUrl.toString());
            return;
        }

        QRegularExpression sourcesRe(R"((?:file|src)\s*:\s*["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto sourcesMatch = sourcesRe.match(unescaped);
        if (sourcesMatch.hasMatch()) {
            QString src = sourcesMatch.captured(1).trimmed();
            QString lowerSrc = src.toLower();
            bool isIgnored = lowerSrc.endsWith(".swf") || lowerSrc.endsWith(".js") || lowerSrc.endsWith(".css") ||
                             lowerSrc.endsWith(".png") || lowerSrc.endsWith(".jpg") || lowerSrc.endsWith(".jpeg") ||
                             lowerSrc.endsWith(".gif") || lowerSrc.endsWith(".svg") || lowerSrc.endsWith(".webp") ||
                             lowerSrc.contains("jwplayer.flash") || lowerSrc.contains(".xml");
            if (!isIgnored) {
                if (src.startsWith("//")) src = "https:" + src;
                else if (src.startsWith("/")) src = finalUrl.resolved(QUrl(src)).toString();
                setupStreamMediaInfo(src, m_pendingTitle, m_pendingProvider, m_pendingThumb, finalUrl.toString());
                return;
            }
        }
    }

    // Method 2 fallback: dynamic probe via yt-dlp on the iframe URL with referer
    m_pageReferer = m_analyzingUrl;
    startYtDlpProbe(m_pendingIframeUrl.toString());
}

QString UrlAnalyzer::base164Decode(const QString &rawInput) {
    static const QString t = QString::fromUtf8(u8"\u0410\u0412\u0421D\u0415FGHIJKL\u041cNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.,~");
    QString e;
    for (const QChar &ch : rawInput) {
        if (t.contains(ch)) {
            e.append(ch);
        }
    }

    QByteArray outBytes;
    int o = 0;
    while (o < e.length()) {
        int r = (o < e.length()) ? t.indexOf(e.at(o++)) : -1;
        int i = (o < e.length()) ? t.indexOf(e.at(o++)) : -1;
        int s = (o < e.length()) ? t.indexOf(e.at(o++)) : -1;
        int a = (o < e.length()) ? t.indexOf(e.at(o++)) : -1;

        if (r < 0) r = 0;
        if (i < 0) i = 0;
        if (s < 0) s = 64;
        if (a < 0) a = 64;

        int b1 = (r << 2) | (i >> 4);
        int b2 = ((15 & i) << 4) | (s >> 2);
        int b3 = ((3 & s) << 6) | a;

        outBytes.append(static_cast<char>(b1));
        if (s != 64) outBytes.append(static_cast<char>(b2));
        if (a != 64) outBytes.append(static_cast<char>(b3));
    }

    return QUrl::fromPercentEncoding(outBytes);
}

void UrlAnalyzer::startKvsResolve(const QUrl &baseUrl, const QString &videoId, const QString &videoDir, const QString &title, const QString &thumb) {
    if (videoId.isEmpty()) {
        startYtDlpProbe(baseUrl.toString());
        return;
    }

    QUrl kvsApiUrl(QString("%1://%2/api/videofile.php?video_id=%3&video_dir=%4")
                   .arg(baseUrl.scheme().isEmpty() ? "https" : baseUrl.scheme(),
                        baseUrl.host(),
                        videoId,
                        videoDir));

    QNetworkRequest request(kvsApiUrl);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "application/json, text/javascript, */*; q=0.01");
    request.setRawHeader("Referer", baseUrl.toString().toUtf8());

    QNetworkReply *reply = m_netManager.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, baseUrl, title, thumb]() {
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            startYtDlpProbe(baseUrl.toString());
            return;
        }

        QByteArray data = reply->readAll();
        QJsonDocument doc = QJsonDocument::fromJson(data);
        QJsonArray items;
        if (doc.isArray()) {
            items = doc.array();
        } else if (doc.isObject() && doc.object().contains("value") && doc.object()["value"].isArray()) {
            items = doc.object()["value"].toArray();
        }

        QString chosenUrl;
        int bestHeight = 0;

        for (const QJsonValue &val : items) {
            if (!val.isObject()) continue;
            QJsonObject obj = val.toObject();
            QString rawVideoUrl = obj.value("video_url").toString();
            if (rawVideoUrl.isEmpty()) continue;

            QString decoded = base164Decode(rawVideoUrl);
            if (decoded.isEmpty()) continue;

            QString format = obj.value("format").toString().toLower();
            int h = 720;
            if (format.contains("1080")) h = 1080;
            else if (format.contains("720") || format.contains("hd")) h = 720;
            else if (format.contains("480")) h = 480;
            else if (format.contains("360") || format.contains("sd")) h = 360;

            if (chosenUrl.isEmpty() || h > bestHeight) {
                bestHeight = h;
                chosenUrl = decoded;
            }
        }

        if (!chosenUrl.isEmpty()) {
            if (chosenUrl.startsWith("//")) {
                chosenUrl = "https:" + chosenUrl;
            } else if (chosenUrl.startsWith("/")) {
                chosenUrl = baseUrl.resolved(QUrl(chosenUrl)).toString();
            }
            setupStreamMediaInfo(chosenUrl, title, baseUrl.host(), thumb, baseUrl.toString());
            return;
        }

        // Fallback to yt-dlp probe if KVS resolve found no URLs
        startYtDlpProbe(baseUrl.toString());
    });
}

void UrlAnalyzer::resolveMindGeekHls(const QUrl &hlsApiUrl, const QUrl &baseUrl, const QString &title, const QString &thumb) {
    QNetworkRequest req(hlsApiUrl);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    req.setRawHeader("Referer", baseUrl.toString().toUtf8());

    QNetworkReply *reply = m_netManager.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, baseUrl, title, thumb]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            startYtDlpProbe(m_analyzingUrl);
            return;
        }

        QByteArray data = reply->readAll();
        QJsonDocument doc = QJsonDocument::fromJson(data);
        QString realUrl;
        if (doc.isArray()) {
            for (const QJsonValue &v : doc.array()) {
                if (v.isObject()) {
                    QJsonObject obj = v.toObject();
                    QString u = obj.value("videoUrl").toString();
                    if (!u.isEmpty()) {
                        realUrl = u;
                        if (obj.value("defaultQuality").toBool()) {
                            break;
                        }
                    }
                }
            }
        }

        if (!realUrl.isEmpty()) {
            realUrl.replace(R"(\/)", "/");
            setupStreamMediaInfo(realUrl, title, baseUrl.host(), thumb, baseUrl.toString());
        } else {
            startYtDlpProbe(m_analyzingUrl);
        }
    });
}

void UrlAnalyzer::resolveCanliTvAjax(const QUrl &iframeUrl, const QString &vid, const QString &title, const QString &thumb) {
    QUrl ajaxUrl = iframeUrl.resolved(QUrl("ajax_sources.php"));

    QNetworkRequest req(ajaxUrl);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded; charset=UTF-8");
    req.setRawHeader("Referer", iframeUrl.toString().toUtf8());
    req.setRawHeader("X-Requested-With", "XMLHttpRequest");

    QUrlQuery postParams;
    postParams.addQueryItem("vid", vid);
    postParams.addQueryItem("alternative", "ankacdn");
    postParams.addQueryItem("ord", "0");
    QByteArray postData = postParams.query(QUrl::FullyEncoded).toUtf8();

    QNetworkReply *reply = m_netManager.post(req, postData);
    connect(reply, &QNetworkReply::finished, this, [this, reply, iframeUrl, vid, title, thumb]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            startYtDlpProbe(m_analyzingUrl);
            return;
        }

        QByteArray data = reply->readAll();
        QJsonDocument doc = QJsonDocument::fromJson(data);
        QString foundFile;
        int foundHeight = 720;
        QString foundThumb = thumb;

        if (doc.isObject()) {
            QJsonObject rootObj = doc.object();
            if (foundThumb.isEmpty() && rootObj.contains("image")) {
                foundThumb = rootObj.value("image").toString();
            }
            if (rootObj.contains("source") && rootObj["source"].isArray()) {
                for (const QJsonValue &v : rootObj["source"].toArray()) {
                    if (v.isObject()) {
                        QString fileUrl = v.toObject().value("file").toString();
                        if (!fileUrl.isEmpty()) {
                            foundFile = fileUrl;
                            QString label = v.toObject().value("label").toString().toLower();
                            if (label.contains("1080")) foundHeight = 1080;
                            else if (label.contains("720")) foundHeight = 720;
                            else if (label.contains("480")) foundHeight = 480;
                            else if (label.contains("360")) foundHeight = 360;
                            break;
                        }
                    }
                }
            } else if (rootObj.contains("iframe") && !rootObj["iframe"].isNull()) {
                QString iframeSrc = rootObj.value("iframe").toString();
                if (!iframeSrc.isEmpty()) {
                    fetchIframeContent(QUrl(iframeSrc), title, foundThumb, "Embedded Video");
                    return;
                }
            }
        }

        if (!foundFile.isEmpty()) {
            foundFile.replace(R"(\/)", "/");
            QString finalTitle = title;
            if (finalTitle.isEmpty() || finalTitle.startsWith("Web_Video_") || finalTitle == "Web Video") {
                QString baseName = QFileInfo(QUrl(foundFile).path()).completeBaseName();
                if (!baseName.isEmpty()) {
                    baseName.replace('-', ' ').replace('_', ' ');
                    finalTitle = baseName;
                }
            }
            setupStreamMediaInfo(foundFile, finalTitle, "CanliTV Player", foundThumb, iframeUrl.toString());
            if (m_currentInfo) {
                m_currentInfo->setMaxHeight(foundHeight);
                m_currentInfo->setAvailableHeights({foundHeight});
                populateWebStreamOptions(m_currentInfo);
            }
        } else {
            // Fallback retry with empty alternative
            QUrl ajaxUrl = iframeUrl.resolved(QUrl("ajax_sources.php"));
            QNetworkRequest altReq(ajaxUrl);
            altReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            altReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
            altReq.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded; charset=UTF-8");
            altReq.setRawHeader("Referer", iframeUrl.toString().toUtf8());
            altReq.setRawHeader("X-Requested-With", "XMLHttpRequest");
            QUrlQuery altParams;
            altParams.addQueryItem("vid", vid);
            altParams.addQueryItem("alternative", "");
            altParams.addQueryItem("ord", "0");
            QNetworkReply *altReply = m_netManager.post(altReq, altParams.query(QUrl::FullyEncoded).toUtf8());
            connect(altReply, &QNetworkReply::finished, this, [this, altReply, iframeUrl, title, thumb]() {
                altReply->deleteLater();
                if (altReply->error() != QNetworkReply::NoError) {
                    startYtDlpProbe(m_analyzingUrl);
                    return;
                }
                QByteArray altData = altReply->readAll();
                QJsonDocument altDoc = QJsonDocument::fromJson(altData);
                QString altFile;
                if (altDoc.isObject() && altDoc.object().contains("source") && altDoc.object()["source"].isArray()) {
                    for (const QJsonValue &v : altDoc.object()["source"].toArray()) {
                        if (v.isObject()) {
                            QString fileUrl = v.toObject().value("file").toString();
                            if (!fileUrl.isEmpty()) {
                                altFile = fileUrl;
                                break;
                            }
                        }
                    }
                }
                if (!altFile.isEmpty()) {
                    altFile.replace(R"(\/)", "/");
                    setupStreamMediaInfo(altFile, title, "CanliTV Player", thumb, iframeUrl.toString());
                } else {
                    startYtDlpProbe(m_analyzingUrl);
                }
            });
        }
    });
}

void UrlAnalyzer::setupStreamMediaInfo(const QString &streamUrl, const QString &title, const QString &sourceName, const QString &thumbnail, const QString &referer) {
    m_isAnalyzing = false;
    emit analyzingChanged();

    if (m_currentInfo) {
        m_currentInfo->deleteLater();
    }
    m_currentInfo = new MediaInfo(this);
    m_currentInfo->setUrl(streamUrl);
    m_currentInfo->setTitle(title);
    m_currentInfo->setAuthor(sourceName);
    m_currentInfo->setThumbnailUrl(thumbnail);
    m_currentInfo->setIsDirectFile(false);
    m_currentInfo->setReferer(!referer.isEmpty() ? referer : m_pageReferer);

    populateWebStreamOptions(m_currentInfo);
    if (m_pendingEpisodes.size() > 1) {
        m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
    }

    emit mediaInfoChanged();
    emit analysisSuccess(m_currentInfo);
}

void UrlAnalyzer::startYtDlpProbe(const QString &rawUrl) {
    QString encodedUrl = encodeUrlSafely(rawUrl);
    if (encodedUrl.isEmpty()) encodedUrl = rawUrl;
    m_analyzingUrl = encodedUrl;

    QString ytDlpExe = FFmpegProcessor::findYtDlpExecutable();
    if (ytDlpExe.isEmpty()) {
        startDirectProbe(QUrl(encodedUrl));
        return;
    }

    m_ytDlpProcess = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    m_ytDlpProcess->setProcessEnvironment(env);

    QStringList args;
    args << "--encoding" << "utf-8";
    args << "--print" << "%(title)s|||%(uploader)s|||%(duration_string)s|||%(thumbnail)s|||%(height)s|||%(formats.:.height)#j";
    args << "--no-warnings";
    args << "--no-playlist";
    args << "--no-check-certificates";
    args << "--socket-timeout" << "15";
    args << "--retries" << "3";
    if (ProxyManager::instance() && !ProxyManager::instance()->proxyUrl().isEmpty()) {
        args << "--proxy" << ProxyManager::instance()->proxyUrl();
        args << "--geo-bypass";
    }

    QString lower = encodedUrl.toLower();
    bool isYouTube = lower.contains("youtube.com") || lower.contains("youtu.be");
    bool isSocial = lower.contains("instagram.com") || lower.contains("tiktok.com") ||
                    lower.contains("twitter.com") || lower.contains("x.com") ||
                    lower.contains("facebook.com") || lower.contains("fb.watch");

    if (!isYouTube && !m_ytDlpRetried) {
        args << "--impersonate" << "Chrome";
        args << "--extractor-args" << "generic:impersonate";
    }

    if (!isSocial && !isYouTube) {
        QString ref = !m_pageReferer.isEmpty() ? m_pageReferer : encodedUrl;
        QString encRef = encodeUrlSafely(ref);
        args << "--referer" << (encRef.isEmpty() ? ref : encRef);
    }

    args << encodedUrl;

    connect(m_ytDlpProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &UrlAnalyzer::onYtDlpFinished);

    m_ytDlpProcess->start(ytDlpExe, args);
}

static QString normalizeThumbnailForQt(QString thumb, const QString &sourceUrl = QString()) {
    thumb = thumb.trimmed();

    auto extractYouTubeId = [](const QString &u) -> QString {
        static const QRegularExpression reYt(R"((?:youtu\.be/|youtube\.com/(?:watch\?.*v=|embed/|shorts/|live/)|ytimg\.com/vi(?:_webp)?/)([A-Za-z0-9_-]{11}))");
        auto m = reYt.match(u);
        return m.hasMatch() ? m.captured(1) : QString();
    };

    if (thumb.contains("ytimg.com/vi_webp/") || (thumb.contains("ytimg.com") && thumb.contains(".webp"))) {
        QString ytId = extractYouTubeId(thumb);
        if (ytId.isEmpty()) ytId = extractYouTubeId(sourceUrl);
        if (!ytId.isEmpty()) {
            return QString("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(ytId);
        }
        thumb.replace("/vi_webp/", "/vi/");
        int qIdx = thumb.indexOf('?');
        if (qIdx != -1) thumb = thumb.left(qIdx);
        thumb.replace(".webp", ".jpg");
        return thumb;
    }

    QString ytId = extractYouTubeId(sourceUrl);
    if (!ytId.isEmpty() && (thumb.isEmpty() || thumb == "NA" || thumb.contains(".webp"))) {
        return QString("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(ytId);
    }

    return thumb;
}

void UrlAnalyzer::onYtDlpFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    m_isAnalyzing = false;
    emit analyzingChanged();

    if (!m_ytDlpProcess) return;

    QString output = decodeProcessOutput(m_ytDlpProcess->readAllStandardOutput()).trimmed();
    QString errOutput = decodeProcessOutput(m_ytDlpProcess->readAllStandardError()).trimmed();
    m_ytDlpProcess->deleteLater();
    m_ytDlpProcess = nullptr;

    if (exitStatus == QProcess::NormalExit && exitCode == 0 && !output.isEmpty()) {
        QStringList parts = output.split("|||");
        QString title = parts.value(0).trimmed();
        QString author = (parts.size() > 1) ? parts.value(1).trimmed() : "";
        QString duration = (parts.size() > 2) ? parts.value(2).trimmed() : "";
        QString thumbnail = normalizeThumbnailForQt((parts.size() > 3) ? parts.value(3).trimmed() : "", m_analyzingUrl);
        int maxHeight = (parts.size() > 4) ? parts.value(4).trimmed().toInt() : 1080;
        if (maxHeight <= 0) maxHeight = 1080;

        QList<int> detectedHeights;
        if (parts.size() > 5) {
            QString jsonStr = parts.value(5).trimmed();
            QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
            if (doc.isArray()) {
                QSet<int> uniqueHeights;
                for (const QJsonValue &v : doc.array()) {
                    int h = v.toInt();
                    if (h >= 144) {
                        uniqueHeights.insert(h);
                    }
                }
                QList<int> sorted = uniqueHeights.values();
                std::sort(sorted.begin(), sorted.end(), std::greater<int>());
                detectedHeights = sorted;
                if (!detectedHeights.isEmpty() && detectedHeights.first() > 0) {
                    maxHeight = detectedHeights.first();
                }
            }
        }

        if (!title.isEmpty()) {
            if (m_currentInfo) {
                m_currentInfo->deleteLater();
            }
            m_currentInfo = new MediaInfo(this);
            m_currentInfo->setUrl(m_analyzingUrl);
            m_currentInfo->setTitle(!m_overrideTitle.isEmpty() ? m_overrideTitle : title);
            m_currentInfo->setAuthor(!m_overrideAuthor.isEmpty() ? m_overrideAuthor : author);
            m_currentInfo->setDuration(duration);
            m_currentInfo->setThumbnailUrl(!m_overrideThumb.isEmpty() ? m_overrideThumb : thumbnail);
            m_currentInfo->setIsDirectFile(false);
            m_currentInfo->setMaxHeight(maxHeight);
            m_currentInfo->setAvailableHeights(detectedHeights);
            m_currentInfo->setResolvedByYtDlp(true);
            m_currentInfo->setReferer(!m_pageReferer.isEmpty() ? m_pageReferer : m_analyzingUrl);

            populateWebStreamOptions(m_currentInfo);
            if (m_pendingEpisodes.size() > 1) {
                m_currentInfo->setAvailableEpisodes(m_pendingEpisodes);
            }

            emit mediaInfoChanged();
            emit analysisSuccess(m_currentInfo);
            return;
        }
    }

    // Dual-stage fallback: If failed with --impersonate Chrome (e.g. DNS or TLS drop), retry once without impersonate
    if (!m_ytDlpRetried) {
        m_ytDlpRetried = true;
        m_isAnalyzing = true;
        emit analyzingChanged();
        startYtDlpProbe(m_analyzingUrl);
        return;
    }

    if (!m_turkanimeFallbackEmbeds.isEmpty()) {
        QStringList nextList = m_turkanimeFallbackEmbeds;
        m_turkanimeFallbackEmbeds.clear();
        m_isAnalyzing = true;
        emit analyzingChanged();
        resolveTurkanimeEmbeds(nextList, m_turkanimeVideoPageUrl, m_overrideTitle, m_overrideThumb);
        return;
    }

    if (!m_tranimeizleVideoIds.isEmpty()) {
        m_isAnalyzing = true;
        emit analyzingChanged();
        resolveNextTranimeizleSource();
        return;
    }

    // Fallback to oEmbed probe if yt-dlp failed on YouTube (guarded against recursion)
    if (!m_oembedRetried && (m_analyzingUrl.contains("youtube.com") || m_analyzingUrl.contains("youtu.be"))) {
        m_oembedRetried = true;
        m_isAnalyzing = true;
        emit analyzingChanged();
        startYouTubeOembedProbe(QUrl(m_analyzingUrl));
        return;
    }

    QString cleanErr = "Could not detect media stream from this page.";
    if (!errOutput.isEmpty()) {
        QRegularExpression errRe(R"(ERROR:\s*(?:\[[^\]]+\]\s*)?([^\r\n]+))");
        auto match = errRe.match(errOutput);
        if (match.hasMatch()) {
            cleanErr = match.captured(1).trimmed();
        }
    }
    if (cleanErr.contains("timed out", Qt::CaseInsensitive) ||
        cleanErr.contains("10060") ||
        cleanErr.contains("unreachable", Qt::CaseInsensitive) ||
        cleanErr.contains("Sign in to confirm", Qt::CaseInsensitive) ||
        cleanErr.contains("403: Forbidden", Qt::CaseInsensitive)) {
        cleanErr += " (Okul/yurt ağı (Eduroam) engeli tespit edildi. Cloudflare WARP açmayı deneyin.)";
    } else if (cleanErr.contains("444") || cleanErr.contains("Cloudflare anti-bot", Qt::CaseInsensitive) || cleanErr.contains("Turnstile", Qt::CaseInsensitive)) {
        cleanErr = "Bu film sitesi Cloudflare bot koruması (JS Challenge) kullanıyor. Tarayıcınızda (F12) ağ sekmesinden videonun doğrudan .m3u8 akış linkini veya alternatif oynatıcı (Vidmoly vb.) linkini kopyalayarak indirebilirsiniz.";
    } else if (cleanErr.contains("DRM protected", Qt::CaseInsensitive)) {
        if (m_analyzingUrl.contains("soundcloud.com", Qt::CaseInsensitive)) {
            startSoundCloudDrmFallback(QUrl(m_analyzingUrl));
            return;
        }
        cleanErr = "Bu medya (DRM) dijital telif koruması ile şifrelenmiştir ve doğrudan indirilemez. (Aynı parçayı YouTube veya serbest kaynaklardan aratıp indirebilirsiniz.)";
    }
    failAnalysis(cleanErr);
}

void UrlAnalyzer::startDirectProbe(const QUrl &url) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    request.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    if (!m_pageReferer.isEmpty()) {
        request.setRawHeader("Referer", m_pageReferer.toUtf8());
    } else {
        request.setRawHeader("Referer", url.toString().toUtf8());
    }

    m_currentReply = m_netManager.head(request);
    connect(m_currentReply, &QNetworkReply::finished, this, &UrlAnalyzer::onHeadFinished);
}

void UrlAnalyzer::onHeadFinished() {
    if (!m_currentReply) return;

    m_isAnalyzing = false;
    emit analyzingChanged();

    if (m_currentReply->error() != QNetworkReply::NoError) {
        int httpCode = m_currentReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool wasHead = m_currentReply->operation() == QNetworkAccessManager::HeadOperation;
        if (wasHead && (httpCode == 403 || httpCode == 405 || httpCode == 400 || httpCode == 0)) {
            QUrl targetUrl = m_currentReply->url();
            m_currentReply->deleteLater();
            m_currentReply = nullptr;

            QNetworkRequest getReq(targetUrl);
            getReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            getReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
            getReq.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
            getReq.setRawHeader("Range", "bytes=0-1024");
            if (!m_pageReferer.isEmpty()) {
                getReq.setRawHeader("Referer", m_pageReferer.toUtf8());
            } else {
                getReq.setRawHeader("Referer", targetUrl.toString().toUtf8());
            }

            m_isAnalyzing = true;
            emit analyzingChanged();
            m_currentReply = m_netManager.get(getReq);
            connect(m_currentReply, &QNetworkReply::finished, this, &UrlAnalyzer::onHeadFinished);
            return;
        }

        QString pathLower = m_analyzingUrl.toLower();
        if (!m_hostUnreachable && (pathLower.contains(".mp4") || pathLower.contains(".m3u8") || pathLower.contains(".mp3") || pathLower.contains(".webm"))) {
            QString detectedName = extractFileName(QUrl(m_analyzingUrl), "");
            m_currentReply->deleteLater();
            m_currentReply = nullptr;
            setupStreamMediaInfo(m_analyzingUrl, detectedName, "Direct Video Stream", "", m_pageReferer);
            return;
        }

        QString errStr = m_currentReply->errorString();
        m_currentReply->deleteLater();
        m_currentReply = nullptr;
        failAnalysis(QString("Media analysis failed: ") + errStr);
        return;
    }

    QUrl finalUrl = m_currentReply->url();
    qint64 contentLength = m_currentReply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
    QString contentType = m_currentReply->header(QNetworkRequest::ContentTypeHeader).toString();
    QString contentDisposition = m_currentReply->rawHeader("Content-Disposition");

    m_currentReply->deleteLater();
    m_currentReply = nullptr;

    if (m_currentInfo) {
        m_currentInfo->deleteLater();
    }
    m_currentInfo = new MediaInfo(this);
    m_currentInfo->setUrl(finalUrl.toString());
    m_currentInfo->setReferer(!m_pageReferer.isEmpty() ? m_pageReferer : finalUrl.toString());

    QString detectedFileName = extractFileName(finalUrl, contentDisposition);
    m_currentInfo->setTitle(detectedFileName);
    m_currentInfo->setIsDirectFile(true);

    populateDirectFileOptions(m_currentInfo, contentLength, contentType, detectedFileName);

    emit mediaInfoChanged();
    emit analysisSuccess(m_currentInfo);
}

QString UrlAnalyzer::extractFileName(const QUrl &url, const QString &contentDisposition) {
    if (!contentDisposition.isEmpty()) {
        QRegularExpression re(R"(filename\*?=(?:UTF-8'')?["']?([^"';]+)["']?)");
        auto match = re.match(contentDisposition);
        if (match.hasMatch()) {
            return match.captured(1).trimmed();
        }
    }

    QString path = url.path();
    QFileInfo fi(path);
    QString base = fi.fileName().trimmed();

    if (!base.isEmpty() && base.toLower() != "watch" && base.toLower() != "watch.mp4") {
        return base;
    }

    QUrlQuery query(url);
    if (query.hasQueryItem("v")) {
        return "YouTube_Video_" + query.queryItemValue("v");
    }

    return "Downloaded_Media_" + QString::number(QDateTime::currentSecsSinceEpoch());
}

void UrlAnalyzer::populateDirectFileOptions(MediaInfo *info, qint64 sizeBytes, const QString &mimeType, const QString &fileName) {
    QList<MediaStreamOption> options;

    QString sizeStr;
    if (sizeBytes > 0) {
        sizeStr = QString::asprintf("%.1f MB", sizeBytes / (1024.0 * 1024.0));
    } else {
        sizeStr = "Direct File";
    }

    QString ext = QFileInfo(fileName).suffix().toLower();
    if (ext.isEmpty()) {
        if (mimeType.contains("mp4")) ext = "mp4";
        else if (mimeType.contains("audio/mpeg")) ext = "mp3";
        else ext = "mp4";
    }

    MediaStreamOption original;
    original.id = "original";
    original.resolution = "Original Quality (Highest)";
    original.container = ext;
    original.codec = mimeType.isEmpty() ? "Standard" : mimeType;
    original.sizeBytes = sizeBytes;
    original.sizeFormatted = sizeStr;
    original.isAudioOnly = (ext == "mp3" || ext == "m4a" || ext == "wav" || ext == "aac");
    options.append(original);

    if (!original.isAudioOnly) {
        MediaStreamOption audioOpt;
        audioOpt.id = "audio_mp3";
        audioOpt.resolution = "Audio Only (320 kbps MP3)";
        audioOpt.container = "mp3";
        audioOpt.codec = "MP3 (320 kbps)";
        audioOpt.sizeBytes = sizeBytes > 0 ? (sizeBytes / 4) : 0;
        audioOpt.sizeFormatted = sizeBytes > 0 ? QString::asprintf("~%.1f MB", (sizeBytes / 4) / (1024.0 * 1024.0)) : "Estimated";
        audioOpt.isAudioOnly = true;
        options.append(audioOpt);
    }

    info->setStreamOptions(options);
}

void UrlAnalyzer::populateWebStreamOptions(MediaInfo *info) {
    QList<MediaStreamOption> options;

    QList<int> heights = info->availableHeights();
    int maxH = info->maxHeight();

    if (heights.isEmpty() && maxH > 0) {
        static const QList<int> standardHeights = {2160, 1440, 1080, 720, 480, 360};
        for (int h : standardHeights) {
            if (h <= maxH) {
                heights.append(h);
            }
        }
    }

    if (!heights.isEmpty()) {
        std::sort(heights.begin(), heights.end(), std::greater<int>());
        QList<int> uniqueHeights;
        for (int h : heights) {
            if (!uniqueHeights.contains(h) && h >= 144) {
                uniqueHeights.append(h);
            }
        }

        MediaStreamOption bestVideo;
        bestVideo.id = "best_video";
        int topH = uniqueHeights.first();
        QString topLabel = QString::number(topH) + "p";
        if (topH >= 2160) topLabel = "4K (2160p)";
        else if (topH >= 1440) topLabel = "2K (1440p)";
        else if (topH >= 1080) topLabel = "1080p (Full HD)";
        else if (topH >= 720) topLabel = "720p (HD)";
        bestVideo.resolution = QString("Best Quality (%1)").arg(topLabel);
        bestVideo.container = "mp4";
        bestVideo.codec = "H.264 / AAC (Highest)";
        bestVideo.sizeFormatted = "Max Quality";
        bestVideo.isAudioOnly = false;
        options.append(bestVideo);

        if (uniqueHeights.size() > 1) {
            for (int h : uniqueHeights) {
                MediaStreamOption opt;
                if (h >= 2160) {
                    opt.id = "video_4k";
                    opt.resolution = "2160p (4K Ultra HD)";
                } else {
                    opt.id = QString("video_%1p").arg(h);
                    if (h == 1440) opt.resolution = "1440p (2K Quad HD)";
                    else if (h == 1080) opt.resolution = "1080p (Full HD)";
                    else if (h == 720) opt.resolution = "720p (HD)";
                    else if (h == 480) opt.resolution = "480p (SD)";
                    else opt.resolution = QString("%1p").arg(h);
                }
                opt.container = "mp4";
                opt.codec = "H.264 / AAC";
                opt.sizeFormatted = QString("%1p Stream").arg(h);
                opt.isAudioOnly = false;
                options.append(opt);
            }
        }
    } else {
        MediaStreamOption bestVideo;
        bestVideo.id = "best_video";
        bestVideo.resolution = "Video (MP4 / Best Quality)";
        bestVideo.container = "mp4";
        bestVideo.codec = "H.264 / AAC (HD/4K)";
        bestVideo.sizeFormatted = "Full Quality";
        bestVideo.isAudioOnly = false;
        options.append(bestVideo);
    }

    MediaStreamOption audioMp3;
    audioMp3.id = "audio_mp3";
    audioMp3.resolution = "Audio Only (320 kbps MP3)";
    audioMp3.container = "mp3";
    audioMp3.codec = "MP3 (320 kbps HQ)";
    audioMp3.sizeFormatted = "Studio Quality";
    audioMp3.isAudioOnly = true;
    options.append(audioMp3);

    MediaStreamOption audioM4a;
    audioM4a.id = "audio_m4a";
    audioM4a.resolution = "Audio Only (M4A / AAC)";
    audioM4a.container = "m4a";
    audioM4a.codec = "AAC HQ";
    audioM4a.sizeFormatted = "Original Audio";
    audioM4a.isAudioOnly = true;
    options.append(audioM4a);

    info->setStreamOptions(options);
}

void UrlAnalyzer::startSpotifyResolve(const QUrl &url) {
    m_spotifyTitle.clear();
    m_spotifyThumb.clear();

    QString urlStr = url.toString();
    QRegularExpression playlistIdRe(R"(playlist/([a-zA-Z0-9]+))");
    QRegularExpression albumIdRe(R"(album/([a-zA-Z0-9]+))");
    QRegularExpression trackIdRe(R"(track/([a-zA-Z0-9]+))");

    QUrl targetUrl;
    auto plMatch = playlistIdRe.match(urlStr);
    auto albMatch = albumIdRe.match(urlStr);
    auto trkMatch = trackIdRe.match(urlStr);
    if (plMatch.hasMatch()) {
        targetUrl = QUrl(QString("https://open.spotify.com/embed/playlist/%1").arg(plMatch.captured(1)));
    } else if (albMatch.hasMatch()) {
        targetUrl = QUrl(QString("https://open.spotify.com/embed/album/%1").arg(albMatch.captured(1)));
    } else if (trkMatch.hasMatch()) {
        targetUrl = QUrl(QString("https://open.spotify.com/embed/track/%1").arg(trkMatch.captured(1)));
    } else {
        targetUrl = url;
    }

    QNetworkRequest request(targetUrl);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Accept-Language", "en-US,en;q=0.9");

    m_currentReply = m_netManager.get(request);
    connect(m_currentReply, &QNetworkReply::finished, this, &UrlAnalyzer::onSpotifyOembedFinished);
}

void UrlAnalyzer::onSpotifyOembedFinished() {
    if (!m_currentReply) return;

    QNetworkReply *reply = m_currentReply;
    m_currentReply = nullptr;
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        failAnalysis("Spotify link could not be resolved or is private. Please check the URL.");
        m_isAnalyzing = false;
        emit analyzingChanged();
        return;
    }

    QByteArray data = reply->readAll();
    QString html = QString::fromUtf8(data);

    // Check for Spotify Playlist / Album __NEXT_DATA__ trackList
    QRegularExpression nextDataRe(R"(<script\s+id=["']__NEXT_DATA__["'][^>]*>(.*?)</script>)", QRegularExpression::DotMatchesEverythingOption);
    auto nextMatch = nextDataRe.match(html);
    if (nextMatch.hasMatch()) {
        QJsonDocument doc = QJsonDocument::fromJson(nextMatch.captured(1).toUtf8());
        if (doc.isObject()) {
            QJsonObject entity = doc.object()
                .value("props").toObject()
                .value("pageProps").toObject()
                .value("state").toObject()
                .value("data").toObject()
                .value("entity").toObject();
            QJsonArray trackList = entity.value("trackList").toArray();
            if (!trackList.isEmpty()) {
                QString entityType = entity.value("type").toString().toLower();
                QString listName = entity.value("name").toString().trimmed();
                if (listName.isEmpty()) listName = "Spotify Playlist";
                QString creator = entity.value("subtitle").toString().replace(QChar(0x00A0), ' ').trimmed();

                QString coverUrl;
                QJsonArray coverSources = entity.value("coverArt").toObject().value("sources").toArray();
                if (!coverSources.isEmpty()) {
                    coverUrl = coverSources.first().toObject().value("url").toString();
                }
                if (coverUrl.isEmpty()) {
                    QJsonArray visImages = entity.value("visualIdentity").toObject().value("image").toArray();
                    if (!visImages.isEmpty()) {
                        coverUrl = visImages.first().toObject().value("url").toString();
                    }
                }

                QVariantList tracks;
                for (int i = 0; i < trackList.size(); ++i) {
                    QJsonObject trk = trackList.at(i).toObject();
                    QString trkTitle = trk.value("title").toString().replace(QChar(0x00A0), ' ').trimmed();
                    QString trkArtist = trk.value("subtitle").toString().replace(QChar(0x00A0), ' ').trimmed();
                    if (trkTitle.isEmpty()) continue;

                    QString displayTitle = trkArtist.isEmpty() ? trkTitle : QString("%1 - %2").arg(trkArtist, trkTitle);
                    QString primaryArtist = trkArtist.section(',', 0, 0).trimmed();
                    QString searchQuery = primaryArtist.isEmpty() ? trkTitle : QString("%1 %2").arg(primaryArtist, trkTitle);
                    QString searchUrl = QString("ytsearch1:%1").arg(searchQuery);

                    QVariantMap ep;
                    ep["season"] = 1;
                    ep["episode"] = tracks.size() + 1;
                    ep["label"] = QString("%1. %2").arg(tracks.size() + 1).arg(displayTitle);
                    ep["title"] = displayTitle;
                    ep["url"] = searchUrl;
                    ep["isDirect"] = false;
                    tracks.append(ep);
                }

                if (!tracks.isEmpty()) {
                    MediaInfo *info = new MediaInfo(this);
                    info->setTitle(listName);
                    info->setAuthor(creator.isEmpty() ? (entityType == "album" ? "Spotify Album" : "Spotify Playlist") : (creator + " • Spotify"));
                    info->setThumbnailUrl(coverUrl);
                    QString firstUrl = tracks.first().toMap().value("url").toString();
                    info->setUrl(firstUrl);
                    info->setIsDirectFile(false);
                    info->setIsAudioOnly(true);
                    info->setDuration(QString("%1 tracks").arg(tracks.size()));

                    QList<MediaStreamOption> opts;
                    opts.append({ "audio_mp3",     "320 kbps", "mp3", "MP3", 0, "Best Audio", true });
                    opts.append({ "audio_mp3_256", "256 kbps", "mp3", "MP3", 0, "High Audio", true });
                    opts.append({ "audio_mp3_192", "192 kbps", "mp3", "MP3", 0, "Standard",   true });
                    opts.append({ "audio_mp3_128", "128 kbps", "mp3", "MP3", 0, "Compact",    true });
                    opts.append({ "audio_m4a",     "AAC",      "m4a", "M4A", 0, "Native AAC", true });
                    info->setStreamOptions(opts);
                    info->setAvailableEpisodes(tracks);

                    if (m_currentInfo) m_currentInfo->deleteLater();
                    m_currentInfo = info;
                    m_isAnalyzing = false;
                    emit analyzingChanged();
                    emit mediaInfoChanged();
                    emit analysisSuccess(info);
                    return;
                }
            }
        }
    }

    QString artist;

    QRegularExpression embedArtistRe(R"raw("artists"\s*:\s*\[\s*\{\s*"name"\s*:\s*"([^"]+)")raw", QRegularExpression::CaseInsensitiveOption);
    auto mEmbedArtist = embedArtistRe.match(html);
    if (mEmbedArtist.hasMatch()) {
        artist = mEmbedArtist.captured(1).trimmed();
    }

    QRegularExpression embedNameRe(R"raw("name"\s*:\s*"([^"]+)")raw", QRegularExpression::CaseInsensitiveOption);
    auto mEmbedName = embedNameRe.match(html);
    if (mEmbedName.hasMatch() && m_spotifyTitle.isEmpty()) {
        m_spotifyTitle = mEmbedName.captured(1).trimmed();
    }

    QRegularExpression embedImgRe(R"raw("coverArt"\s*:\s*\{[^\}]*"url"\s*:\s*"([^"]+)")raw", QRegularExpression::CaseInsensitiveOption);
    auto mEmbedImg = embedImgRe.match(html);
    if (mEmbedImg.hasMatch() && m_spotifyThumb.isEmpty()) {
        m_spotifyThumb = mEmbedImg.captured(1).trimmed();
    }

    // 2. Standard page meta tags fallback
    if (artist.isEmpty()) {
        QRegularExpression artistRe(R"(name=["']music:musician_description["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto mArtist = artistRe.match(html);
        if (mArtist.hasMatch()) {
            artist = mArtist.captured(1).trimmed();
        }
    }
    if (m_spotifyTitle.isEmpty()) {
        QRegularExpression titleRe(R"(property=["']og:title["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto mTitle = titleRe.match(html);
        if (mTitle.hasMatch()) {
            m_spotifyTitle = mTitle.captured(1).trimmed();
        }
    }
    if (m_spotifyThumb.isEmpty()) {
        QRegularExpression imgRe(R"(property=["']og:image["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
        auto mImg = imgRe.match(html);
        if (mImg.hasMatch()) {
            m_spotifyThumb = mImg.captured(1).trimmed();
        }
    }

    // 3. Title tag fallback
    if (artist.isEmpty() || m_spotifyTitle.isEmpty()) {
        QRegularExpression titleTagRe(R"(<title>([^<]+)\s*-\s*song\s*(?:and\s*lyrics)?\s*by\s*([^<|]+)\s*\|\s*Spotify</title>)", QRegularExpression::CaseInsensitiveOption);
        auto mTitleTag = titleTagRe.match(html);
        if (mTitleTag.hasMatch()) {
            if (m_spotifyTitle.isEmpty()) m_spotifyTitle = mTitleTag.captured(1).trimmed();
            if (artist.isEmpty()) artist = mTitleTag.captured(2).trimmed();
        }
    }

    if (m_spotifyTitle.isEmpty()) {
        failAnalysis("Spotify track info could not be read. Please enter a direct YouTube or media link.");
        m_isAnalyzing = false;
        emit analyzingChanged();
        return;
    }

    int spotifyDurationSec = 0;
    QRegularExpression embedDurRe(R"raw("duration"\s*:\s*(\d+))raw");
    auto mEmbedDur = embedDurRe.match(html);
    if (mEmbedDur.hasMatch()) {
        qint64 durMs = mEmbedDur.captured(1).toLongLong();
        if (durMs > 10000 && durMs < 7200000) {
            spotifyDurationSec = static_cast<int>(durMs / 1000);
        }
    }

    QString searchQuery = artist.isEmpty() ? m_spotifyTitle : QString("%1 - %2").arg(artist, m_spotifyTitle);
    QString displayTitle = artist.isEmpty() ? m_spotifyTitle : QString("%1 - %2").arg(artist, m_spotifyTitle);
    m_spotifyTitle = displayTitle;

    m_searchScFallback = false;
    startSearchFallback(searchQuery, displayTitle, artist, m_spotifyThumb, "Spotify", spotifyDurationSec);
}

void UrlAnalyzer::onSpotifySearchFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    onSearchFallbackFinished(exitCode, exitStatus);
}

void UrlAnalyzer::startSearchFallback(const QString &searchQuery, const QString &displayTitle, const QString &displayAuthor, const QString &displayThumb, const QString &sourceName, int targetDurationSec) {
    m_searchTitle = displayTitle;
    m_searchAuthor = displayAuthor;
    m_searchThumb = displayThumb;
    m_searchSource = sourceName;
    m_searchQuery = searchQuery;
    m_searchTargetDurationSec = targetDurationSec;

    QString ytDlpExe = FFmpegProcessor::findYtDlpExecutable();
    if (ytDlpExe.isEmpty()) {
        failAnalysis("yt-dlp video motoru bulunamadı.");
        m_isAnalyzing = false;
        emit analyzingChanged();
        return;
    }

    m_ytDlpProcess = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    m_ytDlpProcess->setProcessEnvironment(env);

    QStringList args;
    args << "--encoding" << "utf-8";
    args << "--flat-playlist";
    args << "--print" << "%(title)s|||%(uploader)s|||%(duration)s|||%(duration_string)s|||%(thumbnail)s|||%(url)s";
    args << "--no-warnings";
    args << "--no-check-certificates";
    if (ProxyManager::instance() && !ProxyManager::instance()->proxyUrl().isEmpty()) {
        args << "--proxy" << ProxyManager::instance()->proxyUrl();
        args << "--geo-bypass";
    }
    args << QString("%1:%2").arg(m_searchScFallback ? "scsearch3" : "ytsearch5", searchQuery);

    connect(m_ytDlpProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &UrlAnalyzer::onSearchFallbackFinished);
    m_ytDlpProcess->start(ytDlpExe, args);
}

void UrlAnalyzer::onSearchFallbackFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    m_isAnalyzing = false;
    emit analyzingChanged();

    if (!m_ytDlpProcess) return;

    QString output = QString::fromUtf8(m_ytDlpProcess->readAllStandardOutput()).trimmed();
    m_ytDlpProcess->deleteLater();
    m_ytDlpProcess = nullptr;

    if (exitStatus == QProcess::NormalExit && exitCode == 0 && !output.isEmpty()) {
        const QStringList lines = output.split('\n', Qt::SkipEmptyParts);
        const QString origLower = m_searchTitle.toLower();
        const QString artistLower = m_searchAuthor.toLower().trimmed();
        static const QStringList noisyTags = {
            "live", "remix", "slowed", "reverb", "nightcore", "cover",
            "karaoke", "instrumental", "8d", "sped up", "mashup",
            "reaction", "concert", "lyrics", "lyric", "drum", "guitar", "piano"
        };

        int bestScore = -100000;
        QString bestTitle, bestAuthor, bestDuration, bestThumb, bestUrl;

        for (int i = 0; i < lines.size(); ++i) {
            QStringList parts = lines.at(i).trimmed().split("|||");
            if (parts.size() < 6) continue;

            QString candTitle = parts.value(0).trimmed();
            QString candUploader = parts.value(1).trimmed();
            int candDurSec = static_cast<int>(parts.value(2).trimmed().toDouble());
            QString candDurStr = parts.value(3).trimmed();
            QString candThumb = parts.value(4).trimmed();
            QString candUrl = parts.value(5).trimmed();
            if (candUrl.isEmpty() || candUrl == "NA") continue;
            if (!candUrl.startsWith("http")) {
                candUrl = "https://www.youtube.com/watch?v=" + candUrl;
            }

            QString tLow = candTitle.toLower();
            QString uLow = candUploader.toLower();
            int score = (5 - i);

            if (uLow.endsWith(" - topic")) {
                score += (!artistLower.isEmpty() && uLow.contains(artistLower)) ? 55 : 25;
            } else if (!artistLower.isEmpty() && uLow.contains(artistLower)) {
                score += 35;
            }

            if (tLow.contains("official audio") || tLow.contains("(audio)")) {
                score += 25;
            }
            if (tLow.contains("official video") || tLow.contains("music video") || tLow.contains("official mv")) {
                score -= 25;
            }

            for (const QString &tag : noisyTags) {
                if (tLow.contains(tag) && !origLower.contains(tag)) {
                    score -= 45;
                }
            }

            if (m_searchTargetDurationSec > 0 && candDurSec > 0) {
                int diff = qAbs(candDurSec - m_searchTargetDurationSec);
                if (diff <= 5) score += 45;
                else if (diff <= 12) score += 20;
                else if (diff <= 25) score += 5;
                else if (diff > 45) score -= 35;
            }

            if (score > bestScore) {
                bestScore = score;
                bestTitle = candTitle;
                bestAuthor = candUploader;
                bestDuration = (candDurStr != "NA" && !candDurStr.isEmpty()) ? candDurStr : "";
                if (bestDuration.isEmpty() && candDurSec > 0) {
                    bestDuration = QString("%1:%2").arg(candDurSec / 60).arg(candDurSec % 60, 2, 10, QChar('0'));
                }
                bestThumb = (candThumb != "NA") ? candThumb : "";
                bestUrl = candUrl;
            }
        }

        if (!bestUrl.isEmpty()) {
            if (m_currentInfo) {
                m_currentInfo->deleteLater();
            }
            m_currentInfo = new MediaInfo(this);
            m_currentInfo->setUrl(bestUrl);
            m_currentInfo->setTitle(m_searchTitle.isEmpty() ? bestTitle : m_searchTitle);
            m_currentInfo->setAuthor(m_searchAuthor.isEmpty() ? QString("%1 • %2").arg(m_searchSource, bestAuthor) : QString("%1 • %2").arg(m_searchSource, m_searchAuthor));
            m_currentInfo->setDuration(bestDuration);
            m_currentInfo->setThumbnailUrl(normalizeThumbnailForQt(m_searchThumb.isEmpty() ? bestThumb : m_searchThumb, bestUrl));
            m_currentInfo->setIsDirectFile(false);
            m_currentInfo->setIsAudioOnly(true);

            populateWebStreamOptions(m_currentInfo);

            emit mediaInfoChanged();
            emit analysisSuccess(m_currentInfo);
            return;
        }
    }

    if (!m_searchScFallback && !m_searchQuery.isEmpty()) {
        m_searchScFallback = true;
        m_isAnalyzing = true;
        emit analyzingChanged();
        startSearchFallback(m_searchQuery, m_searchTitle, m_searchAuthor, m_searchThumb, m_searchSource, m_searchTargetDurationSec);
        return;
    }

    m_searchScFallback = false;
    failAnalysis(QString("%1 parçası (%2) DRM ile şifrelenmiş ve alternatif serbest akış bulunamadı.").arg(m_searchSource, m_searchTitle));
}

void UrlAnalyzer::startSoundCloudDrmFallback(const QUrl &url) {
    abortCurrentReply();
    m_isAnalyzing = true;
    emit analyzingChanged();

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    request.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Accept-Language", "en-US,en;q=0.9");

    m_currentReply = m_netManager.get(request);
    connect(m_currentReply, &QNetworkReply::finished, this, &UrlAnalyzer::onSoundCloudDrmFinished);
}

void UrlAnalyzer::onSoundCloudDrmFinished() {
    if (!m_currentReply) return;

    QNetworkReply *reply = m_currentReply;
    m_currentReply = nullptr;
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("SoundCloud DRM koruması: Parça yayıncı tarafından şifrelenmiştir ve doğrudan indirilemiyor.");
        return;
    }

    QString html = QString::fromUtf8(reply->readAll());
    QString title, artist, thumb;

    QRegularExpression titleRe(R"(property=["']og:title["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto mTitle = titleRe.match(html);
    if (mTitle.hasMatch()) {
        title = mTitle.captured(1).trimmed();
    }

    QRegularExpression imgRe(R"(property=["']og:image["']\s+content=["']([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto mImg = imgRe.match(html);
    if (mImg.hasMatch()) {
        thumb = mImg.captured(1).trimmed();
    }

    QRegularExpression userRe(R"(property=["']soundcloud:user["']\s+content=["']https?://[^"']*/([^"']+)["'])", QRegularExpression::CaseInsensitiveOption);
    auto mUser = userRe.match(html);
    if (mUser.hasMatch()) {
        artist = mUser.captured(1).trimmed();
    }

    if (artist.isEmpty()) {
        QRegularExpression descRe("by\\s+([^#\\r\\n]+?)\\s+#np", QRegularExpression::CaseInsensitiveOption);
        auto mDesc = descRe.match(html);
        if (mDesc.hasMatch()) {
            artist = mDesc.captured(1).trimmed();
        }
    }

    if (artist.isEmpty() || title.isEmpty()) {
        QUrl u(m_analyzingUrl);
        QString path = u.path();
        QStringList segments = path.split('/', Qt::SkipEmptyParts);
        if (segments.size() >= 2) {
            if (artist.isEmpty()) artist = segments.value(0);
            if (title.isEmpty()) title = segments.value(1).replace('-', ' ');
        }
    }

    if (title.isEmpty()) {
        m_isAnalyzing = false;
        emit analyzingChanged();
        failAnalysis("SoundCloud DRM koruması: Parça şifreli olduğu için doğrudan indirilemez.");
        return;
    }

    QString searchQuery = artist.isEmpty() ? title : QString("%1 - %2").arg(artist, title);
    m_searchScFallback = false;
    startSearchFallback(searchQuery, title, artist, thumb, "SoundCloud (DRM)");
}
