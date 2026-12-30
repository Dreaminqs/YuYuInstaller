package com.yuyudev.yuyuinstaller.download

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Build
import android.os.IBinder
import android.util.Log
import androidx.core.app.NotificationCompat
import com.yausername.youtubedl_android.YoutubeDL
import com.yausername.youtubedl_android.YoutubeDLRequest
import com.yuyudev.yuyuinstaller.MainActivity
import com.yuyudev.yuyuinstaller.R
import com.yuyudev.yuyuinstaller.model.DownloadQuality
import com.yuyudev.yuyuinstaller.model.DownloadStatus
import com.yuyudev.yuyuinstaller.model.DownloadTask
import com.yuyudev.yuyuinstaller.proxy.WarpProxyManager
import com.yuyudev.yuyuinstaller.resolver.AnimeResolver
import com.yuyudev.yuyuinstaller.state.DownloadRepository
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import java.io.File

class DownloadService : Service() {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private var workerJob: Job? = null
    @Volatile
    private var activeTaskId: String? = null
    @Volatile
    private var lastNotifUpdateMs: Long = 0L

    private val largeLogoBitmap: Bitmap? by lazy {
        runCatching { BitmapFactory.decodeResource(resources, R.drawable.yuyu_logo) }.getOrNull()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        ensureChannels()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_CANCEL -> {
                val id = intent.getStringExtra(EXTRA_TASK_ID)
                if (!id.isNullOrBlank()) {
                    DownloadRepository.markCanceled(id)
                    if (activeTaskId == id) {
                        runCatching { YoutubeDL.getInstance().destroyProcessById(id) }
                    }
                }
                return START_NOT_STICKY
            }
        }

        val initialNotif = buildProgressNotification(
            title = "YuYuInstaller",
            detail = if (isEn()) "Preparing download queue..." else "İndirme kuyruğu hazırlanıyor...",
            progressPct = -1,
            taskId = null
        )
        startForegroundCompat(NOTIF_ONGOING_ID, initialNotif)

        if (workerJob == null || workerJob?.isActive != true) {
            workerJob = scope.launch { processQueueLoop() }
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        activeTaskId?.let { id ->
            runCatching { YoutubeDL.getInstance().destroyProcessById(id) }
        }
        scope.cancel()
        super.onDestroy()
    }

    private suspend fun processQueueLoop() {
        try {
            DownloadRepository.awaitEngineReady()
            while (true) {
                val next = DownloadRepository.nextQueuedTask() ?: break
                executeTask(next)
            }
        } catch (e: Exception) {
            Log.e(TAG, "Queue loop error", e)
        } finally {
            activeTaskId = null
            stopForeground(STOP_FOREGROUND_REMOVE)
            stopSelf()
        }
    }

    private fun executeTask(task: DownloadTask) {
        activeTaskId = task.id
        val workDir = File(cacheDir, "yuyu_work/${task.id}").apply {
            if (exists()) deleteRecursively()
            mkdirs()
        }

        DownloadRepository.updateTask(task.id) {
            it.copy(
                status = DownloadStatus.DOWNLOADING,
                progress = 0f,
                statusDetail = if (isEn()) "Connecting..." else "Bağlanıyor...",
                errorMessage = null
            )
        }
        notifyProgress(task.title, if (isEn()) "Starting..." else "Başlatılıyor...", -1, task.id, force = true)

        try {
            var effectiveUrl = task.url
            var effectiveReferer = task.referer

            if (task.needsEpisodeResolve) {
                DownloadRepository.updateTask(task.id) {
                    it.copy(
                        status = DownloadStatus.DOWNLOADING,
                        statusDetail = if (isEn()) "Resolving episode stream..." else "Bölüm akışı çözülüyor..."
                    )
                }
                notifyProgress(
                    task.title,
                    if (isEn()) "Resolving episode..." else "Bölüm çözülüyor...",
                    -1,
                    task.id,
                    force = true
                )
                val resolved = AnimeResolver.resolveEpisodeStream(task.url, task.quality, isEn())
                effectiveUrl = resolved.streamUrl
                effectiveReferer = resolved.referer ?: effectiveReferer
            }

            fun runYtDlp(targetUrl: String, referer: String?) {
                val req = buildRequest(targetUrl, task.quality, referer, workDir)
                YoutubeDL.getInstance().execute(req, task.id) { progress, etaInSeconds, line ->
                    val cleanLine = line.trim()
                    val isProcessing = cleanLine.contains("[Merger]") ||
                        cleanLine.contains("[ExtractAudio]") ||
                        cleanLine.contains("[Fixup") ||
                        cleanLine.contains("Deleting original file")

                    val pctFloat = if (progress >= 0f) (progress / 100f).coerceIn(0f, 1f) else -1f
                    val detail = when {
                        isProcessing -> if (isEn()) "Converting / Merging..." else "Dönüştürülüyor / Birleştiriliyor..."
                        etaInSeconds > 0 -> {
                            val pctInt = (pctFloat * 100f).toInt().coerceIn(0, 100)
                            "$pctInt% · ${formatEta(etaInSeconds)}"
                        }
                        pctFloat >= 0f -> "${(pctFloat * 100f).toInt().coerceIn(0, 100)}%"
                        else -> if (isEn()) "Downloading..." else "İndiriliyor..."
                    }

                    DownloadRepository.updateTask(task.id) { current ->
                        if (current.status == DownloadStatus.CANCELED) current
                        else current.copy(
                            status = if (isProcessing) DownloadStatus.PROCESSING else DownloadStatus.DOWNLOADING,
                            progress = if (pctFloat >= 0f) pctFloat else current.progress,
                            etaSeconds = etaInSeconds,
                            statusDetail = detail
                        )
                    }

                    val notifPct = if (isProcessing || pctFloat < 0f) -1 else (pctFloat * 100f).toInt().coerceIn(0, 100)
                    notifyProgress(task.title, detail, notifPct, task.id, force = isProcessing)
                }
            }

            try {
                runYtDlp(effectiveUrl, effectiveReferer)
            } catch (primaryErr: Exception) {
                val canceled = DownloadRepository.getTask(task.id)?.status == DownloadStatus.CANCELED
                val fb = task.fallbackUrl
                if (!canceled && !fb.isNullOrBlank()) {
                    Log.w(TAG, "Primary source failed (${primaryErr.message}), retrying fallback: $fb")
                    workDir.listFiles()?.forEach { it.deleteRecursively() }
                    DownloadRepository.updateTask(task.id) {
                        it.copy(
                            status = DownloadStatus.DOWNLOADING,
                            progress = 0f,
                            statusDetail = if (isEn()) "Trying SoundCloud / mirror fallback..." else "Yedek kaynak deneniyor..."
                        )
                    }
                    runYtDlp(fb, effectiveReferer)
                } else {
                    throw primaryErr
                }
            }

            // Check if user canceled during execution
            if (DownloadRepository.getTask(task.id)?.status == DownloadStatus.CANCELED) {
                workDir.deleteRecursively()
                return
            }

            val outputFile = findDownloadedFile(workDir)
                ?: throw IllegalStateException(
                    if (isEn()) "Output file not found after download." else "İndirme sonrası çıktı dosyası bulunamadı."
                )

            DownloadRepository.updateTask(task.id) {
                it.copy(
                    status = DownloadStatus.PROCESSING,
                    progress = 1f,
                    statusDetail = if (isEn()) "Saving to gallery..." else "Galeriye kaydediliyor..."
                )
            }
            notifyProgress(
                task.title,
                if (isEn()) "Saving to device..." else "Cihaza kaydediliyor...",
                -1,
                task.id,
                force = true
            )

            val desiredName = task.fileName.ifBlank { task.title }
            val saved = MediaStoreSaver.saveFile(
                context = this,
                sourceFile = outputFile,
                desiredBaseName = desiredName,
                isAudio = task.quality.isAudio,
                customTreeUriString = DownloadRepository.state.value.customFolderUri
            )

            DownloadRepository.updateTask(task.id) {
                it.copy(
                    status = DownloadStatus.COMPLETED,
                    progress = 1f,
                    fileName = saved.displayName,
                    outputUriString = saved.uri.toString(),
                    mimeType = saved.mimeType,
                    fileSizeBytes = saved.sizeBytes,
                    statusDetail = if (isEn()) "Saved" else "Kaydedildi",
                    errorMessage = null
                )
            }
            notifyCompleted(saved.displayName, saved.uri, saved.mimeType)
        } catch (e: Exception) {
            val current = DownloadRepository.getTask(task.id)
            if (current?.status != DownloadStatus.CANCELED) {
                val msg = simplifyError(e.message)
                Log.e(TAG, "Task ${task.id} failed: $msg", e)
                DownloadRepository.updateTask(task.id) {
                    it.copy(
                        status = DownloadStatus.FAILED,
                        statusDetail = if (isEn()) "Failed" else "Başarısız",
                        errorMessage = msg
                    )
                }
            }
        } finally {
            workDir.deleteRecursively()
            activeTaskId = null
        }
    }

    private fun buildRequest(
        targetUrl: String,
        quality: DownloadQuality,
        referer: String?,
        workDir: File
    ): YoutubeDLRequest {
        val req = YoutubeDLRequest(targetUrl)
        req.addOption("--no-mtime")
        req.addOption("--no-playlist")
        req.addOption("--newline")
        DownloadRepository.activeCookieFilePath()?.let { cookiePath ->
            req.addOption("--cookies", cookiePath)
        }
        WarpProxyManager.activeProxyUrl()?.let { proxyUrl ->
            req.addOption("--proxy", proxyUrl)
        }
        if (!referer.isNullOrBlank()) {
            req.addOption("--referer", referer)
        }
        req.addOption("-o", "${workDir.absolutePath}/output.%(ext)s")

        when (quality) {
            DownloadQuality.AUDIO_MP3 -> {
                req.addOption("-f", "bestaudio/best")
                req.addOption("-x")
                req.addOption("--audio-format", "mp3")
                req.addOption("--audio-quality", "320K")
            }
            DownloadQuality.AUDIO_M4A -> {
                req.addOption("-f", "bestaudio[ext=m4a]/bestaudio/best")
                req.addOption("-x")
                req.addOption("--audio-format", "m4a")
                req.addOption("--audio-quality", "0")
            }
            else -> {
                val h = quality.maxHeight
                req.addOption(
                    "-f",
                    "bestvideo[height<=$h][ext=mp4]+bestaudio[ext=m4a]/bestvideo[height<=$h]+bestaudio/best[height<=$h]/best"
                )
                req.addOption("--merge-output-format", "mp4")
            }
        }
        return req
    }

    private fun findDownloadedFile(workDir: File): File? {
        val files = workDir.listFiles()
            ?.filter { it.isFile && !it.name.endsWith(".part") && !it.name.endsWith(".ytdl") && !it.name.endsWith(".temp") }
            ?.sortedByDescending { it.length() }
            .orEmpty()
        return files.firstOrNull()
    }

    private fun simplifyError(raw: String?): String {
        if (raw.isNullOrBlank()) return if (isEn()) "Download failed" else "İndirme başarısız"
        val lines = raw.lines().map { it.trim() }.filter { it.isNotEmpty() }
        val errLine = lines.lastOrNull { it.startsWith("ERROR:", ignoreCase = true) }
            ?: lines.lastOrNull()
            ?: raw
        return errLine.removePrefix("ERROR:").trim().take(180)
    }

    private fun isEn(): Boolean = DownloadRepository.state.value.language == "en"

    private fun formatEta(seconds: Long): String {
        val m = seconds / 60
        val s = seconds % 60
        return if (m > 0) "${m}dk ${s}sn" else "${s}sn"
    }

    private fun ensureChannels() {
        val nm = getSystemService(NotificationManager::class.java) ?: return
        val ongoing = NotificationChannel(
            CHANNEL_ONGOING,
            "İndirme İlerlemesi",
            NotificationManager.IMPORTANCE_LOW
        ).apply {
            setShowBadge(false)
        }
        val done = NotificationChannel(
            CHANNEL_DONE,
            "Tamamlanan İndirmeler",
            NotificationManager.IMPORTANCE_DEFAULT
        )
        nm.createNotificationChannel(ongoing)
        nm.createNotificationChannel(done)
    }

    private fun startForegroundCompat(id: Int, notification: Notification) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(id, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
        } else {
            startForeground(id, notification)
        }
    }

    private fun notifyProgress(title: String, detail: String, pct: Int, taskId: String, force: Boolean) {
        val now = System.currentTimeMillis()
        if (!force && now - lastNotifUpdateMs < 450L) return
        lastNotifUpdateMs = now
        val nm = getSystemService(NotificationManager::class.java) ?: return
        nm.notify(NOTIF_ONGOING_ID, buildProgressNotification(title, detail, pct, taskId))
    }

    private fun buildProgressNotification(
        title: String,
        detail: String,
        progressPct: Int,
        taskId: String?
    ): Notification {
        val openIntent = Intent(this, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }
        val openPending = PendingIntent.getActivity(
            this, 0, openIntent, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val builder = NotificationCompat.Builder(this, CHANNEL_ONGOING)
            .setSmallIcon(R.drawable.ic_download_notif)
            .setContentTitle(title.take(64))
            .setContentText(detail)
            .setContentIntent(openPending)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .apply {
                largeLogoBitmap?.let { setLargeIcon(it) }
                if (progressPct in 0..100) {
                    setProgress(100, progressPct, false)
                } else {
                    setProgress(100, 0, true)
                }
                if (!taskId.isNullOrBlank()) {
                    val cancelIntent = Intent(this@DownloadService, DownloadService::class.java).apply {
                        action = ACTION_CANCEL
                        putExtra(EXTRA_TASK_ID, taskId)
                    }
                    val cancelPending = PendingIntent.getService(
                        this@DownloadService,
                        taskId.hashCode(),
                        cancelIntent,
                        PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
                    )
                    addAction(0, if (isEn()) "Cancel" else "İptal", cancelPending)
                }
            }
        return builder.build()
    }

    private fun notifyCompleted(fileName: String, uri: Uri, mimeType: String) {
        val nm = getSystemService(NotificationManager::class.java) ?: return
        val viewIntent = Intent(Intent.ACTION_VIEW).apply {
            setDataAndType(uri, mimeType)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_ACTIVITY_NEW_TASK)
        }
        val pending = PendingIntent.getActivity(
            this,
            fileName.hashCode(),
            viewIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val notif = NotificationCompat.Builder(this, CHANNEL_DONE)
            .setSmallIcon(R.drawable.ic_download_notif)
            .setContentTitle(if (isEn()) "Download complete" else "İndirme tamamlandı")
            .setContentText(fileName)
            .setAutoCancel(true)
            .setContentIntent(pending)
            .apply { largeLogoBitmap?.let { setLargeIcon(it) } }
            .build()
        nm.notify((System.currentTimeMillis() % 100000).toInt() + 2000, notif)
    }

    companion object {
        private const val TAG = "YuYuDownloadSvc"
        private const val CHANNEL_ONGOING = "yuyu_downloads"
        private const val CHANNEL_DONE = "yuyu_done"
        private const val NOTIF_ONGOING_ID = 1042

        const val ACTION_START = "com.yuyudev.yuyuinstaller.START"
        const val ACTION_CANCEL = "com.yuyudev.yuyuinstaller.CANCEL"
        const val EXTRA_TASK_ID = "task_id"

        fun start(context: Context) {
            val intent = Intent(context, DownloadService::class.java).apply {
                action = ACTION_START
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                context.startForegroundService(intent)
            } else {
                context.startService(intent)
            }
        }

        fun cancelTask(context: Context, taskId: String) {
            val intent = Intent(context, DownloadService::class.java).apply {
                action = ACTION_CANCEL
                putExtra(EXTRA_TASK_ID, taskId)
            }
            context.startService(intent)
        }
    }
}
