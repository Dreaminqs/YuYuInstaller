package com.yuyudev.yuyuinstaller.resolver

import com.yuyudev.yuyuinstaller.download.MediaStoreSaver
import com.yuyudev.yuyuinstaller.model.AnalyzedMedia
import com.yuyudev.yuyuinstaller.model.BatchMediaItem
import com.yuyudev.yuyuinstaller.model.DownloadQuality
import com.yuyudev.yuyuinstaller.proxy.WarpProxyManager
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONArray
import org.json.JSONObject

object AnimeResolver {

    private const val UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"

    data class ResolvedStream(
        val streamUrl: String,
        val referer: String?,
        val title: String? = null
    )

    fun matches(url: String): Boolean {
        val l = url.lowercase()
        return l.contains("animecix.") || l.contains("turkanime.") || l.contains("tranimeizle.")
    }

    fun resolve(url: String, isEn: Boolean): AnalyzedMedia {
        val l = url.lowercase()
        return when {
            l.contains("animecix.") -> resolveAnimecix(url, isEn)
            l.contains("turkanime.") -> resolveTurkanime(url, isEn)
            l.contains("tranimeizle.") -> resolveTranimeizle(url, isEn)
            else -> throw IllegalArgumentException("Unsupported anime host")
        }
    }

    fun resolveEpisodeStream(episodeUrl: String, quality: DownloadQuality, isEn: Boolean): ResolvedStream {
        val media = resolve(episodeUrl, isEn)
        val pickedUrl = pickDirectHeightUrl(media.directHeightUrls, quality) ?: media.url
        return ResolvedStream(
            streamUrl = pickedUrl,
            referer = media.referer,
            title = media.title
        )
    }

    fun pickDirectHeightUrl(heightUrls: Map<Int, String>, quality: DownloadQuality): String? {
        if (heightUrls.isEmpty() || quality.isAudio) return null
        val sorted = heightUrls.entries.sortedByDescending { it.key }
        return sorted.firstOrNull { it.key <= quality.maxHeight }?.value ?: sorted.lastOrNull()?.value
    }

    // =========================================================================
    // 1. ANIMECIX (animecix.tv / .com / .net -> tau-video.xyz)
    // =========================================================================
    private fun resolveAnimecix(url: String, isEn: Boolean): AnalyzedMedia {
        val client = WarpProxyManager.buildHttpClient(18)
        val titleId = Regex("animecix\\.(?:tv|com|net)/titles/(\\d+)", RegexOption.IGNORE_CASE)
            .find(url)?.groupValues?.get(1)?.toIntOrNull()
            ?: throw IllegalStateException(
                if (isEn) "AnimeciX: Please paste a series or episode link (/titles/...)."
                else "AnimeciX: Lütfen bir anime veya bölüm bağlantısı (/titles/...) girin."
            )

        val seasonNum = Regex("/season/(\\d+)", RegexOption.IGNORE_CASE).find(url)?.groupValues?.get(1)?.toIntOrNull() ?: 0
        val episodeNum = Regex("/episode/(\\d+)", RegexOption.IGNORE_CASE).find(url)?.groupValues?.get(1)?.toIntOrNull() ?: 0
        val targetSeason = if (seasonNum > 0) seasonNum else 1
        val targetEp = if (episodeNum > 0) episodeNum else 1
        val isEpisodeSpecific = (seasonNum > 0 || episodeNum > 0)

        var animeTitle = "Anime"
        var episodeName = ""
        var poster = ""
        var directTauId = ""
        val batchItems = mutableListOf<BatchMediaItem>()

        val epApiResp = httpGet(client, "https://animecix.tv/secure/batch-download/$titleId/episodes", referer = url)
        if (epApiResp != null) {
            val root = runCatching { JSONObject(epApiResp) }.getOrNull()
            val titleObj = root?.optJSONObject("title")
            titleObj?.optString("name", "")?.trim()?.takeIf { it.isNotEmpty() }?.let { animeTitle = it }
            titleObj?.optString("poster", "")?.trim()?.takeIf { it.isNotEmpty() }?.let { poster = it }

            val seasons = root?.optJSONArray("seasons")
            if (seasons != null) {
                data class AcxEp(val s: Int, val e: Int, val name: String)
                val allEps = mutableListOf<AcxEp>()
                var maxSeason = 1
                for (i in 0 until seasons.length()) {
                    val sObj = seasons.optJSONObject(i) ?: continue
                    val sNum = sObj.optInt("number", 1)
                    if (sNum > maxSeason) maxSeason = sNum
                    val eps = sObj.optJSONArray("episodes") ?: continue
                    for (j in 0 until eps.length()) {
                        val eObj = eps.optJSONObject(j) ?: continue
                        val eNum = eObj.optInt("episode", 0)
                        val eName = eObj.optString("name", "").trim()
                        if (eNum > 0) allEps.add(AcxEp(sNum, eNum, eName))
                        if (sNum == targetSeason && eNum == targetEp) {
                            episodeName = eName
                            eObj.optString("poster", "").trim().takeIf { it.isNotEmpty() }?.let { poster = it }
                            Regex("tau-video/(?:poster|thb)/([a-f0-9]{24})", RegexOption.IGNORE_CASE)
                                .find(poster)?.groupValues?.get(1)?.let { directTauId = it }
                        }
                    }
                }
                allEps.sortWith(compareBy<AcxEp> { it.s }.thenBy { it.e })
                val seen = HashSet<String>()
                for (ae in allEps) {
                    val key = "${ae.s}_${ae.e}"
                    if (!seen.add(key)) continue
                    val formatted = buildString {
                        append(animeTitle)
                        append(" - S%02dE%02d".format(ae.s, ae.e))
                        if (ae.name.isNotEmpty()) append(" - ${ae.name}")
                    }
                    val label = if (maxSeason > 1) "S${ae.s} B${ae.e}" else "${ae.e}. Bölüm"
                    batchItems.add(
                        BatchMediaItem(
                            id = "acx_$key",
                            label = if (ae.name.isNotEmpty()) "$label · ${ae.name}" else label,
                            title = formatted,
                            url = "https://animecix.tv/titles/$titleId/season/${ae.s}/episode/${ae.e}",
                            referer = "https://tau-video.xyz/",
                            needsEpisodeResolve = true
                        )
                    )
                }
            }
        }

        // Collect candidate embed URLs
        val tauIds = mutableListOf<String>()
        if (directTauId.isNotEmpty()) tauIds.add(directTauId)
        val fallbackEmbeds = mutableListOf<String>()

        fun extractCandidates(arr: JSONArray?, filterEpisode: Boolean) {
            if (arr == null) return
            for (i in 0 until arr.length()) {
                val obj = arr.optJSONObject(i) ?: continue
                if (obj.optString("category", "").equals("trailer", ignoreCase = true)) continue
                if (filterEpisode && isEpisodeSpecific) {
                    if (obj.optInt("season_num", -1) != targetSeason || obj.optInt("episode_num", -1) != targetEp) continue
                }
                val emb = obj.optString("url", "").trim()
                if (emb.isEmpty()) continue
                val m = Regex("tau-video\\.xyz/embed/([a-f0-9]{24})", RegexOption.IGNORE_CASE).find(emb)
                if (m != null) {
                    val tid = m.groupValues[1]
                    if (tid !in tauIds) tauIds.add(tid)
                } else if (
                    emb.contains("ok.ru") || emb.contains("sibnet.ru") || emb.contains("vidmoly.") ||
                    emb.contains("dailymotion.com") || emb.contains("mp4upload") || emb.contains("dood")
                ) {
                    if (emb !in fallbackEmbeds) fallbackEmbeds.add(emb)
                }
            }
        }

        // Step 2: secure/episode-videos
        val evBody = httpGet(
            client,
            "https://animecix.tv/secure/episode-videos?titleId=$titleId&season=$targetSeason&episode=$targetEp",
            referer = url
        )
        if (evBody != null) {
            val trimmed = evBody.trim()
            if (trimmed.startsWith("[")) {
                extractCandidates(runCatching { JSONArray(trimmed) }.getOrNull(), false)
            } else {
                val obj = runCatching { JSONObject(trimmed) }.getOrNull()
                extractCandidates(obj?.optJSONArray("data") ?: obj?.optJSONArray("videos"), false)
            }
        }

        // Step 3: secure/videos?page=...
        if (tauIds.isEmpty() && fallbackEmbeds.isEmpty()) {
            var page = 1
            var lastPage = 1
            while (page <= lastPage && page <= 6 && tauIds.isEmpty()) {
                val vBody = httpGet(
                    client,
                    "https://animecix.tv/secure/videos?titleId=$titleId&page=$page&perPage=200",
                    referer = url
                ) ?: break
                val vObj = runCatching { JSONObject(vBody) }.getOrNull() ?: break
                val pag = vObj.optJSONObject("pagination")
                lastPage = pag?.optInt("last_page", 1) ?: 1
                val items = pag?.optJSONArray("data") ?: vObj.optJSONArray("data")
                extractCandidates(items, true)
                page++
            }
        }

        // Step 4: secure/first-video fallback
        if (tauIds.isEmpty() && fallbackEmbeds.isEmpty() && (targetEp == 1 || !isEpisodeSpecific)) {
            val fvBody = httpGet(
                client,
                "https://animecix.tv/secure/first-video?titleId=$titleId&season=$targetSeason",
                referer = url
            )
            if (fvBody != null) {
                val fvObj = runCatching { JSONObject(fvBody) }.getOrNull()
                val emb = fvObj?.optString("url", "").orEmpty()
                Regex("tau-video\\.xyz/embed/([a-f0-9]{24})", RegexOption.IGNORE_CASE)
                    .find(emb)?.groupValues?.get(1)?.let { tauIds.add(it) }
                if (episodeName.isEmpty()) {
                    episodeName = fvObj?.optJSONObject("episode")?.optString("name", "")?.trim().orEmpty()
                }
            }
        }

        // Resolve Tau Video API
        for (tid in tauIds) {
            val tauMedia = resolveTauVideo(
                client = client,
                tauId = tid,
                animeTitle = animeTitle,
                season = targetSeason,
                episode = targetEp,
                epName = episodeName,
                poster = poster,
                batchItems = batchItems
            )
            if (tauMedia != null) return tauMedia
        }

        if (fallbackEmbeds.isNotEmpty()) {
            val formatted = "$animeTitle - S%02dE%02d".format(targetSeason, targetEp) +
                if (episodeName.isNotEmpty()) " - $episodeName" else ""
            return AnalyzedMedia(
                url = fallbackEmbeds.first(),
                title = formatted,
                uploader = "AnimeciX",
                durationSeconds = 0,
                thumbnailUrl = normalizePoster(poster),
                platform = "AnimeciX",
                availableQualities = listOf(DownloadQuality.FHD_1080, DownloadQuality.HD_720, DownloadQuality.SD_480, DownloadQuality.AUDIO_MP3),
                suggestedFileName = MediaStoreSaver.sanitizeFileName(formatted),
                referer = "https://animecix.tv/",
                batchItems = batchItems,
                batchLabelTr = "BÖLÜMLER (${batchItems.size})",
                batchLabelEn = "EPISODES (${batchItems.size})"
            )
        }

        throw IllegalStateException(
            if (isEn) "AnimeciX: Could not resolve S${targetSeason}E${targetEp}. If on Eduroam/restricted Wi-Fi, enable the built-in WARP toggle."
            else "AnimeciX: S${targetSeason}B${targetEp} akışı alınamadı. Eduroam / kısıtlı ağdaysan üstten WARP Proxy'yi açıp tekrar dene."
        )
    }

    private fun resolveTauVideo(
        client: OkHttpClient,
        tauId: String,
        animeTitle: String,
        season: Int,
        episode: Int,
        epName: String,
        poster: String,
        batchItems: List<BatchMediaItem>
    ): AnalyzedMedia? {
        val body = httpGet(client, "https://tau-video.xyz/api/video/$tauId", referer = "https://tau-video.xyz/")
            ?: return null
        val obj = runCatching { JSONObject(body) }.getOrNull() ?: return null
        val urls = obj.optJSONArray("urls") ?: return null

        val heightMap = LinkedHashMap<Int, String>()
        var bestUrl = ""
        var maxH = 0
        for (i in 0 until urls.length()) {
            val uObj = urls.optJSONObject(i) ?: continue
            val uStr = uObj.optString("url", "").trim()
            if (uStr.isEmpty()) continue
            val label = uObj.optString("label", "")
            val h = Regex("(\\d{3,4})").find(label)?.groupValues?.get(1)?.toIntOrNull() ?: 720
            heightMap[h] = uStr
            if (bestUrl.isEmpty() || h > maxH) {
                bestUrl = uStr
                maxH = h
            }
        }
        if (bestUrl.isEmpty()) return null

        val formatted = buildString {
            append(animeTitle)
            if (season > 0 && episode > 0) append(" - S%02dE%02d".format(season, episode))
            if (epName.isNotEmpty()) append(" - $epName")
        }

        val finalPoster = poster.ifBlank {
            val thumbs = obj.optJSONObject("thumbnails")
            thumbs?.optString("20", "")?.ifBlank { thumbs.optString("0", "") }.orEmpty()
        }

        val durSec = obj.optDouble("duration", 0.0).toInt().coerceAtLeast(0)
        val qualities = buildList {
            if (heightMap.keys.any { it >= 2160 }) add(DownloadQuality.BEST_4K)
            if (heightMap.keys.any { it >= 1440 }) add(DownloadQuality.QHD_1440)
            if (heightMap.keys.any { it >= 1080 }) add(DownloadQuality.FHD_1080)
            if (heightMap.keys.any { it >= 720 }) add(DownloadQuality.HD_720)
            if (heightMap.keys.any { it in 360..600 }) add(DownloadQuality.SD_480)
            if (isEmpty()) add(DownloadQuality.FHD_1080)
            add(DownloadQuality.AUDIO_MP3)
        }

        return AnalyzedMedia(
            url = bestUrl,
            title = formatted,
            uploader = "AnimeciX (Tau Video)",
            durationSeconds = durSec,
            thumbnailUrl = normalizePoster(finalPoster),
            platform = "AnimeciX",
            availableQualities = qualities,
            suggestedFileName = MediaStoreSaver.sanitizeFileName(formatted),
            referer = "https://tau-video.xyz/",
            directHeightUrls = heightMap,
            batchItems = batchItems,
            batchLabelTr = "BÖLÜMLER (${batchItems.size})",
            batchLabelEn = "EPISODES (${batchItems.size})"
        )
    }

    // =========================================================================
    // 2. TÜRKANİME TV (turkanime.to)
    // =========================================================================
    private fun resolveTurkanime(url: String, isEn: Boolean): AnalyzedMedia {
        val client = WarpProxyManager.buildHttpClient(18)
        var videoUrl = url
        var animeTitle = ""
        var poster = ""
        val batchItems = mutableListOf<BatchMediaItem>()

        if (!url.contains("/video/", ignoreCase = true)) {
            if (!url.contains("/anime/", ignoreCase = true)) {
                throw IllegalStateException(
                    if (isEn) "TürkAnime: Please paste an /anime/ or /video/ link."
                    else "TürkAnime: Lütfen bir /anime/... veya /video/... bağlantısı girin."
                )
            }
            val seriesHtml = httpGet(client, url, referer = "https://turkanime.to/")
                ?: throw IllegalStateException(
                    if (isEn) "TürkAnime: Could not load series page (try enabling WARP)."
                    else "TürkAnime: Anime sayfası yüklenemedi (WARP Proxy açmayı dene)."
                )

            animeTitle = Regex("<h1[^>]*class=[\"'][^\"']*panel-title[^\"']*[\"'][^>]*>(.*?)</h1>", setOf(RegexOption.IGNORE_CASE, RegexOption.DOT_MATCHES_ALL))
                .find(seriesHtml)?.groupValues?.get(1)?.replace(Regex("<[^>]+>"), "")?.let(::decodeHtml)?.trim().orEmpty()
            if (animeTitle.isEmpty()) {
                animeTitle = Regex("property=[\"']og:title[\"']\\s+content=[\"']([^\"']+)[\"']", RegexOption.IGNORE_CASE)
                    .find(seriesHtml)?.groupValues?.get(1)?.substringBefore('|')?.removeSuffix(" izle")?.let(::decodeHtml)?.trim().orEmpty()
            }
            poster = Regex("property=[\"']og:image[\"']\\s+content=[\"']([^\"']+)[\"']", RegexOption.IGNORE_CASE)
                .find(seriesHtml)?.groupValues?.get(1)?.let(::decodeHtml).orEmpty()

            batchItems.addAll(parseTurkanimeEpisodes(seriesHtml, animeTitle))
            videoUrl = batchItems.firstOrNull()?.url
                ?: Regex("<a\\s+href=[\"'](https?://(?:www\\.)?turkanime\\.to/video/[^\"']+)[\"']", RegexOption.IGNORE_CASE)
                    .find(seriesHtml)?.groupValues?.get(1)
                ?: throw IllegalStateException(
                    if (isEn) "TürkAnime: No episodes found." else "TürkAnime: Bu anime için bölüm bulunamadı."
                )
        }

        val html = httpGet(client, videoUrl, referer = "https://turkanime.to/")
            ?: throw IllegalStateException(
                if (isEn) "TürkAnime: Could not load episode page (try enabling WARP)."
                else "TürkAnime: Bölüm sayfası yüklenemedi (WARP Proxy açmayı dene)."
            )

        if (animeTitle.isEmpty()) {
            animeTitle = Regex("<span\\s+class=[\"']izle-yol-ad[\"']>([^<]+)</span>", RegexOption.IGNORE_CASE)
                .find(html)?.groupValues?.get(1)?.let(::decodeHtml)?.trim().orEmpty()
        }
        val epPart = Regex("<span\\s+class=[\"']izle-yol-bolum[\"']>([^<]+)</span>", RegexOption.IGNORE_CASE)
            .find(html)?.groupValues?.get(1)?.let(::decodeHtml)?.trim().orEmpty()
        if (poster.isEmpty()) {
            poster = Regex("property=[\"']og:image[\"']\\s+content=[\"']([^\"']+)[\"']", RegexOption.IGNORE_CASE)
                .find(html)?.groupValues?.get(1)?.let(::decodeHtml).orEmpty()
        }
        if (batchItems.isEmpty()) {
            batchItems.addAll(parseTurkanimeEpisodes(html, animeTitle))
        }

        val formattedTitle = buildString {
            append(animeTitle.ifBlank { "TürkAnime" })
            if (epPart.isNotEmpty()) append(" - $epPart")
        }

        val candidates = mutableListOf<Pair<Int, String>>()
        val seen = HashSet<String>()
        Regex("data-source=[\"']([^\"']+)[\"'][^>]*>(.*?)</button>", setOf(RegexOption.IGNORE_CASE, RegexOption.DOT_MATCHES_ALL))
            .findAll(html)
            .forEach { m ->
                val src = decodeHtml(m.groupValues[1])
                if (src.isNotBlank() && seen.add(src)) {
                    val label = decodeHtml(m.groupValues[2].replace(Regex("<[^>]+>"), "")).lowercase()
                    candidates.add(scoreAnimeHost("$label $src") to src)
                }
            }

        if (candidates.isEmpty()) {
            Regex("<iframe[^>]+src=[\"']([^\"']+)[\"']", RegexOption.IGNORE_CASE)
                .find(html)?.groupValues?.get(1)?.let(::decodeHtml)?.takeIf { it.startsWith("http") }
                ?.let { candidates.add(5 to it) }
        }

        candidates.sortBy { it.first }
        val bestEmbed = candidates.firstOrNull()?.second
            ?: throw IllegalStateException(
                if (isEn) "TürkAnime: No playable source found on this page."
                else "TürkAnime: Bu bölümde oynatılabilir kaynak bulunamadı."
            )

        return AnalyzedMedia(
            url = normalizeEmbedUrl(bestEmbed),
            fallbackUrl = candidates.getOrNull(1)?.second?.let(::normalizeEmbedUrl),
            title = formattedTitle,
            uploader = "TürkAnime TV",
            durationSeconds = 0,
            thumbnailUrl = normalizePoster(poster),
            platform = "TürkAnime",
            availableQualities = listOf(DownloadQuality.FHD_1080, DownloadQuality.HD_720, DownloadQuality.SD_480, DownloadQuality.AUDIO_MP3),
            suggestedFileName = MediaStoreSaver.sanitizeFileName(formattedTitle),
            referer = "https://turkanime.to/",
            batchItems = batchItems,
            batchLabelTr = "BÖLÜMLER (${batchItems.size})",
            batchLabelEn = "EPISODES (${batchItems.size})"
        )
    }

    private fun parseTurkanimeEpisodes(html: String, animeTitle: String): List<BatchMediaItem> {
        val list = mutableListOf<BatchMediaItem>()
        val seen = HashSet<String>()
        Regex("<a[^>]+href=[\"'](https?://(?:www\\.)?turkanime\\.to/video/[^\"']+)[\"'][^>]*>(.*?)</a>", setOf(RegexOption.IGNORE_CASE, RegexOption.DOT_MATCHES_ALL))
            .findAll(html)
            .forEach { m ->
                val link = decodeHtml(m.groupValues[1])
                if (!seen.add(link)) return@forEach
                val text = decodeHtml(m.groupValues[2].replace(Regex("<[^>]+>"), "")).trim()
                if (text.isEmpty() || text.length > 90) return@forEach
                val idx = list.size + 1
                val full = if (animeTitle.isNotEmpty() && !text.contains(animeTitle, true)) "$animeTitle - $text" else text
                list.add(
                    BatchMediaItem(
                        id = "ta_$idx",
                        label = text,
                        title = full,
                        url = link,
                        referer = "https://turkanime.to/",
                        needsEpisodeResolve = true
                    )
                )
            }
        return list
    }

    // =========================================================================
    // 3. TRANİMEİZLE (tranimeizle.*)
    // =========================================================================
    private fun resolveTranimeizle(url: String, isEn: Boolean): AnalyzedMedia {
        val client = WarpProxyManager.buildHttpClient(18)
        val uri = android.net.Uri.parse(url)
        val origin = "${uri.scheme ?: "https"}://${uri.authority}/"
        val path = uri.path.orEmpty()

        val batchItems = mutableListOf<BatchMediaItem>()
        var episodeUrl = url

        val animeMatch = Regex("^/anime/([^/]+)", RegexOption.IGNORE_CASE).find(path)
        if (animeMatch != null) {
            val slug = animeMatch.groupValues[1]
            val listBody = httpGet(client, "${origin}api/anime/$slug/episodes?limit=3000", referer = origin)
                ?: throw IllegalStateException(
                    if (isEn) "TRAnimeİzle: Could not fetch episode list (try enabling WARP)."
                    else "TRAnimeİzle: Bölüm listesi alınamadı (WARP Proxy açmayı dene)."
                )
            val items = runCatching { JSONObject(listBody).optJSONArray("items") }.getOrNull()
            if (items != null) {
                for (i in 0 until items.length()) {
                    val item = items.optJSONObject(i) ?: continue
                    val epSlug = item.optString("slug", "").trim()
                    if (epSlug.isEmpty()) continue
                    val epTitle = item.optString("title", "").trim().removeSuffix(" İzle")
                    val idx = batchItems.size + 1
                    batchItems.add(
                        BatchMediaItem(
                            id = "tr_$idx",
                            label = epTitle.ifBlank { "$idx. Bölüm" },
                            title = epTitle.ifBlank { "$idx. Bölüm" },
                            url = "$origin$epSlug",
                            referer = origin,
                            needsEpisodeResolve = true
                        )
                    )
                }
            }
            episodeUrl = batchItems.firstOrNull()?.url
                ?: throw IllegalStateException(
                    if (isEn) "TRAnimeİzle: Episode list is empty." else "TRAnimeİzle: Bölüm listesi boş."
                )
        }

        val epHtml = httpGet(client, episodeUrl, referer = origin)
            ?: throw IllegalStateException(
                if (isEn) "TRAnimeİzle: Could not load episode page." else "TRAnimeİzle: Bölüm sayfası açılamadı."
            )

        val nuxtRaw = Regex("id=\"__NUXT_DATA__\"[^>]*>(.*?)</script>", RegexOption.DOT_MATCHES_ALL)
            .find(epHtml)?.groupValues?.get(1)
            ?: throw IllegalStateException("TRAnimeİzle: Bölüm verisi okunamadı.")

        val arr = JSONArray(nuxtRaw)
        var episodeObj: JSONObject? = null
        for (i in 0 until arr.length()) {
            val obj = arr.optJSONObject(i) ?: continue
            if (obj.has("episode-watch")) {
                val idx = obj.optInt("episode-watch", -1)
                if (idx in 0 until arr.length()) {
                    episodeObj = arr.optJSONObject(idx)
                    break
                }
            }
        }
        if (episodeObj == null) {
            throw IllegalStateException("TRAnimeİzle: Bölüm bilgisi bulunamadı.")
        }

        fun resolveIdx(obj: JSONObject, key: String): Any? {
            val idx = obj.optInt(key, -1)
            return if (idx in 0 until arr.length()) arr.opt(idx) else null
        }

        val title = (resolveIdx(episodeObj, "title") as? String)?.trim()?.removeSuffix(" İzle") ?: "TRAnimeİzle"
        val rawThumb = (resolveIdx(episodeObj, "thumbnailUrl") as? String).orEmpty()
        val thumb = if (rawThumb.startsWith("/")) origin + rawThumb.drop(1) else rawThumb

        val videosIdx = resolveIdx(episodeObj, "videos") as? JSONArray
        val videoIds = mutableListOf<Pair<Int, String>>()
        if (videosIdx != null) {
            for (i in 0 until videosIdx.length()) {
                val vObj = arr.optJSONObject(videosIdx.optInt(i, -1)) ?: continue
                val provider = (resolveIdx(vObj, "providerName") as? String).orEmpty()
                val vid = (resolveIdx(vObj, "id") as? String).orEmpty()
                if (vid.isNotEmpty()) {
                    videoIds.add(scoreAnimeHost(provider.lowercase()) to vid)
                }
            }
        }
        videoIds.sortBy { it.first }

        var embedUrl = ""
        for ((_, vid) in videoIds.take(3)) {
            val ans = httpGet(client, "${origin}api/watch/$vid", referer = origin)?.trim().orEmpty()
            if (ans.startsWith("http")) {
                embedUrl = normalizeEmbedUrl(ans)
                break
            }
        }
        if (embedUrl.isEmpty()) {
            throw IllegalStateException(
                if (isEn) "TRAnimeİzle: Site did not return a playable source."
                else "TRAnimeİzle: Oynatılabilir video kaynağı alınamadı."
            )
        }

        return AnalyzedMedia(
            url = embedUrl,
            title = title,
            uploader = "TRAnimeİzle",
            durationSeconds = 0,
            thumbnailUrl = normalizePoster(thumb),
            platform = "TRAnimeİzle",
            availableQualities = listOf(DownloadQuality.FHD_1080, DownloadQuality.HD_720, DownloadQuality.SD_480, DownloadQuality.AUDIO_MP3),
            suggestedFileName = MediaStoreSaver.sanitizeFileName(title),
            referer = origin,
            batchItems = batchItems,
            batchLabelTr = "BÖLÜMLER (${batchItems.size})",
            batchLabelEn = "EPISODES (${batchItems.size})"
        )
    }

    private fun scoreAnimeHost(text: String): Int = when {
        text.contains("tau") -> 0
        text.contains("sibnet") -> 1
        text.contains("ok.ru") || text.contains("okru") -> 2
        text.contains("vidmoly") -> 3
        text.contains("dailymotion") -> 4
        text.contains("mail.ru") || text.contains("mailru") -> 5
        text.contains("mp4upload") -> 6
        text.contains("dood") -> 7
        text.contains("drive.google") || text.contains("gdrive") -> 20
        else -> 10
    }

    private fun normalizeEmbedUrl(raw: String): String {
        var u = raw.trim()
        Regex("[?&]id=(https?://.+)$").find(u)?.groupValues?.get(1)?.let { u = it }
        Regex("vidmoly\\.\\w+/(?:w/|embed-)?(\\w+)").find(u)?.groupValues?.get(1)?.let {
            u = "https://vidmoly.me/embed-$it.html"
        }
        return u
    }

    private fun normalizePoster(raw: String): String? {
        val clean = raw.trim().replace("image.tmdb.org/t/p/original/", "image.tmdb.org/t/p/w500/")
        return clean.takeIf { it.startsWith("http") }
    }

    private fun httpGet(client: OkHttpClient, url: String, referer: String?): String? {
        return runCatching {
            val b = Request.Builder()
                .url(url)
                .header("User-Agent", UA)
                .header("Accept", "application/json, text/html, */*")
            if (!referer.isNullOrBlank()) b.header("Referer", referer)
            client.newCall(b.build()).execute().use { resp ->
                if (!resp.isSuccessful) return null
                resp.body?.string()
            }
        }.getOrNull()
    }

    private fun decodeHtml(input: String): String = input
        .replace("&amp;", "&")
        .replace("&quot;", "\"")
        .replace("&#39;", "'")
        .replace("&apos;", "'")
        .replace("&lt;", "<")
        .replace("&gt;", ">")
        .replace("&nbsp;", " ")
        .trim()
}
