package com.yuyudev.yuyuinstaller.proxy

import android.content.Context
import android.util.Log
import kotlinx.coroutines.delay
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File
import java.net.InetSocketAddress
import java.net.Proxy
import java.util.concurrent.TimeUnit

object WarpProxyManager {
    private const val TAG = "YuYuWarpProxy"
    const val SOCKS_PORT = 40818

    @Volatile
    private var usqueProc: Process? = null

    @Volatile
    var isConnected: Boolean = false
        private set

    data class TraceInfo(
        val warpOn: Boolean,
        val ip: String = "",
        val colo: String = ""
    )

    fun activeProxyUrl(): String? =
        if (isConnected && usqueProc?.isAlive == true) "socks5h://127.0.0.1:$SOCKS_PORT" else null

    fun buildHttpClient(timeoutSec: Long = 15L): OkHttpClient {
        val builder = OkHttpClient.Builder()
            .connectTimeout(timeoutSec, TimeUnit.SECONDS)
            .readTimeout(timeoutSec + 5, TimeUnit.SECONDS)
            .followRedirects(true)
            .followSslRedirects(true)

        if (isConnected && usqueProc?.isAlive == true) {
            builder.proxy(Proxy(Proxy.Type.SOCKS, InetSocketAddress("127.0.0.1", SOCKS_PORT)))
        }
        return builder.build()
    }

    suspend fun start(context: Context, onStatus: (String) -> Unit, isEn: Boolean): TraceInfo {
        stop()
        val usqueBin = File(context.applicationInfo.nativeLibraryDir, "libusque.so")
        if (!usqueBin.exists() || !usqueBin.canExecute()) {
            throw IllegalStateException(
                if (isEn) "WARP engine not found on this device" else "WARP motoru bu cihazda bulunamadı"
            )
        }

        val cfgDir = File(context.filesDir, "usque").apply { mkdirs() }
        val cfgFile = File(cfgDir, "config.json")
        if (cfgFile.exists() && !cfgFile.readText().contains("162.159.198.")) {
            cfgFile.delete()
        }
        if (!cfgFile.exists()) {
            onStatus(if (isEn) "Enrolling free WARP key..." else "Ücretsiz WARP anahtarı alınıyor...")
            val ok = WarpRegistrar.registerAndWriteConfig(cfgFile)
            if (!ok || !cfgFile.exists()) {
                cfgFile.delete()
                throw IllegalStateException(
                    if (isEn) "WARP registration failed" else "WARP kaydı başarısız oldu"
                )
            }
        }

        // Try QUIC (UDP 443) first, then automatically fall back to TCP 443 HTTP/2 (for Eduroam / restricted networks)
        onStatus(if (isEn) "Connecting WARP (QUIC)..." else "WARP bağlanıyor (QUIC)...")
        var trace = launchAndVerify(usqueBin, cfgDir, cfgFile, useHttp2 = false)
        if (!trace.warpOn) {
            killProc()
            onStatus(if (isEn) "Switching WARP to TCP 443..." else "TCP 443 moduna geçiliyor...")
            trace = launchAndVerify(usqueBin, cfgDir, cfgFile, useHttp2 = true)
        }

        if (!trace.warpOn) {
            killProc()
            throw IllegalStateException(
                if (isEn) "Could not reach Cloudflare WARP" else "Cloudflare WARP sunucusuna ulaşılamadı"
            )
        }

        isConnected = true
        return trace
    }

    fun stop() {
        isConnected = false
        killProc()
    }

    private fun killProc() {
        val p = usqueProc
        usqueProc = null
        if (p != null) {
            runCatching { p.destroy() }
            runCatching { if (p.isAlive) p.destroyForcibly() }
        }
    }

    private suspend fun launchAndVerify(
        usqueBin: File,
        cfgDir: File,
        cfgFile: File,
        useHttp2: Boolean
    ): TraceInfo {
        val args = mutableListOf(
            usqueBin.absolutePath,
            "-c", cfgFile.absolutePath,
            "socks",
            "-b", "127.0.0.1",
            "-p", SOCKS_PORT.toString()
        )
        if (useHttp2) args += "--http2"
        args += listOf("--always-reconnect", "-S", "-d", "1.1.1.1", "-d", "1.0.0.1")

        val proc = ProcessBuilder(args)
            .directory(cfgDir)
            .redirectErrorStream(true)
            .start()
        usqueProc = proc

        // Drain stdout in background so the child process never blocks on a full pipe
        Thread {
            runCatching {
                proc.inputStream.bufferedReader().forEachLine { line ->
                    Log.d(TAG, line)
                }
            }
        }.apply { isDaemon = true }.start()

        delay(1200)
        val attempts = if (useHttp2) 4 else 2
        repeat(attempts) {
            if (!proc.isAlive) return TraceInfo(false)
            val trace = checkTraceViaSocks()
            if (trace.warpOn) return trace
            delay(1300)
        }
        return TraceInfo(false)
    }

    private fun checkTraceViaSocks(): TraceInfo {
        return runCatching {
            val client = OkHttpClient.Builder()
                .proxy(Proxy(Proxy.Type.SOCKS, InetSocketAddress("127.0.0.1", SOCKS_PORT)))
                .connectTimeout(5, TimeUnit.SECONDS)
                .readTimeout(5, TimeUnit.SECONDS)
                .build()
            val req = Request.Builder()
                .url("https://www.cloudflare.com/cdn-cgi/trace")
                .header("User-Agent", "YuYuInstaller-Android/1.3.3")
                .get()
                .build()
            client.newCall(req).execute().use { resp ->
                val body = resp.body?.string().orEmpty()
                var warp = ""
                var ip = ""
                var colo = ""
                body.lines().forEach { ln ->
                    when {
                        ln.startsWith("warp=") -> warp = ln.substringAfter("warp=").trim()
                        ln.startsWith("ip=") -> ip = ln.substringAfter("ip=").trim()
                        ln.startsWith("colo=") -> colo = ln.substringAfter("colo=").trim()
                    }
                }
                TraceInfo(warpOn = (warp == "on" || warp == "plus"), ip = ip, colo = colo)
            }
        }.getOrElse { TraceInfo(false) }
    }
}
