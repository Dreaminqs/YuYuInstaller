package com.yuyudev.yuyuinstaller.download

import android.content.ContentValues
import android.content.Context
import android.net.Uri
import android.os.Environment
import android.provider.DocumentsContract
import android.provider.MediaStore
import androidx.documentfile.provider.DocumentFile
import java.io.File
import java.io.IOException

object MediaStoreSaver {

    data class SavedResult(
        val uri: Uri,
        val displayName: String,
        val mimeType: String,
        val sizeBytes: Long
    )

    fun sanitizeFileName(raw: String, fallback: String = "YuYu_Media"): String {
        val cleaned = raw
            .replace(Regex("[\\\\/:*?\"<>|\\r\\n\\t]+"), " ")
            .replace(Regex("\\s+"), " ")
            .trim()
            .trimEnd('.')
        if (cleaned.isBlank()) return fallback
        return if (cleaned.length > 110) cleaned.substring(0, 110).trim() else cleaned
    }

    fun formatTreeUriDisplay(uriString: String?): String {
        if (uriString.isNullOrBlank()) return ""
        return runCatching {
            val uri = Uri.parse(uriString)
            val docId = DocumentsContract.getTreeDocumentId(uri)
            val decoded = Uri.decode(docId)
            when {
                decoded.startsWith("primary:") -> decoded.removePrefix("primary:").ifBlank { "Dahili Depolama" }
                else -> decoded.replace(':', '/')
            }
        }.getOrDefault(uriString)
    }

    fun saveFile(
        context: Context,
        sourceFile: File,
        desiredBaseName: String,
        isAudio: Boolean,
        customTreeUriString: String?
    ): SavedResult {
        if (!customTreeUriString.isNullOrBlank()) {
            val customRes = runCatching {
                saveToSafFolder(context, sourceFile, desiredBaseName, isAudio, Uri.parse(customTreeUriString))
            }.getOrNull()
            if (customRes != null) return customRes
        }
        return saveFileToPublicMedia(context, sourceFile, desiredBaseName, isAudio)
    }

    private fun saveToSafFolder(
        context: Context,
        sourceFile: File,
        desiredBaseName: String,
        isAudio: Boolean,
        treeUri: Uri
    ): SavedResult {
        val ext = sourceFile.extension.lowercase().ifBlank { if (isAudio) "mp3" else "mp4" }
        val safeBase = sanitizeFileName(desiredBaseName)
        val mimeType = mimeTypeForExtension(ext, isAudio)

        val dir = DocumentFile.fromTreeUri(context, treeUri)
            ?: throw IOException("Seçilen klasöre erişilemedi")
        if (!dir.canWrite()) {
            throw IOException("Seçilen klasöre yazma izni yok")
        }

        // Avoid overwriting existing files with the exact same name
        var candidateName = "$safeBase.$ext"
        var index = 1
        while (dir.findFile(candidateName) != null && index < 100) {
            candidateName = "$safeBase ($index).$ext"
            index++
        }

        val target = dir.createFile(mimeType, candidateName.removeSuffix(".$ext"))
            ?: throw IOException("Hedef dosya oluşturulamadı")

        context.contentResolver.openOutputStream(target.uri)?.use { out ->
            sourceFile.inputStream().use { input ->
                input.copyTo(out, bufferSize = 64 * 1024)
            }
        } ?: throw IOException("Çıktı akışı açılamadı")

        return SavedResult(
            uri = target.uri,
            displayName = target.name ?: candidateName,
            mimeType = mimeType,
            sizeBytes = sourceFile.length()
        )
    }

    fun saveFileToPublicMedia(
        context: Context,
        sourceFile: File,
        desiredBaseName: String,
        isAudio: Boolean
    ): SavedResult {
        val ext = sourceFile.extension.lowercase().ifBlank { if (isAudio) "mp3" else "mp4" }
        val safeBase = sanitizeFileName(desiredBaseName)
        val displayName = "$safeBase.$ext"
        val mimeType = mimeTypeForExtension(ext, isAudio)

        val (collectionUri, relativePath) = when {
            isAudio || ext in setOf("mp3", "m4a", "opus", "ogg", "wav", "flac", "aac") ->
                MediaStore.Audio.Media.EXTERNAL_CONTENT_URI to "${Environment.DIRECTORY_MUSIC}/YuYuInstaller"
            ext in setOf("mp4", "mkv", "webm", "mov", "m4v", "3gp") ->
                MediaStore.Video.Media.EXTERNAL_CONTENT_URI to "${Environment.DIRECTORY_MOVIES}/YuYuInstaller"
            else ->
                MediaStore.Downloads.EXTERNAL_CONTENT_URI to "${Environment.DIRECTORY_DOWNLOADS}/YuYuInstaller"
        }

        val resolver = context.contentResolver
        val values = ContentValues().apply {
            put(MediaStore.MediaColumns.DISPLAY_NAME, displayName)
            put(MediaStore.MediaColumns.MIME_TYPE, mimeType)
            put(MediaStore.MediaColumns.RELATIVE_PATH, relativePath)
            put(MediaStore.MediaColumns.IS_PENDING, 1)
        }

        val uri = resolver.insert(collectionUri, values)
            ?: throw IOException("MediaStore kaydı oluşturulamadı ($displayName)")

        try {
            resolver.openOutputStream(uri)?.use { out ->
                sourceFile.inputStream().use { input ->
                    input.copyTo(out, bufferSize = 64 * 1024)
                }
            } ?: throw IOException("Çıktı akışı açılamadı")

            val doneValues = ContentValues().apply {
                put(MediaStore.MediaColumns.IS_PENDING, 0)
            }
            resolver.update(uri, doneValues, null, null)
        } catch (e: Exception) {
            runCatching { resolver.delete(uri, null, null) }
            throw e
        }

        return SavedResult(
            uri = uri,
            displayName = displayName,
            mimeType = mimeType,
            sizeBytes = sourceFile.length()
        )
    }

    private fun mimeTypeForExtension(ext: String, isAudio: Boolean): String = when (ext) {
        "mp4", "m4v" -> "video/mp4"
        "webm" -> if (isAudio) "audio/webm" else "video/webm"
        "mkv" -> "video/x-matroska"
        "mov" -> "video/quicktime"
        "mp3" -> "audio/mpeg"
        "m4a", "aac" -> "audio/mp4"
        "opus", "ogg" -> "audio/ogg"
        "flac" -> "audio/flac"
        "wav" -> "audio/wav"
        else -> if (isAudio) "audio/*" else "video/*"
    }
}
