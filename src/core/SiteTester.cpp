#include "SiteTester.h"
#include "FFmpegProcessor.h"
#include "ProxyManager.h"
#include <QNetworkReply>
#include <QNetworkRequest>

static constexpr int kMaxParallelProbes = 3; // each probe may run a yt-dlp process
static constexpr int kSampleTimeoutMs = 45000;
static constexpr int kRequestTimeoutMs = 15000;

static QNetworkRequest browserRequest(const QUrl &url) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    request.setTransferTimeout(kRequestTimeoutMs);
    return request;
}

SiteProbe::SiteProbe(const QUrl &homeUrl, const QStringList &samples, QObject *parent)
    : QObject(parent)
    , m_homeUrl(homeUrl)
    , m_samples(samples)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(kSampleTimeoutMs);
    connect(&m_timeout, &QTimer::timeout, this, [this]() {
        m_nextSample = static_cast<int>(m_samples.size()); // a stalled connection will stall on the next sample too
        sampleFailed("Timed out");
    });
}

void SiteProbe::tryNextSample() {
    if (m_nextSample >= m_samples.size()) {
        checkHomePage();
        return;
    }
    m_followedSearchResult = false;
    m_timeout.start();
    analyze(m_samples.at(m_nextSample++));
}

void SiteProbe::analyze(const QString &url) {
    dropAnalyzer();
    m_analyzer = new UrlAnalyzer(this);
    connect(m_analyzer, &UrlAnalyzer::analysisSuccess, this, &SiteProbe::onResolved);
    connect(m_analyzer, &UrlAnalyzer::analysisError, this, &SiteProbe::sampleFailed);
    m_analyzer->analyzeUrl(url);
}

void SiteProbe::dropAnalyzer() {
    if (!m_analyzer) return;
    disconnect(m_analyzer, nullptr, this, nullptr);
    m_analyzer->deleteLater(); // may be called from one of its own signals
    m_analyzer = nullptr;
}

void SiteProbe::onResolved(MediaInfo *info) {
    if (info->resolvedByYtDlp()) {
        finish(Resolved, info->title()); // yt-dlp only succeeds when it found real formats
        return;
    }

    const QString url = info->url();
    const QString referer = info->referer();
    const QString host = QUrl(url).host();

    // Spotify and DRM tracks resolve to a YouTube/SoundCloud search hit, which must be playable as well
    if (!m_followedSearchResult && !info->isDirectFile()
        && (host.endsWith("youtube.com") || host.endsWith("soundcloud.com"))) {
        m_followedSearchResult = true;
        analyze(url);
        return;
    }
    verifyStream(url, referer);
}

void SiteProbe::sampleFailed(const QString &reason) {
    m_timeout.stop();
    dropAnalyzer();
    dropProcess();
    m_lastError = reason;
    tryNextSample();
}

// Opens the resolved stream the way YtDlpDownloader does: browser impersonation first, then plain.
void SiteProbe::verifyStream(const QString &url, const QString &referer, bool impersonate) {
    dropAnalyzer();
    dropProcess();
    m_timeout.start();

    const QString ytDlpExe = FFmpegProcessor::findYtDlpExecutable();
    if (ytDlpExe.isEmpty()) {
        sampleFailed("yt-dlp not found");
        return;
    }

    QStringList args = { "--simulate", "--no-warnings", "--no-playlist", "--no-check-certificates",
                         "--socket-timeout", "10", "--retries", "1" };
    if (impersonate) {
        args << "--impersonate" << "Chrome" << "--extractor-args" << "generic:impersonate";
    }
    if (!referer.isEmpty()) {
        args << "--referer" << referer;
    }
    if (ProxyManager::instance() && !ProxyManager::instance()->proxyUrl().isEmpty()) {
        args << "--proxy" << ProxyManager::instance()->proxyUrl();
    }
    args << url;

    m_process = new QProcess(this);
    connect(m_process, &QProcess::finished, this, [this, url, referer, impersonate](int exitCode, QProcess::ExitStatus status) {
        const QString error = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
        if (status == QProcess::NormalExit && exitCode == 0) {
            finish(Resolved, QString());
        } else if (impersonate) {
            verifyStream(url, referer, false);
        } else {
            sampleFailed(error.isEmpty() ? QString("Stream did not open") : error.section('\n', -1));
        }
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) sampleFailed("yt-dlp could not be started");
    });
    m_process->start(ytDlpExe, args);
}

void SiteProbe::dropProcess() {
    if (!m_process) return;
    disconnect(m_process, nullptr, this, nullptr);
    m_process->kill();
    m_process->deleteLater();
    m_process = nullptr;
}

void SiteProbe::checkHomePage() {
    QNetworkReply *reply = m_net.get(browserRequest(m_homeUrl));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code > 0 && code < 500) {
            finish(NotResolved, m_lastError);
        } else {
            finish(Unreachable, code > 0 ? QString("HTTP %1").arg(code) : reply->errorString());
        }
    });
}

void SiteProbe::finish(Result result, const QString &detail) {
    if (m_done) return;
    m_done = true;
    m_timeout.stop();
    dropAnalyzer();
    dropProcess();
    emit finished(result, detail);
}

SiteTester::SiteTester(QObject *parent)
    : QAbstractListModel(parent)
{
    // Samples are tried in order until one resolves, so a single removed video does not fail the site.
    m_sites = {
        { "Diziwatch", "diziwatch.app", "https://diziwatch.app/", {
            "https://diziwatch.app/dizi/bleach/sezon-1/bolum-1",
            "https://diziwatch.app/dizi/a-returners-magic-should-be-special/sezon-1/bolum-24" } },
        { "AnimeciX", "animecix.tv", "https://animecix.tv/", {
            "https://animecix.tv/titles/25/season/1/episode/1",
            "https://animecix.tv/titles/7346/season/1/episode/1" } },
        { "OpenAnime", "openani.me", "https://openani.me/", {
            "https://openani.me/anime/naruto/1/1",
            "https://openani.me/anime/bleach/1/1" } },
        { "SonAnime", "sonanime.com", "https://sonanime.com/", {
            "https://sonanime.com/anime/naruto/season/1/episode/1",
            "https://sonanime.com/anime/one-piece/season/1/episode/1" } },
        { "AniArşiv", "aniarsiv.com", "https://aniarsiv.com/", {
            "https://aniarsiv.com/#/anime/naruto",
            "https://aniarsiv.com/#/anime/one-piece" } },
        { "HiAnimes", "hianimes.se", "https://hianimes.se/", {
            "https://hianimes.se/watch/my-status-as-an-assassin-obviously-exceeds-the-heros-episode-1-p27sqc",
            "https://hianimes.se/watch/a-gatherers-adventure-in-isekai-episode-1-2777x0" } },
        { "TürkAnime TV", "turkanime.to", "https://turkanime.to/", {
            "https://turkanime.to/anime/trigun/",
            "https://turkanime.to/video/black-clover-2-sezon-1-bolum/" } },
        { "TRAnimeİzle", "tranimeizle.live", "https://www.tranimeizle.live/", {
            "https://www.tranimeizle.live/josee-to-tora-to-sakana-tachi-izle" } },
        { "YouTube", "youtube.com", "https://www.youtube.com/", {
            "https://www.youtube.com/watch?v=jNQXAC9IVRw",
            "https://www.youtube.com/watch?v=aqz-KE-bpKQ" } },
        { "Instagram", "instagram.com", "https://www.instagram.com/", {
            "https://www.instagram.com/reel/Chunk8-jurw/",
            "https://www.instagram.com/p/aye83DjauH/" } },
        { "TikTok", "tiktok.com", "https://www.tiktok.com/", {
            "https://www.tiktok.com/@patroxofficial/video/6742501081818877190",
            "https://www.tiktok.com/@leenabhushan/video/6748451240264420610" } },
        { "X / Twitter", "x.com", "https://x.com/", {
            "https://x.com/captainamerica/status/719944021058060289" } },
        { "Facebook", "facebook.com", "https://www.facebook.com/", {
            "https://www.facebook.com/cnn/videos/10155529876156509/",
            "https://www.facebook.com/radiokicksfm/videos/3676516585958356/" } },
        { "Reddit", "reddit.com", "https://www.reddit.com/", {
            "https://www.reddit.com/r/videos/comments/6rrwyj/that_small_heart_attack/",
            "https://www.reddit.com/r/aww/comments/90bu6w/heat_index_was_110_degrees_so_we_offered_him_a/" } },
        { "Twitch", "twitch.tv", "https://www.twitch.tv/", {
            "https://clips.twitch.tv/FaintLightGullWholeWheat",
            "https://www.twitch.tv/videos/6528877" } },
        { "Vimeo", "vimeo.com", "https://vimeo.com/", {
            "https://vimeo.com/76979871",
            "https://vimeo.com/1084537" } },
        { "Dailymotion", "dailymotion.com", "https://www.dailymotion.com/", {
            "https://www.dailymotion.com/video/x5kesuj" } },
        { "Rumble", "rumble.com", "https://rumble.com/", {
            "https://rumble.com/vdmum1-moose-the-dog-helps-girls-dig-a-snow-fort.html",
            "https://rumble.com/embed/v5pv5f" } },
        { "Bilibili", "bilibili.com", "https://www.bilibili.com/", {
            "https://www.bilibili.com/video/BV13x41117TL" } },
        { "VK", "vk.com", "https://vk.com/", {
            "https://vk.com/video205387401_165548505" } },
        { "Streamable", "streamable.com", "https://streamable.com/", {
            "https://streamable.com/dnd1",
            "https://streamable.com/moo" } },
        { "Threads", "threads.net", "https://www.threads.net/", {
            "https://www.threads.net/@zuck/post/CuXFPIeLLod" } },
        { "Bluesky", "bsky.app", "https://bsky.app/", {
            "https://bsky.app/profile/bsky.app/post/3l3vgf77uco2g" } },
        { "Pinterest", "pinterest.com", "https://www.pinterest.com/", {
            "https://www.pinterest.com/pin/664281013778109217/" } },
        { "Spotify", "spotify.com", "https://open.spotify.com/", {
            "https://open.spotify.com/track/4cOdK2wGLETKBW3PvgPWqT",
            "https://open.spotify.com/track/0VjIjW4GlUZAMYd2vXMi3b" } },
        { "SoundCloud", "soundcloud.com", "https://soundcloud.com/", {
            "https://soundcloud.com/forss/flickermood",
            "https://soundcloud.com/ethmusic/lostin-powers-she-so-heavy" } },
        { "Bandcamp", "bandcamp.com", "https://bandcamp.com/", {
            "https://benprunty.bandcamp.com/track/lanius-battle",
            "https://c418.bandcamp.com/track/sweden" } },
        { "Mixcloud", "mixcloud.com", "https://www.mixcloud.com/", {
            "https://www.mixcloud.com/dholbach/cryptkeeper/" } },
    };
}

int SiteTester::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant SiteTester::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= count()) return {};
    const Site &site = m_sites.at(index.row());
    switch (role) {
    case NameRole: return site.name;
    case DomainRole: return site.domain;
    case UrlRole: return site.url;
    case StatusRole: return static_cast<int>(site.status);
    case DetailRole: return site.detail;
    default: return {};
    }
}

QHash<int, QByteArray> SiteTester::roleNames() const {
    return {
        { NameRole, "name" }, { DomainRole, "domain" }, { UrlRole, "url" },
        { StatusRole, "status" }, { DetailRole, "detail" }
    };
}

void SiteTester::testAll() {
    if (m_testing) return;
    m_testing = true;
    m_completed = 0;
    m_nextRow = 0;
    for (int row = 0; row < count(); ++row) {
        setStatus(row, Untested);
    }
    emit progressChanged();
    for (int i = 0; i < kMaxParallelProbes; ++i) {
        startNext();
    }
}

void SiteTester::startNext() {
    if (m_nextRow >= count()) return;
    const int row = m_nextRow++;
    setStatus(row, Testing);

    auto *probe = new SiteProbe(QUrl(m_sites.at(row).url), m_sites.at(row).samples, this);
    connect(probe, &SiteProbe::finished, this, [this, probe, row](int result, const QString &detail) {
        probe->deleteLater();
        const Status status = result == SiteProbe::Resolved    ? Working
                            : result == SiteProbe::NotResolved ? NotResolving
                                                               : Unreachable;
        setStatus(row, status, detail);
        if (++m_completed == count()) {
            m_testing = false;
        }
        emit progressChanged();
        startNext();
    });
    probe->start();
}

void SiteTester::setStatus(int row, Status status, const QString &detail) {
    m_sites[row].status = status;
    m_sites[row].detail = detail;
    emit dataChanged(index(row), index(row), { StatusRole, DetailRole });
}
