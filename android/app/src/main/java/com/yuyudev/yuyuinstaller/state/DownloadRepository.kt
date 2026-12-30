package com.yuyudev.yuyuinstaller.state

import android.content.Context
import android.util.Log
import com.yausername.ffmpeg.FFmpeg
import com.yausername.youtubedl_android.YoutubeDL
import com.yausername.youtubedl_android.YoutubeDLRequest
import com.yuyudev.yuyuinstaller.download.CookieStore
import com.yuyudev.yuyuinstaller.download.DownloadService
import com.yuyudev.yuyuinstaller.download.MediaStoreSaver
import com.yuyudev.yuyuinstaller.model.AnalyzedMedia
import com.yuyudev.yuyuinstaller.model.DownloadQuality
import com.yuyudev.yuyuinstaller.model.DownloadStatus
import com.yuyudev.yuyuinstaller.model.DownloadTask
import com.yuyudev.yuyuinstaller.model.UiState
import com.yuyudev.yuyuinstaller.proxy.WarpProxyManager
import com.yuyudev.yuyuinstaller.resolver.AnimeResolver
import com.yuyudev.yuyuinstaller.resolver.SpotifyResolver
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONObject
import java.util.UUID
import java.util.concurrent.TimeUnit

object DownloadRepository {
    private const val TAG = "YuYuInstallerRepo"
    private const val PREFS_NAME = "yuyuinstaller_prefs"
    const val CURRENT_VERSION = "1.3.3"

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val httpClient = OkHttpClient.Builder()
        .connectTimeout(10, TimeUnit.SECONDS)
        .readTimeout(15, TimeUnit.SECONDS)
        .build()

    private val _state = MutableStateFlow(UiState())
    val state: StateFlow<UiState> = _state.asStateFlow()

    @Volatile
    private var appContext: Context? = null
    private var engineReadySignal = CompletableDeferred<Boolean>()
    private var analyzeJob: Job? = null
    private var warpJob: Job? = null

    fun init(context: Context) {
        if (appContext != null) return
        val ctx = context.applicationContext
        appContext = ctx

        val prefs = ctx.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        val dark = prefs.getBoolean("dark_theme", true)
        val lang = prefs.getString("language", "tr") ?: "tr"
        val defQuality = DownloadQuality.fromId(prefs.getString("default_quality", DownloadQuality.FHD_1080.id))
        val folderUri = prefs.getString("custom_folder_uri", null)?.takeIf { it.isNotBlank() }
        val folderDisplay = MediaStoreSaver.formatTreeUriDisplay(folderUri)
        val cookiesExist = CookieStore.hasCookies(ctx)
        val savedCookieCount = prefs.getInt("cookie_count", if (cookiesExist) 1 else 0)

        _state.update {
            it.copy(
                darkTheme = dark,
                language = lang,
                defaultQuality = defQuality,
                selectedQuality = defQuality,
                customFolderUri = folderUri,
                customFolderDisplay = folderDisplay,
                hasCookies = cookiesExist,
                cookieCount = if (cookiesExist) savedCookieCount else 0
            )
        }

        scope.launch {
            try {
                YoutubeDL.getInstance().init(ctx)
                FFmpeg.getInstance().init(ctx)
                val ver = runCatching { YoutubeDL.getInstance().version(ctx).orEmpty() }.getOrDefault("")
                _state.update {
                    it.copy(
                        engineReady = true,
                        engineInitializing = false,
                        engineError = null,
                        ytDlpVersion = ver
                    )
                }
                engineReadySignal.complete(true)
            } catch (e: Throwable) {
                Log.e(TAG, "Engine init failed", e)
                _state.update {
                    it.copy(
                        engineReady = false,
                        engineInitializing = false,
                        engineError = e.message ?: "Motor başlatılamadı"
                    )
                }
                engineReadySignal.complete(false)
            }
        }
    }

    suspend fun awaitEngineReady(): Boolean = engineReadySignal.await()

    fun setDarkTheme(dark: Boolean) {
        _state.update { it.copy(darkTheme = dark) }
        appContext?.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            ?.edit()?.putBoolean("dark_theme", dark)?.apply()
    }

    fun toggleLanguage() {
        val next = if (_state.value.language == "tr") "en" else "tr"
        _state.update { it.copy(language = next) }
        appContext?.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            ?.edit()?.putString("language", next)?.apply()
    }

    fun setDefaultQuality(q: DownloadQuality) {
        _state.update { it.copy(defaultQuality = q, selectedQuality = q) }
        appContext?.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            ?.edit()?.putString("default_quality", q.id)?.apply()
    }

    fun setCustomFolderUri(uriString: String?) {
        val clean = uriString?.takeIf { it.isNotBlank() }
        val display = MediaStoreSaver.formatTreeUriDisplay(clean)
        _state.update {
            it.copy(
                customFolderUri = clean,
                customFolderDisplay = display
            )
        }
        appContext?.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            ?.edit()?.putString("custom_folder_uri", clean ?: "")?.apply()
    }

    fun refreshCookiesFromWebView(): Int {
        val ctx = appContext ?: return 0
        val count = CookieStore.exportFromWebView(ctx)
        val has = CookieStore.hasCookies(ctx)
        _state.update { it.copy(hasCookies = has, cookieCount = count) }
        ctx.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .edit().putInt("cookie_count", count).apply()
        return count
    }

    fun clearCookies() {
        val ctx = appContext ?: return
        CookieStore.clearAll(ctx)
        _state.update { it.copy(hasCookies = false, cookieCount = 0) }
        ctx.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .edit().putInt("cookie_count", 0).apply()
    }

    fun activeCookieFilePath(): String? {
        val ctx = appContext ?: return null
        return if (CookieStore.hasCookies(ctx)) CookieStore.cookieFile(ctx).absolutePath else null
    }

    fun toggleWarp() {
        val ctx = appContext ?: return
        val st = _state.value
        val isEn = st.language == "en"

        if (st.warpConnected || st.warpConnecting) {
            warpJob?.cancel()
            WarpProxyManager.stop()
            _state.update {
                it.copy(
                    warpConnecting = false,
                    warpConnected = false,
                    warpStatus = if (isEn) "Off" else "Kapalı",
                    warpExitInfo = ""
                )
            }
            return
        }

        warpJob?.cancel()
        _state.update {
            it.copy(
                warpConnecting = true,
                warpConnected = false,
                warpStatus = if (isEn) "Starting WARP..." else "WARP başlatılıyor...",
                warpExitInfo = ""
            )
        }

        warpJob = scope.launch {
            try {
                val trace = WarpProxyManager.start(
                    context = ctx,
                    onStatus = { msg -> _state.update { it.copy(warpStatus = msg) } },
                    isEn = isEn
                )
                val exit = buildString {
                    if (trace.ip.isNotBlank()) append(trace.ip)
                    if (trace.colo.isNotBlank()) {
                        if (isNotEmpty()) append(" · ")
                        append(trace.colo)
                    }
                }
                _state.update {
                    it.copy(
                        warpConnecting = false,
                        warpConnected = true,
                        warpStatus = if (isEn) "Connected (In-App SOCKS5)" else "Bağlı (Uygulama İçi SOCKS5)",
                        warpExitInfo = exit
                    )
                }
            } catch (e: Throwable) {
                WarpProxyManager.stop()
                _state.update {
                    it.copy(
                        warpConnecting = false,
                        warpConnected = false,
                        warpStatus = e.message ?: if (isEn) "WARP failed" else "WARP bağlanamadı",
                        warpExitInfo = ""
                    )
                }
            }
        }
    }

    fun setInputUrl(url: String) {
        _state.update { it.copy(inputUrl = url, analyzeError = null) }
    }

    fun setEditableFileName(name: String) {
        _state.update { it.copy(editableFileName = name) }
    }

    fun setSelectedQuality(quality: DownloadQuality) {
        _state.update { it.copy(selectedQuality = quality) }
    }

    fun toggleBatchItem(id: String) {
        _state.update { st ->
            val next = if (id in st.selectedBatchIds) st.selectedBatchIds - id else st.selectedBatchIds + id
            st.copy(selectedBatchIds = next)
        }
    }

    fun setAllBatchSelected(selectAll: Boolean) {
        _state.update { st ->
            val ids = if (selectAll) st.analyzedMedia?.batchItems?.map { it.id }?.toSet().orEmpty() else emptySet()
            st.copy(selectedBatchIds = ids)
        }
    }

    fun clearAnalyzed() {
        analyzeJob?.cancel()
        _state.update {
            it.copy(
                isAnalyzing = false,
                analyzeError = null,
                analyzedMedia = null,
                editableFileName = "",
                selectedBatchIds = emptySet()
            )
        }
    }

    fun extractFirstUrl(raw: String): String {
        val match = Regex("https?://[^\\s\"'<>]+", RegexOption.IGNORE_CASE).find(raw)
        return match?.value?.trimEnd('.', ',', ')', ']', ';') ?: raw.trim()
    }

    fun analyzeUrl(rawInput: String? = null) {
        val candidate = extractFirstUrl(rawInput ?: _state.value.inputUrl)
        val isEn = _state.value.language == "en"
        if (candidate.isBlank() || (!candidate.startsWith("http://") && !candidate.startsWith("https://"))) {
            _state.update {
                it.copy(
                    analyzeError = if (isEn) "Please paste a valid http/https link." else "Lütfen geçerli bir http/https linki yapıştır."
                )
            }
            return
        }

        analyzeJob?.cancel()
        _state.update {
            it.copy(
                inputUrl = candidate,
                isAnalyzing = true,
                analyzeError = null,
                analyzedMedia = null,
                selectedBatchIds = emptySet()
            )
        }

        analyzeJob = scope.launch {
            try {
                // 1. Custom Spotify Resolver (Track / Playlist / Album)
                if (SpotifyResolver.matches(candidate)) {
                    val media = SpotifyResolver.resolve(candidate, isEn)
                    val initialSelected = media.batchItems.map { it.id }.toSet()
                    _state.update {
                        it.copy(
                            isAnalyzing = false,
                            analyzeError = null,
                            analyzedMedia = media,
                            editableFileName = media.suggestedFileName,
                            selectedQuality = DownloadQuality.AUDIO_MP3,
                            selectedBatchIds = initialSelected
                        )
                    }
                    return@launch
                }

                // 2. Custom Turkish Anime Site Resolvers (AnimeciX / TürkAnime / TRAnimeİzle)
                if (AnimeResolver.matches(candidate)) {
                    val media = AnimeResolver.resolve(candidate, isEn)
                    val preferred = _state.value.defaultQuality
                    val picked = if (preferred in media.availableQualities) preferred else media.availableQualities.first()
                    // Default to empty batch selection (downloads current analyzed episode unless user ticks multiple episodes)
                    _state.update {
                        it.copy(
                            isAnalyzing = false,
                            analyzeError = null,
                            analyzedMedia = media,
                            editableFileName = media.suggestedFileName,
                            selectedQuality = picked,
                            selectedBatchIds = emptySet()
                        )
                    }
                    return@launch
                }

                // 3. Universal yt-dlp Engine (YouTube, Instagram, TikTok, X, Reddit, SoundCloud, Twitch, etc.)
                val ready = awaitEngineReady()
                if (!ready) {
                    _state.update {
                        it.copy(
                            isAnalyzing = false,
                            analyzeError = it.engineError ?: if (isEn) "Download engine failed to initialize." else "İndirme motoru başlatılamadı."
                        )
                    }
                    return@launch
                }

                val req = YoutubeDLRequest(candidate).apply {
                    addOption("--no-playlist")
                    addOption("--no-warnings")
                    activeCookieFilePath()?.let { addOption("--cookies", it) }
                    WarpProxyManager.activeProxyUrl()?.let { addOption("--proxy", it) }
                }
                val info = YoutubeDL.getInstance().getInfo(req)
                val title = info.title?.takeIf { it.isNotBlank() } ?: "YuYu Media"
                val uploader = info.uploader?.takeIf { it.isNotBlank() }
                    ?: info.extractor?.takeIf { it.isNotBlank() }
                    ?: ""
                val platform = formatExtractorName(info.extractor ?: info.extractorKey ?: "")
                val maxHeight = info.formats
                    ?.mapNotNull { it.height.takeIf { h -> h > 0 } }
                    ?.maxOrNull() ?: 1080

                val qualities = buildList {
                    if (maxHeight >= 2160) add(DownloadQuality.BEST_4K)
                    if (maxHeight >= 1440) add(DownloadQuality.QHD_1440)
                    if (maxHeight >= 1080) add(DownloadQuality.FHD_1080)
                    if (maxHeight >= 720) add(DownloadQuality.HD_720)
                    if (maxHeight >= 360) add(DownloadQuality.SD_480)
                    if (isEmpty()) add(DownloadQuality.FHD_1080)
                    add(DownloadQuality.AUDIO_MP3)
                    add(DownloadQuality.AUDIO_M4A)
                }

                val preferred = _state.value.defaultQuality
                val picked = if (preferred in qualities) preferred else qualities.first()
                val suggestedName = MediaStoreSaver.sanitizeFileName(title)

                val media = AnalyzedMedia(
                    url = candidate,
                    title = title,
                    uploader = uploader,
                    durationSeconds = info.duration,
                    thumbnailUrl = info.thumbnail,
                    platform = platform,
                    availableQualities = qualities,
                    suggestedFileName = suggestedName
                )

                _state.update {
                    it.copy(
                        isAnalyzing = false,
                        analyzeError = null,
                        analyzedMedia = media,
                        editableFileName = suggestedName,
                        selectedQuality = picked,
                        selectedBatchIds = emptySet()
                    )
                }
            } catch (e: Throwable) {
                val clean = simplifyError(e.message, isEn)
                Log.e(TAG, "Analyze failed: $clean", e)
                _state.update {
                    it.copy(
                        isAnalyzing = false,
                        analyzeError = clean
                    )
                }
            }
        }
    }

    fun enqueueAnalyzed(context: Context): Int {
        val current = _state.value
        val media = current.analyzedMedia ?: return 0

        val selectedItems = if (media.batchItems.isNotEmpty() && current.selectedBatchIds.isNotEmpty()) {
            media.batchItems.filter { it.id in current.selectedBatchIds }
        } else {
            emptyList()
        }

        val newTasks = if (selectedItems.isNotEmpty()) {
            selectedItems.map { item ->
                DownloadTask(
                    id = UUID.randomUUID().toString(),
                    url = item.url,
                    title = item.title,
                    fileName = MediaStoreSaver.sanitizeFileName(item.title),
                    thumbnailUrl = media.thumbnailUrl,
                    platform = media.platform,
                    quality = current.selectedQuality,
                    referer = item.referer ?: media.referer,
                    fallbackUrl = item.fallbackUrl,
                    needsEpisodeResolve = item.needsEpisodeResolve
                )
            }
        } else {
            val name = MediaStoreSaver.sanitizeFileName(current.editableFileName.ifBlank { media.suggestedFileName })
            val directUrl = AnimeResolver.pickDirectHeightUrl(media.directHeightUrls, current.selectedQuality) ?: media.url
            listOf(
                DownloadTask(
                    id = UUID.randomUUID().toString(),
                    url = directUrl,
                    title = media.title,
                    fileName = name,
                    thumbnailUrl = media.thumbnailUrl,
                    platform = media.platform,
                    quality = current.selectedQuality,
                    referer = media.referer,
                    fallbackUrl = media.fallbackUrl
                )
            )
        }

        // Preserve queue order (first track/episode starts first; nextQueuedTask takes lastOrNull)
        _state.update {
            it.copy(
                tasks = newTasks.reversed() + it.tasks,
                analyzedMedia = null,
                inputUrl = "",
                editableFileName = "",
                selectedBatchIds = emptySet(),
                analyzeError = null
            )
        }
        DownloadService.start(context)
        return newTasks.size
    }

    fun enqueueQuick(context: Context, quality: DownloadQuality? = null): Boolean {
        val raw = extractFirstUrl(_state.value.inputUrl)
        val isEn = _state.value.language == "en"
        if (raw.isBlank() || (!raw.startsWith("http://") && !raw.startsWith("https://"))) {
            _state.update {
                it.copy(
                    analyzeError = if (isEn) "Please paste a valid http/https link." else "Lütfen geçerli bir http/https linki yapıştır."
                )
            }
            return false
        }
        // Spotify & Anime sites need metadata resolution first
        if (SpotifyResolver.matches(raw) || AnimeResolver.matches(raw)) {
            analyzeUrl(raw)
            return false
        }
        val q = quality ?: _state.value.selectedQuality
        val hostLabel = runCatching {
            android.net.Uri.parse(raw).host?.removePrefix("www.")?.removePrefix("m.").orEmpty()
        }.getOrDefault("Web")
        val fallbackName = "YuYu_${System.currentTimeMillis() % 100000}"
        val task = DownloadTask(
            id = UUID.randomUUID().toString(),
            url = raw,
            title = raw,
            fileName = fallbackName,
            thumbnailUrl = null,
            platform = hostLabel.ifBlank { "Web" },
            quality = q
        )
        _state.update {
            it.copy(
                tasks = listOf(task) + it.tasks,
                inputUrl = "",
                analyzedMedia = null,
                analyzeError = null
            )
        }
        DownloadService.start(context)
        return true
    }

    fun retryTask(context: Context, taskId: String) {
        updateTask(taskId) {
            it.copy(
                status = DownloadStatus.QUEUED,
                progress = 0f,
                etaSeconds = -1L,
                statusDetail = "",
                errorMessage = null
            )
        }
        DownloadService.start(context)
    }

    fun cancelTask(context: Context, taskId: String) {
        DownloadService.cancelTask(context, taskId)
    }

    fun markCanceled(taskId: String) {
        val isEn = _state.value.language == "en"
        updateTask(taskId) {
            if (it.status == DownloadStatus.COMPLETED) it
            else it.copy(
                status = DownloadStatus.CANCELED,
                statusDetail = if (isEn) "Canceled" else "İptal edildi"
            )
        }
    }

    fun removeTask(taskId: String) {
        _state.update { it.copy(tasks = it.tasks.filterNot { t -> t.id == taskId }) }
    }

    fun clearFinishedTasks() {
        _state.update {
            it.copy(
                tasks = it.tasks.filter { t ->
                    t.status == DownloadStatus.QUEUED ||
                        t.status == DownloadStatus.DOWNLOADING ||
                        t.status == DownloadStatus.PROCESSING
                }
            )
        }
    }

    fun nextQueuedTask(): DownloadTask? =
        _state.value.tasks.lastOrNull { it.status == DownloadStatus.QUEUED }

    fun getTask(taskId: String): DownloadTask? =
        _state.value.tasks.firstOrNull { it.id == taskId }

    fun updateTask(taskId: String, transform: (DownloadTask) -> DownloadTask) {
        _state.update { state ->
            state.copy(
                tasks = state.tasks.map { if (it.id == taskId) transform(it) else it }
            )
        }
    }

    fun updateYtDlp() {
        val ctx = appContext ?: return
        if (_state.value.isUpdatingYtDlp) return
        val isEn = _state.value.language == "en"
        _state.update {
            it.copy(
                isUpdatingYtDlp = true,
                ytDlpUpdateMessage = if (isEn) "Checking yt-dlp updates..." else "yt-dlp güncellemeleri kontrol ediliyor..."
            )
        }
        scope.launch {
            try {
                awaitEngineReady()
                val status = YoutubeDL.getInstance().updateYoutubeDL(ctx, YoutubeDL.UpdateChannel._STABLE)
                val ver = runCatching { YoutubeDL.getInstance().version(ctx).orEmpty() }.getOrDefault("")
                val msg = when (status) {
                    YoutubeDL.UpdateStatus.DONE ->
                        if (isEn) "yt-dlp updated ($ver)" else "yt-dlp güncellendi ($ver)"
                    YoutubeDL.UpdateStatus.ALREADY_UP_TO_DATE ->
                        if (isEn) "yt-dlp is already up to date ($ver)" else "yt-dlp zaten güncel ($ver)"
                    else ->
                        if (isEn) "Update check finished ($ver)" else "Kontrol tamamlandı ($ver)"
                }
                _state.update {
                    it.copy(
                        isUpdatingYtDlp = false,
                        ytDlpVersion = ver,
                        ytDlpUpdateMessage = msg
                    )
                }
            } catch (e: Exception) {
                Log.e(TAG, "yt-dlp update failed", e)
                _state.update {
                    it.copy(
                        isUpdatingYtDlp = false,
                        ytDlpUpdateMessage = if (isEn) "Update failed: ${e.message}" else "Güncelleme başarısız: ${e.message}"
                    )
                }
            }
        }
    }

    fun checkAppRelease() {
        if (_state.value.isCheckingRelease) return
        val isEn = _state.value.language == "en"
        _state.update {
            it.copy(
                isCheckingRelease = true,
                releaseStatusMessage = if (isEn) "Checking GitHub..." else "GitHub kontrol ediliyor..."
            )
        }
        scope.launch {
            try {
                val req = Request.Builder()
                    .url("https://api.github.com/repos/Dreaminqs/YuYuInstaller/releases/latest")
                    .header("User-Agent", "YuYuInstaller-Android/$CURRENT_VERSION")
                    .header("Accept", "application/vnd.github+json")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (!resp.isSuccessful) {
                        throw IllegalStateException("HTTP ${resp.code}")
                    }
                    val body = resp.body?.string().orEmpty()
                    val json = JSONObject(body)
                    val tag = json.optString("tag_name", "").removePrefix("v").trim()
                    val htmlUrl = json.optString("html_url", "https://github.com/Dreaminqs/YuYuInstaller/releases")
                    val newer = isVersionNewer(tag, CURRENT_VERSION)
                    _state.update {
                        it.copy(
                            isCheckingRelease = false,
                            latestReleaseVersion = tag,
                            latestReleaseUrl = htmlUrl,
                            releaseStatusMessage = if (newer) {
                                if (isEn) "New version available: v$tag" else "Yeni sürüm mevcut: v$tag"
                            } else {
                                if (isEn) "You are on the latest version (v$CURRENT_VERSION)" else "En güncel sürümdesin (v$CURRENT_VERSION)"
                            }
                        )
                    }
                }
            } catch (e: Exception) {
                _state.update {
                    it.copy(
                        isCheckingRelease = false,
                        releaseStatusMessage = if (isEn) "Could not check updates." else "Güncelleme kontrol edilemedi."
                    )
                }
            }
        }
    }

    private fun isVersionNewer(remote: String, local: String): Boolean {
        if (remote.isBlank()) return false
        val r = remote.split(".").map { it.toIntOrNull() ?: 0 }
        val l = local.split(".").map { it.toIntOrNull() ?: 0 }
        val len = maxOf(r.size, l.size)
        for (i in 0 until len) {
            val rv = r.getOrElse(i) { 0 }
            val lv = l.getOrElse(i) { 0 }
            if (rv > lv) return true
            if (rv < lv) return false
        }
        return false
    }

    private fun formatExtractorName(raw: String): String {
        val clean = raw.substringBefore(':').trim()
        if (clean.isBlank()) return "Web"
        return when (clean.lowercase()) {
            "youtube" -> "YouTube"
            "tiktok" -> "TikTok"
            "instagram" -> "Instagram"
            "twitter", "x" -> "X / Twitter"
            "reddit" -> "Reddit"
            "soundcloud" -> "SoundCloud"
            "twitch" -> "Twitch"
            "facebook" -> "Facebook"
            "vimeo" -> "Vimeo"
            "dailymotion" -> "Dailymotion"
            "bandcamp" -> "Bandcamp"
            else -> clean.replaceFirstChar { it.uppercase() }
        }
    }

    private fun simplifyError(raw: String?, isEn: Boolean): String {
        if (raw.isNullOrBlank()) return if (isEn) "Could not analyze link." else "Link analiz edilemedi."
        val lines = raw.lines().map { it.trim() }.filter { it.isNotEmpty() }
        val err = lines.lastOrNull { it.startsWith("ERROR:", ignoreCase = true) }
            ?: lines.lastOrNull()
            ?: raw
        return err.removePrefix("ERROR:").trim().take(200)
    }
}
