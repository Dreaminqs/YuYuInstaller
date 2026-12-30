package com.yuyudev.yuyuinstaller.model

enum class DownloadQuality(
    val id: String,
    val maxHeight: Int,
    val isAudio: Boolean,
    val shortLabel: String,
    val labelTr: String,
    val labelEn: String,
    val defaultExt: String
) {
    BEST_4K("4k", 2160, false, "4K", "4K UHD · 2160p", "4K UHD · 2160p", "mp4"),
    QHD_1440("1440p", 1440, false, "2K", "2K QHD · 1440p", "2K QHD · 1440p", "mp4"),
    FHD_1080("1080p", 1080, false, "1080p", "Full HD · 1080p", "Full HD · 1080p", "mp4"),
    HD_720("720p", 720, false, "720p", "HD · 720p", "HD · 720p", "mp4"),
    SD_480("480p", 480, false, "480p", "SD · 480p", "SD · 480p", "mp4"),
    AUDIO_MP3("mp3", 0, true, "MP3", "MP3 · 320 kbps Ses", "MP3 · 320 kbps Audio", "mp3"),
    AUDIO_M4A("m4a", 0, true, "M4A", "M4A · Orijinal Ses", "M4A · Original Audio", "m4a");

    fun label(isEn: Boolean): String = if (isEn) labelEn else labelTr

    companion object {
        fun fromId(id: String?): DownloadQuality =
            entries.firstOrNull { it.id == id } ?: FHD_1080
    }
}

data class BatchMediaItem(
    val id: String,
    val label: String,
    val title: String,
    val url: String,
    val fallbackUrl: String? = null,
    val referer: String? = null,
    val needsEpisodeResolve: Boolean = false
)

data class AnalyzedMedia(
    val url: String,
    val title: String,
    val uploader: String,
    val durationSeconds: Int,
    val thumbnailUrl: String?,
    val platform: String,
    val availableQualities: List<DownloadQuality>,
    val suggestedFileName: String,
    val referer: String? = null,
    val fallbackUrl: String? = null,
    val directHeightUrls: Map<Int, String> = emptyMap(),
    val batchItems: List<BatchMediaItem> = emptyList(),
    val batchLabelTr: String = "",
    val batchLabelEn: String = ""
)

enum class DownloadStatus {
    QUEUED,
    DOWNLOADING,
    PROCESSING,
    COMPLETED,
    FAILED,
    CANCELED
}

data class DownloadTask(
    val id: String,
    val url: String,
    val title: String,
    val fileName: String,
    val thumbnailUrl: String?,
    val platform: String,
    val quality: DownloadQuality,
    val referer: String? = null,
    val fallbackUrl: String? = null,
    val needsEpisodeResolve: Boolean = false,
    val status: DownloadStatus = DownloadStatus.QUEUED,
    val progress: Float = 0f,
    val etaSeconds: Long = -1L,
    val statusDetail: String = "",
    val outputUriString: String? = null,
    val mimeType: String? = null,
    val fileSizeBytes: Long = 0L,
    val errorMessage: String? = null,
    val createdAtMs: Long = System.currentTimeMillis()
)

data class UiState(
    val engineReady: Boolean = false,
    val engineInitializing: Boolean = true,
    val engineError: String? = null,
    val ytDlpVersion: String = "",

    val inputUrl: String = "",
    val isAnalyzing: Boolean = false,
    val analyzeError: String? = null,
    val analyzedMedia: AnalyzedMedia? = null,
    val editableFileName: String = "",
    val selectedQuality: DownloadQuality = DownloadQuality.FHD_1080,
    val selectedBatchIds: Set<String> = emptySet(),

    val tasks: List<DownloadTask> = emptyList(),

    val darkTheme: Boolean = true,
    val language: String = "tr",
    val defaultQuality: DownloadQuality = DownloadQuality.FHD_1080,
    val customFolderUri: String? = null,
    val customFolderDisplay: String = "",
    val hasCookies: Boolean = false,
    val cookieCount: Int = 0,

    val warpConnecting: Boolean = false,
    val warpConnected: Boolean = false,
    val warpStatus: String = "",
    val warpExitInfo: String = "",

    val isUpdatingYtDlp: Boolean = false,
    val ytDlpUpdateMessage: String? = null,

    val isCheckingRelease: Boolean = false,
    val latestReleaseVersion: String? = null,
    val latestReleaseUrl: String? = null,
    val releaseStatusMessage: String? = null
) {
    val activeCount: Int
        get() = tasks.count {
            it.status == DownloadStatus.QUEUED ||
                it.status == DownloadStatus.DOWNLOADING ||
                it.status == DownloadStatus.PROCESSING
        }
}
