package com.yuyudev.yuyuinstaller.resolver

import com.yuyudev.yuyuinstaller.download.MediaStoreSaver
import com.yuyudev.yuyuinstaller.model.AnalyzedMedia
import com.yuyudev.yuyuinstaller.model.BatchMediaItem
import com.yuyudev.yuyuinstaller.model.DownloadQuality
import com.yuyudev.yuyuinstaller.proxy.WarpProxyManager
import okhttp3.Request
import org.json.JSONObject

object SpotifyResolver {

    private const val UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"

    fun matches(url: String): Boolean {
        val l = url.lowercase()
        return l.contains("open.spotify.com/") || l.contains("spotify.link/") || l.contains("spoti.fi/")
    }

    fun resolve(rawUrl: String, isEn: Boolean): AnalyzedMedia {
        val client = WarpProxyManager.buildHttpClient(15)
        var target = rawUrl

        // Unwrap short links (spotify.link / spoti.fi)
        if (rawUrl.contains("spotify.link", true) || rawUrl.contains("spoti.fi", true)) {
            val req = Request.Builder().url(rawUrl).header("User-Agent", UA).get().build()
            client.newCall(req).execute().use { resp ->
                target = resp.request.url.toString()
            }
        }

        val playlistMatch = Regex("playlist/([A-Za-z0-9]+)").find(target)
        val albumMatch = Regex("album/([A-Za-z0-9]+)").find(target)
        val trackMatch = Regex("track/([A-Za-z0-9]+)").find(target)

        val embedUrl = when {
            playlistMatch != null -> "https://open.spotify.com/embed/playlist/${playlistMatch.groupValues[1]}"
            albumMatch != null -> "https://open.spotify.com/embed/album/${albumMatch.groupValues[1]}"
            trackMatch != null -> "https://open.spotify.com/embed/track/${trackMatch.groupValues[1]}"
            else -> target
        }

        val html = client.newCall(
            Request.Builder()
                .url(embedUrl)
                .header("User-Agent", UA)
                .header("Accept-Language", "en-US,en;q=0.9")
                .get()
                .build()
        ).execute().use { resp ->
            if (!resp.isSuccessful) {
                throw IllegalStateException(
                    if (isEn) "Spotify link could not be loaded (HTTP ${resp.code}). Make sure it is public."
                    else "Spotify bağlantısı açılamadı (HTTP ${resp.code}). Herkese açık olduğundan emin ol."
                )
            }
            resp.body?.string().orEmpty()
        }

        val nextDataMatch = Regex("<script\\s+id=[\"']__NEXT_DATA__[\"'][^>]*>(.*?)</script>", RegexOption.DOT_MATCHES_ALL)
            .find(html)

        if (nextDataMatch != null) {
            val root = runCatching { JSONObject(nextDataMatch.groupValues[1]) }.getOrNull()
            val entity = root
                ?.optJSONObject("props")
                ?.optJSONObject("pageProps")
                ?.optJSONObject("state")
                ?.optJSONObject("data")
                ?.optJSONObject("entity")

            if (entity != null) {
                val trackList = entity.optJSONArray("trackList")
                if (trackList != null && trackList.length() > 0) {
                    return parsePlaylistOrAlbum(entity, target)
                }

                // Single track inside __NEXT_DATA__
                val name = entity.optString("name", "").replace('\u00A0', ' ').trim()
                val artistsArr = entity.optJSONArray("artists")
                val artistNames = buildList {
                    if (artistsArr != null) {
                        for (i in 0 until artistsArr.length()) {
                            val n = artistsArr.optJSONObject(i)?.optString("name", "")?.trim().orEmpty()
                            if (n.isNotEmpty()) add(n)
                        }
                    }
                }
                val artist = artistNames.joinToString(", ")
                val primaryArtist = artistNames.firstOrNull().orEmpty()
                val cover = extractCover(entity)
                val durMs = entity.optLong("duration", 0L)
                val durSec = if (durMs > 1000) (durMs / 1000L).toInt() else 0

                if (name.isNotEmpty()) {
                    val display = if (artist.isNotEmpty()) "$artist - $name" else name
                    val q = if (primaryArtist.isNotEmpty()) "$primaryArtist $name" else name
                    return AnalyzedMedia(
                        url = "ytsearch1:$q",
                        fallbackUrl = "scsearch1:$q",
                        title = display,
                        uploader = artist.ifBlank { "Spotify" },
                        durationSeconds = durSec,
                        thumbnailUrl = cover,
                        platform = "Spotify",
                        availableQualities = listOf(DownloadQuality.AUDIO_MP3, DownloadQuality.AUDIO_M4A),
                        suggestedFileName = MediaStoreSaver.sanitizeFileName(display)
                    )
                }
            }
        }

        // Regex fallback for single track pages
        val title = Regex("\"name\"\\s*:\\s*\"([^\"]+)\"").find(html)?.groupValues?.get(1)?.trim()
            ?: Regex("property=[\"']og:title[\"']\\s+content=[\"']([^\"']+)[\"']", RegexOption.IGNORE_CASE)
                .find(html)?.groupValues?.get(1)?.trim()
            ?: throw IllegalStateException(
                if (isEn) "Could not read Spotify track info." else "Spotify parça bilgisi okunamadı."
            )

        val artist = Regex("\"artists\"\\s*:\\s*\\[\\s*\\{\\s*\"name\"\\s*:\\s*\"([^\"]+)\"")
            .find(html)?.groupValues?.get(1)?.trim().orEmpty()
        val thumb = Regex("\"coverArt\"\\s*:\\s*\\{[^}]*\"url\"\\s*:\\s*\"([^\"]+)\"")
            .find(html)?.groupValues?.get(1)?.trim()
            ?: Regex("property=[\"']og:image[\"']\\s+content=[\"']([^\"']+)[\"']", RegexOption.IGNORE_CASE)
                .find(html)?.groupValues?.get(1)?.trim()

        val display = if (artist.isNotEmpty()) "$artist - $title" else title
        val q = if (artist.isNotEmpty()) "$artist $title" else title

        return AnalyzedMedia(
            url = "ytsearch1:$q",
            fallbackUrl = "scsearch1:$q",
            title = display,
            uploader = artist.ifBlank { "Spotify" },
            durationSeconds = 0,
            thumbnailUrl = thumb,
            platform = "Spotify",
            availableQualities = listOf(DownloadQuality.AUDIO_MP3, DownloadQuality.AUDIO_M4A),
            suggestedFileName = MediaStoreSaver.sanitizeFileName(display)
        )
    }

    private fun parsePlaylistOrAlbum(entity: JSONObject, sourceUrl: String): AnalyzedMedia {
        val entityType = entity.optString("type", "playlist").lowercase()
        val listName = entity.optString("name", "").replace('\u00A0', ' ').trim().ifBlank { "Spotify Playlist" }
        val creator = entity.optString("subtitle", "").replace('\u00A0', ' ').trim()
        val cover = extractCover(entity)
        val trackList = entity.optJSONArray("trackList")

        val items = mutableListOf<BatchMediaItem>()
        if (trackList != null) {
            for (i in 0 until trackList.length()) {
                val trk = trackList.optJSONObject(i) ?: continue
                val tTitle = trk.optString("title", "").replace('\u00A0', ' ').trim()
                val tArtist = trk.optString("subtitle", "").replace('\u00A0', ' ').trim()
                if (tTitle.isEmpty()) continue
                val idx = items.size + 1
                val display = if (tArtist.isEmpty()) tTitle else "$tArtist - $tTitle"
                val primaryArtist = tArtist.substringBefore(',').trim()
                val q = if (primaryArtist.isEmpty()) tTitle else "$primaryArtist $tTitle"
                items.add(
                    BatchMediaItem(
                        id = "sp_$idx",
                        label = "$idx. $display",
                        title = display,
                        url = "ytsearch1:$q",
                        fallbackUrl = "scsearch1:$q"
                    )
                )
            }
        }

        if (items.isEmpty()) {
            throw IllegalStateException("Spotify listesinde indirilebilir parça bulunamadı.")
        }

        val first = items.first()
        return AnalyzedMedia(
            url = first.url,
            fallbackUrl = first.fallbackUrl,
            title = listName,
            uploader = creator.ifBlank { if (entityType == "album") "Spotify Album" else "Spotify Playlist" },
            durationSeconds = 0,
            thumbnailUrl = cover,
            platform = if (entityType == "album") "Spotify Album" else "Spotify Playlist",
            availableQualities = listOf(DownloadQuality.AUDIO_MP3, DownloadQuality.AUDIO_M4A),
            suggestedFileName = MediaStoreSaver.sanitizeFileName(listName),
            batchItems = items,
            batchLabelTr = "PARÇALAR (${items.size})",
            batchLabelEn = "TRACKS (${items.size})"
        )
    }

    private fun extractCover(entity: JSONObject): String? {
        val sources = entity.optJSONObject("coverArt")?.optJSONArray("sources")
        if (sources != null && sources.length() > 0) {
            val u = sources.optJSONObject(0)?.optString("url", "")?.trim().orEmpty()
            if (u.isNotEmpty()) return u
        }
        val vis = entity.optJSONObject("visualIdentity")?.optJSONArray("image")
        if (vis != null && vis.length() > 0) {
            val u = vis.optJSONObject(0)?.optString("url", "")?.trim().orEmpty()
            if (u.isNotEmpty()) return u
        }
        return null
    }
}
