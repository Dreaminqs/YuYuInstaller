package com.yuyudev.yuyuinstaller.download

import android.content.Context
import android.webkit.CookieManager
import java.io.File

object CookieStore {

    private const val COOKIE_FILE_NAME = "cookies.txt"

    data class SiteTarget(
        val id: String,
        val label: String,
        val loginUrl: String,
        val domains: List<String>
    )

    val sites = listOf(
        SiteTarget(
            id = "youtube",
            label = "YouTube",
            loginUrl = "https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fm.youtube.com%2F",
            domains = listOf(
                "https://www.youtube.com",
                "https://m.youtube.com",
                "https://youtube.com",
                "https://accounts.google.com",
                "https://google.com"
            )
        ),
        SiteTarget(
            id = "instagram",
            label = "Instagram",
            loginUrl = "https://www.instagram.com/accounts/login/",
            domains = listOf(
                "https://www.instagram.com",
                "https://instagram.com",
                "https://i.instagram.com"
            )
        ),
        SiteTarget(
            id = "x",
            label = "X / Twitter",
            loginUrl = "https://x.com/i/flow/login",
            domains = listOf(
                "https://x.com",
                "https://twitter.com"
            )
        )
    )

    fun cookieFile(context: Context): File = File(context.filesDir, COOKIE_FILE_NAME)

    fun hasCookies(context: Context): Boolean {
        val f = cookieFile(context)
        return f.exists() && f.length() > 40L
    }

    /**
     * Exports all WebView cookies for supported domains into standard Netscape HTTP Cookie File format
     * so yt-dlp can authenticate cleanly via `--cookies`.
     */
    fun exportFromWebView(context: Context): Int {
        val cm = CookieManager.getInstance()
        cm.flush()

        val allDomainUrls = sites.flatMap { it.domains }.distinct()
        val seen = LinkedHashMap<Pair<String, String>, String>() // (domain, name) -> value

        for (url in allDomainUrls) {
            val raw = cm.getCookie(url) ?: continue
            val host = android.net.Uri.parse(url).host.orEmpty()
            if (host.isBlank()) continue
            val rootDomain = toNetscapeDomain(host)

            raw.split(';').forEach { pair ->
                val idx = pair.indexOf('=')
                if (idx > 0) {
                    val name = pair.substring(0, idx).trim()
                    val value = pair.substring(idx + 1).trim()
                    if (name.isNotEmpty() && !name.contains('\n') && !value.contains('\n')) {
                        seen[rootDomain to name] = value
                    }
                }
            }
        }

        val sb = StringBuilder()
        sb.appendLine("# Netscape HTTP Cookie File")
        sb.appendLine("# Generated locally by YuYuInstaller Android")
        val expiry = (System.currentTimeMillis() / 1000L) + 365L * 24L * 3600L
        for ((key, value) in seen) {
            val (domain, name) = key
            // domain, include_subdomains, path, secure, expiration, name, value
            sb.append(domain).append('\t')
                .append("TRUE").append('\t')
                .append('/').append('\t')
                .append("TRUE").append('\t')
                .append(expiry).append('\t')
                .append(name).append('\t')
                .append(value).append('\n')
        }

        val outFile = cookieFile(context)
        if (seen.isEmpty()) {
            if (outFile.exists()) outFile.delete()
        } else {
            outFile.writeText(sb.toString(), Charsets.UTF_8)
        }
        return seen.size
    }

    fun clearAll(context: Context) {
        val f = cookieFile(context)
        if (f.exists()) f.delete()
        runCatching {
            val cm = CookieManager.getInstance()
            cm.removeAllCookies(null)
            cm.flush()
        }
    }

    private fun toNetscapeDomain(host: String): String {
        val parts = host.lowercase().split('.')
        return if (parts.size >= 2) {
            ".${parts[parts.size - 2]}.${parts[parts.size - 1]}"
        } else {
            ".$host"
        }
    }
}
