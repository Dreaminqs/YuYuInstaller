package com.yuyudev.yuyuinstaller.ui

import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Clear
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Share
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CheckboxDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.view.WindowCompat
import coil.compose.AsyncImage
import com.yuyudev.yuyuinstaller.R
import com.yuyudev.yuyuinstaller.download.CookieStore
import com.yuyudev.yuyuinstaller.model.AnalyzedMedia
import com.yuyudev.yuyuinstaller.model.DownloadQuality
import com.yuyudev.yuyuinstaller.model.DownloadStatus
import com.yuyudev.yuyuinstaller.model.DownloadTask
import com.yuyudev.yuyuinstaller.model.UiState
import com.yuyudev.yuyuinstaller.state.DownloadRepository

private val MPlusRounded = FontFamily(
    Font(R.font.mplus_medium, FontWeight.Medium),
    Font(R.font.mplus_bold, FontWeight.Bold),
    Font(R.font.mplus_extrabold, FontWeight.ExtraBold)
)

private val DmMonoFont = FontFamily(
    Font(R.font.dmmono_regular, FontWeight.Normal),
    Font(R.font.dmmono_medium, FontWeight.Medium)
)

private data class KurumiPalette(
    val isDark: Boolean,
    val bg: Color,
    val cardBg: Color,
    val cardBorder: Color,
    val insetBg: Color,
    val ink: Color,
    val muted: Color,
    val sakura: Color,
    val sakuraInk: Color,
    val blush: Color,
    val success: Color,
    val error: Color,
    val pillActiveBg: Color,
    val pillActiveFg: Color,
    val pillIdleBg: Color,
    val pillIdleFg: Color
)

private val KurumiDark = KurumiPalette(
    isDark = true,
    bg = Color(0xFF1B1A1F),
    cardBg = Color(0xFF2F2D34),
    cardBorder = Color(0xFF534E5C),
    insetBg = Color(0xFF1F1E23),
    ink = Color(0xFFECE7E2),
    muted = Color(0xFFB8ACA5),
    sakura = Color(0xFFF6C3C3),
    sakuraInk = Color(0xFF1B1A1F),
    blush = Color(0xFFD9696F),
    success = Color(0xFF86EFAC),
    error = Color(0xFFF87171),
    pillActiveBg = Color(0xFFECE7E2),
    pillActiveFg = Color(0xFF1B1A1F),
    pillIdleBg = Color(0xFF25232A),
    pillIdleFg = Color(0xFFECE7E2)
)

private val KurumiLight = KurumiPalette(
    isDark = false,
    bg = Color(0xFFECE7E2),
    cardBg = Color(0xFFFFFFFF),
    cardBorder = Color(0xFF2B2A30),
    insetBg = Color(0xFFF5F1ED),
    ink = Color(0xFF2B2A30),
    muted = Color(0xFF6E625C),
    sakura = Color(0xFFF6C3C3),
    sakuraInk = Color(0xFF2B2A30),
    blush = Color(0xFFD9696F),
    success = Color(0xFF15803D),
    error = Color(0xFFDC2626),
    pillActiveBg = Color(0xFF2B2A30),
    pillActiveFg = Color(0xFFFFFFFF),
    pillIdleBg = Color(0xFFF5F1ED),
    pillIdleFg = Color(0xFF2B2A30)
)

@Composable
fun YuYuInstallerScreen() {
    val context = LocalContext.current
    val state by DownloadRepository.state.collectAsState()
    val isEn = state.language == "en"
    val p = if (state.darkTheme) KurumiDark else KurumiLight

    var selectedTab by rememberSaveable { mutableIntStateOf(0) }
    var activeCookieLoginSite by remember { mutableStateOf<CookieStore.SiteTarget?>(null) }

    val folderPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocumentTree()
    ) { treeUri ->
        if (treeUri != null) {
            val flags = Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
            runCatching { context.contentResolver.takePersistableUriPermission(treeUri, flags) }
            DownloadRepository.setCustomFolderUri(treeUri.toString())
            Toast.makeText(
                context,
                if (isEn) "Save folder updated" else "Kayıt klasörü güncellendi",
                Toast.LENGTH_SHORT
            ).show()
        }
    }

    val view = LocalView.current
    if (!view.isInEditMode) {
        SideEffect {
            val window = (view.context as? Activity)?.window
            if (window != null) {
                window.statusBarColor = p.bg.toArgb()
                window.navigationBarColor = p.bg.toArgb()
                val controller = WindowCompat.getInsetsController(window, view)
                controller.isAppearanceLightStatusBars = !p.isDark
                controller.isAppearanceLightNavigationBars = !p.isDark
            }
        }
    }

    val colorScheme = if (p.isDark) {
        darkColorScheme(
            primary = p.sakura,
            onPrimary = p.sakuraInk,
            background = p.bg,
            surface = p.cardBg,
            onBackground = p.ink,
            onSurface = p.ink
        )
    } else {
        lightColorScheme(
            primary = p.sakura,
            onPrimary = p.sakuraInk,
            background = p.bg,
            surface = p.cardBg,
            onBackground = p.ink,
            onSurface = p.ink
        )
    }

    MaterialTheme(colorScheme = colorScheme) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .background(p.bg)
                .statusBarsPadding()
                .navigationBarsPadding()
        ) {
            TopHeader(
                p = p,
                isEn = isEn,
                warpConnecting = state.warpConnecting,
                warpConnected = state.warpConnected,
                onToggleWarp = { DownloadRepository.toggleWarp() },
                onToggleTheme = { DownloadRepository.setDarkTheme(!state.darkTheme) },
                onToggleLang = { DownloadRepository.toggleLanguage() }
            )

            Box(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxWidth()
            ) {
                when (selectedTab) {
                    0 -> DownloadTab(
                        state = state,
                        p = p,
                        isEn = isEn,
                        onOpenQueue = { selectedTab = 1 },
                        onPickFolder = { folderPicker.launch(null) },
                        onOpenCookieLogin = { site -> activeCookieLoginSite = site }
                    )
                    1 -> QueueTab(
                        state = state,
                        p = p,
                        isEn = isEn
                    )
                    else -> SettingsTab(
                        state = state,
                        p = p,
                        isEn = isEn,
                        context = context,
                        onPickFolder = { folderPicker.launch(null) },
                        onOpenCookieLogin = { site -> activeCookieLoginSite = site }
                    )
                }
            }

            BottomNavBar(
                selectedTab = selectedTab,
                activeCount = state.activeCount,
                p = p,
                isEn = isEn,
                onSelect = { selectedTab = it }
            )
        }

        activeCookieLoginSite?.let { site ->
            CookieLoginDialog(
                site = site,
                isDark = state.darkTheme,
                isEn = isEn,
                onSaveAndClose = {
                    val count = DownloadRepository.refreshCookiesFromWebView()
                    activeCookieLoginSite = null
                    Toast.makeText(
                        context,
                        if (count > 0) {
                            if (isEn) "Saved $count cookies" else "$count çerez kaydedildi"
                        } else {
                            if (isEn) "No cookies found yet" else "Henüz çerez bulunamadı"
                        },
                        Toast.LENGTH_SHORT
                    ).show()
                },
                onDismiss = { activeCookieLoginSite = null }
            )
        }
    }
}

@Composable
private fun TopHeader(
    p: KurumiPalette,
    isEn: Boolean,
    warpConnecting: Boolean,
    warpConnected: Boolean,
    onToggleWarp: () -> Unit,
    onToggleTheme: () -> Unit,
    onToggleLang: () -> Unit
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Surface(
            shape = RoundedCornerShape(12.dp),
            color = p.cardBg,
            border = BorderStroke(1.5.dp, p.cardBorder),
            modifier = Modifier.size(38.dp)
        ) {
            Image(
                painter = painterResource(R.drawable.yuyu_logo),
                contentDescription = "YuYuInstaller",
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize()
            )
        }
        Spacer(Modifier.width(9.dp))
        Column(modifier = Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(
                    text = "YuYuInstaller",
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 17.sp,
                    color = p.ink,
                    maxLines = 1
                )
                Spacer(Modifier.width(5.dp))
                Text(
                    text = "v${DownloadRepository.CURRENT_VERSION}",
                    fontFamily = DmMonoFont,
                    fontSize = 10.sp,
                    color = p.muted
                )
            }
            Text(
                text = if (isEn) "Video, Audio & Anime" else "Video, Müzik & Anime",
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.Medium,
                fontSize = 11.sp,
                color = p.muted,
                maxLines = 1
            )
        }

        // Built-in WARP SOCKS5 toggle pill
        Surface(
            shape = RoundedCornerShape(10.dp),
            color = if (warpConnected) p.sakura else p.cardBg,
            border = BorderStroke(1.dp, if (warpConnected) p.sakura else p.cardBorder),
            modifier = Modifier
                .clip(RoundedCornerShape(10.dp))
                .clickable(onClick = onToggleWarp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.padding(horizontal = 9.dp, vertical = 7.dp)
            ) {
                if (warpConnecting) {
                    CircularProgressIndicator(
                        color = p.sakura,
                        strokeWidth = 1.8.dp,
                        modifier = Modifier.size(12.dp)
                    )
                    Spacer(Modifier.width(5.dp))
                }
                Text(
                    text = "WARP",
                    fontFamily = DmMonoFont,
                    fontWeight = FontWeight.Medium,
                    fontSize = 11.sp,
                    color = if (warpConnected) p.sakuraInk else p.ink
                )
            }
        }
        Spacer(Modifier.width(5.dp))

        // Theme pill
        Surface(
            shape = RoundedCornerShape(10.dp),
            color = p.cardBg,
            border = BorderStroke(1.dp, p.cardBorder),
            modifier = Modifier
                .clip(RoundedCornerShape(10.dp))
                .clickable(onClick = onToggleTheme)
        ) {
            Text(
                text = if (p.isDark) "☀" else "☾",
                fontSize = 14.sp,
                color = p.ink,
                modifier = Modifier.padding(horizontal = 9.dp, vertical = 6.dp)
            )
        }
        Spacer(Modifier.width(5.dp))
        // Language pill
        Surface(
            shape = RoundedCornerShape(10.dp),
            color = p.cardBg,
            border = BorderStroke(1.dp, p.cardBorder),
            modifier = Modifier
                .clip(RoundedCornerShape(10.dp))
                .clickable(onClick = onToggleLang)
        ) {
            Text(
                text = if (isEn) "EN" else "TR",
                fontFamily = DmMonoFont,
                fontWeight = FontWeight.Medium,
                fontSize = 11.sp,
                color = p.ink,
                modifier = Modifier.padding(horizontal = 9.dp, vertical = 7.dp)
            )
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun DownloadTab(
    state: UiState,
    p: KurumiPalette,
    isEn: Boolean,
    onOpenQueue: () -> Unit,
    onPickFolder: () -> Unit,
    onOpenCookieLogin: (CookieStore.SiteTarget) -> Unit
) {
    val context = LocalContext.current
    val scroll = rememberScrollState()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(scroll)
            .padding(horizontal = 16.dp, vertical = 6.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        // Engine readiness pill
        if (state.engineInitializing) {
            KurumiCard(p = p) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    CircularProgressIndicator(
                        color = p.sakura,
                        strokeWidth = 2.dp,
                        modifier = Modifier.size(18.dp)
                    )
                    Text(
                        text = if (isEn) "Initializing yt-dlp & FFmpeg engine..." else "yt-dlp ve FFmpeg motoru hazırlanıyor...",
                        fontFamily = MPlusRounded,
                        fontSize = 13.sp,
                        color = p.muted
                    )
                }
            }
        } else if (state.engineError != null) {
            KurumiCard(p = p) {
                Text(
                    text = state.engineError,
                    fontFamily = MPlusRounded,
                    fontSize = 13.sp,
                    color = p.error
                )
            }
        }

        // URL Input Card
        KurumiCard(p = p) {
            Text(
                text = if (isEn) "MEDIA LINK" else "MEDYA LİNKİ",
                fontFamily = DmMonoFont,
                fontWeight = FontWeight.Medium,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(8.dp))

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(p.insetBg)
                    .border(1.dp, p.cardBorder, RoundedCornerShape(14.dp))
                    .padding(horizontal = 12.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Box(modifier = Modifier.weight(1f)) {
                    if (state.inputUrl.isEmpty()) {
                        Text(
                            text = if (isEn) "Paste YouTube, TikTok, Instagram, X link..." else "YouTube, TikTok, Instagram, X linki yapıştır...",
                            fontFamily = MPlusRounded,
                            fontSize = 14.sp,
                            color = p.muted.copy(alpha = 0.7f),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                    BasicTextField(
                        value = state.inputUrl,
                        onValueChange = { DownloadRepository.setInputUrl(it) },
                        singleLine = true,
                        cursorBrush = SolidColor(p.sakura),
                        textStyle = TextStyle(
                            fontFamily = MPlusRounded,
                            fontSize = 14.sp,
                            color = p.ink
                        ),
                        modifier = Modifier.fillMaxWidth()
                    )
                }
                if (state.inputUrl.isNotEmpty()) {
                    Icon(
                        imageVector = Icons.Rounded.Clear,
                        contentDescription = "Clear",
                        tint = p.muted,
                        modifier = Modifier
                            .size(20.dp)
                            .clickable {
                                DownloadRepository.setInputUrl("")
                                DownloadRepository.clearAnalyzed()
                            }
                    )
                }
            }

            Spacer(Modifier.height(10.dp))

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                // Paste from clipboard
                OutlinedButton(
                    onClick = {
                        val text = readClipboard(context)
                        if (text.isNotBlank()) {
                            val clean = DownloadRepository.extractFirstUrl(text)
                            DownloadRepository.setInputUrl(clean)
                        } else {
                            Toast.makeText(
                                context,
                                if (isEn) "Clipboard is empty" else "Pano boş",
                                Toast.LENGTH_SHORT
                            ).show()
                        }
                    },
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, p.cardBorder),
                    contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
                ) {
                    Text(
                        text = if (isEn) "Paste" else "Yapıştır",
                        fontFamily = MPlusRounded,
                        fontWeight = FontWeight.Bold,
                        fontSize = 13.sp,
                        color = p.ink
                    )
                }

                // Analyze button (primary)
                Button(
                    onClick = { DownloadRepository.analyzeUrl() },
                    enabled = !state.isAnalyzing && state.inputUrl.isNotBlank(),
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = p.sakura,
                        contentColor = p.sakuraInk,
                        disabledContainerColor = p.sakura.copy(alpha = 0.45f),
                        disabledContentColor = p.sakuraInk.copy(alpha = 0.6f)
                    ),
                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                    modifier = Modifier.weight(1f)
                ) {
                    if (state.isAnalyzing) {
                        CircularProgressIndicator(
                            color = p.sakuraInk,
                            strokeWidth = 2.dp,
                            modifier = Modifier.size(16.dp)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(
                            text = if (isEn) "Analyzing..." else "Analiz ediliyor...",
                            fontFamily = MPlusRounded,
                            fontWeight = FontWeight.ExtraBold,
                            fontSize = 13.sp
                        )
                    } else {
                        Icon(Icons.Rounded.Search, contentDescription = null, modifier = Modifier.size(17.dp))
                        Spacer(Modifier.width(6.dp))
                        Text(
                            text = if (isEn) "Analyze" else "Analiz Et",
                            fontFamily = MPlusRounded,
                            fontWeight = FontWeight.ExtraBold,
                            fontSize = 13.sp
                        )
                    }
                }
            }

            // Quick download shortcut (without waiting for analyze)
            if (state.inputUrl.isNotBlank() && state.analyzedMedia == null && !state.isAnalyzing) {
                Spacer(Modifier.height(8.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    QuickChip(
                        label = if (isEn) "Quick ${state.defaultQuality.shortLabel}" else "Hızlı ${state.defaultQuality.shortLabel}",
                        p = p,
                        modifier = Modifier.weight(1f),
                        onClick = {
                            if (DownloadRepository.enqueueQuick(context, state.defaultQuality)) {
                                Toast.makeText(
                                    context,
                                    if (isEn) "Added to queue" else "Kuyruğa eklendi",
                                    Toast.LENGTH_SHORT
                                ).show()
                                onOpenQueue()
                            }
                        }
                    )
                    QuickChip(
                        label = if (isEn) "Quick MP3 320k" else "Hızlı MP3 320k",
                        p = p,
                        modifier = Modifier.weight(1f),
                        onClick = {
                            if (DownloadRepository.enqueueQuick(context, DownloadQuality.AUDIO_MP3)) {
                                Toast.makeText(
                                    context,
                                    if (isEn) "Added to queue" else "Kuyruğa eklendi",
                                    Toast.LENGTH_SHORT
                                ).show()
                                onOpenQueue()
                            }
                        }
                    )
                }
            }

            if (state.analyzeError != null) {
                Spacer(Modifier.height(10.dp))
                Text(
                    text = state.analyzeError,
                    fontFamily = MPlusRounded,
                    fontSize = 12.sp,
                    color = p.error
                )
                val lowerErr = state.analyzeError.lowercase()
                if (lowerErr.contains("sign in") || lowerErr.contains("cookie") || lowerErr.contains("bot") || lowerErr.contains("login")) {
                    Spacer(Modifier.height(8.dp))
                    val targetSite = when {
                        state.inputUrl.contains("instagram", ignoreCase = true) -> CookieStore.sites[1]
                        state.inputUrl.contains("x.com", ignoreCase = true) || state.inputUrl.contains("twitter", ignoreCase = true) -> CookieStore.sites[2]
                        else -> CookieStore.sites[0]
                    }
                    OutlinedButton(
                        onClick = { onOpenCookieLogin(targetSite) },
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, p.sakura),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text(
                            text = if (isEn) "Sign in to ${targetSite.label} (Cookies)" else "${targetSite.label} Girişi Yap (Çerez)",
                            fontFamily = MPlusRounded,
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.sp,
                            color = p.sakura
                        )
                    }
                }
            }

            // Quick Save Folder bar
            Spacer(Modifier.height(10.dp))
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(p.insetBg)
                    .clickable(onClick = onPickFolder)
                    .padding(horizontal = 10.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = if (isEn) "Folder:" else "Klasör:",
                    fontFamily = DmMonoFont,
                    fontSize = 11.sp,
                    color = p.muted
                )
                Spacer(Modifier.width(6.dp))
                Text(
                    text = state.customFolderDisplay.ifBlank {
                        if (isEn) "Default (Movies / Music)" else "Varsayılan (Movies / Music)"
                    },
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.sp,
                    color = p.ink,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f)
                )
                Text(
                    text = if (isEn) "Change" else "Değiştir",
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.Bold,
                    fontSize = 11.sp,
                    color = p.sakura
                )
            }
        }

        // Analyzed Media Preview & Quality Selector
        state.analyzedMedia?.let { media ->
            AnalyzedMediaCard(
                media = media,
                editableFileName = state.editableFileName,
                selectedQuality = state.selectedQuality,
                selectedBatchIds = state.selectedBatchIds,
                p = p,
                isEn = isEn,
                onFileNameChange = { DownloadRepository.setEditableFileName(it) },
                onQualitySelect = { DownloadRepository.setSelectedQuality(it) },
                onToggleBatchItem = { DownloadRepository.toggleBatchItem(it) },
                onSelectAllBatch = { DownloadRepository.setAllBatchSelected(it) },
                onStartDownload = {
                    val count = DownloadRepository.enqueueAnalyzed(context)
                    if (count > 0) {
                        Toast.makeText(
                            context,
                            if (count > 1) {
                                if (isEn) "$count items added to queue" else "$count öğe kuyruğa eklendi"
                            } else {
                                if (isEn) "Download started" else "İndirme başlatıldı"
                            },
                            Toast.LENGTH_SHORT
                        ).show()
                        onOpenQueue()
                    }
                },
                onDismiss = { DownloadRepository.clearAnalyzed() }
            )
        }

        // Supported platforms & Share Tip
        if (state.analyzedMedia == null) {
            KurumiCard(p = p) {
                Text(
                    text = if (isEn) "SUPPORTED PLATFORMS" else "DESTEKLENEN PLATFORMLAR",
                    fontFamily = DmMonoFont,
                    fontWeight = FontWeight.Medium,
                    fontSize = 11.sp,
                    color = p.muted
                )
                Spacer(Modifier.height(8.dp))
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    listOf(
                        "YouTube", "Spotify", "Instagram", "TikTok",
                        "AnimeciX", "TürkAnime", "TRAnimeİzle",
                        "X / Twitter", "Reddit", "SoundCloud", "Twitch"
                    ).forEach { name ->
                        Surface(
                            shape = RoundedCornerShape(8.dp),
                            color = p.insetBg,
                            border = BorderStroke(1.dp, p.cardBorder.copy(alpha = 0.5f))
                        ) {
                            Text(
                                text = name,
                                fontFamily = MPlusRounded,
                                fontWeight = FontWeight.Bold,
                                fontSize = 11.sp,
                                color = p.ink,
                                modifier = Modifier.padding(horizontal = 9.dp, vertical = 4.dp)
                            )
                        }
                    }
                }
                Spacer(Modifier.height(10.dp))
                Text(
                    text = if (isEn) {
                        "Tip: Tap Share in YouTube, Instagram, or TikTok and pick YuYuInstaller to analyze instantly."
                    } else {
                        "İpucu: YouTube, Instagram veya TikTok'ta Paylaş → YuYuInstaller seçerek linki doğrudan analiz edebilirsin."
                    },
                    fontFamily = MPlusRounded,
                    fontSize = 12.sp,
                    color = p.muted,
                    lineHeight = 17.sp
                )
            }
        }

        Spacer(Modifier.height(8.dp))
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun AnalyzedMediaCard(
    media: AnalyzedMedia,
    editableFileName: String,
    selectedQuality: DownloadQuality,
    selectedBatchIds: Set<String>,
    p: KurumiPalette,
    isEn: Boolean,
    onFileNameChange: (String) -> Unit,
    onQualitySelect: (DownloadQuality) -> Unit,
    onToggleBatchItem: (String) -> Unit,
    onSelectAllBatch: (Boolean) -> Unit,
    onStartDownload: () -> Unit,
    onDismiss: () -> Unit
) {
    KurumiCard(p = p) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Surface(
                shape = RoundedCornerShape(8.dp),
                color = p.sakura
            ) {
                Text(
                    text = media.platform,
                    fontFamily = DmMonoFont,
                    fontWeight = FontWeight.Medium,
                    fontSize = 11.sp,
                    color = p.sakuraInk,
                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp)
                )
            }
            if (media.durationSeconds > 0) {
                Spacer(Modifier.width(8.dp))
                Text(
                    text = formatDuration(media.durationSeconds),
                    fontFamily = DmMonoFont,
                    fontSize = 11.sp,
                    color = p.muted
                )
            }
            Spacer(Modifier.weight(1f))
            Icon(
                imageVector = Icons.Rounded.Close,
                contentDescription = "Close",
                tint = p.muted,
                modifier = Modifier
                    .size(20.dp)
                    .clickable(onClick = onDismiss)
            )
        }

        Spacer(Modifier.height(10.dp))

        if (!media.thumbnailUrl.isNullOrBlank()) {
            AsyncImage(
                model = media.thumbnailUrl,
                contentDescription = media.title,
                contentScale = ContentScale.Crop,
                modifier = Modifier
                    .fillMaxWidth()
                    .aspectRatio(16f / 9f)
                    .clip(RoundedCornerShape(12.dp))
                    .background(p.insetBg)
            )
            Spacer(Modifier.height(10.dp))
        }

        Text(
            text = media.title,
            fontFamily = MPlusRounded,
            fontWeight = FontWeight.ExtraBold,
            fontSize = 15.sp,
            color = p.ink,
            maxLines = 2,
            overflow = TextOverflow.Ellipsis
        )
        if (media.uploader.isNotBlank()) {
            Spacer(Modifier.height(2.dp))
            Text(
                text = media.uploader,
                fontFamily = MPlusRounded,
                fontSize = 12.sp,
                color = p.muted,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }

        Spacer(Modifier.height(12.dp))

        // Editable filename
        Text(
            text = if (isEn) "FILE NAME" else "DOSYA ADI",
            fontFamily = DmMonoFont,
            fontSize = 10.sp,
            color = p.muted
        )
        Spacer(Modifier.height(4.dp))
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(10.dp))
                .background(p.insetBg)
                .border(1.dp, p.cardBorder, RoundedCornerShape(10.dp))
                .padding(horizontal = 10.dp, vertical = 9.dp)
        ) {
            BasicTextField(
                value = editableFileName,
                onValueChange = onFileNameChange,
                singleLine = true,
                cursorBrush = SolidColor(p.sakura),
                textStyle = TextStyle(
                    fontFamily = MPlusRounded,
                    fontSize = 13.sp,
                    color = p.ink
                ),
                modifier = Modifier.fillMaxWidth()
            )
        }

        Spacer(Modifier.height(12.dp))

        // Quality selector chips
        Text(
            text = if (isEn) "QUALITY & FORMAT" else "KALİTE & FORMAT",
            fontFamily = DmMonoFont,
            fontSize = 10.sp,
            color = p.muted
        )
        Spacer(Modifier.height(6.dp))
        FlowRow(
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            media.availableQualities.forEach { q ->
                val selected = q == selectedQuality
                val bg by animateColorAsState(
                    if (selected) p.pillActiveBg else p.pillIdleBg,
                    tween(150),
                    label = "qBg"
                )
                val fg by animateColorAsState(
                    if (selected) p.pillActiveFg else p.pillIdleFg,
                    tween(150),
                    label = "qFg"
                )
                Surface(
                    shape = RoundedCornerShape(10.dp),
                    color = bg,
                    border = BorderStroke(1.dp, if (selected) p.pillActiveBg else p.cardBorder),
                    modifier = Modifier
                        .clip(RoundedCornerShape(10.dp))
                        .clickable { onQualitySelect(q) }
                ) {
                    Text(
                        text = q.shortLabel,
                        fontFamily = MPlusRounded,
                        fontWeight = FontWeight.ExtraBold,
                        fontSize = 12.sp,
                        color = fg,
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 7.dp)
                    )
                }
            }
        }

        // Batch track / episode selector (Spotify playlists, albums, or Anime series)
        if (media.batchItems.isNotEmpty()) {
            Spacer(Modifier.height(12.dp))
            val allSelected = selectedBatchIds.size == media.batchItems.size
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = if (isEn) media.batchLabelEn.ifBlank { "ITEMS (${media.batchItems.size})" }
                    else media.batchLabelTr.ifBlank { "ÖĞELER (${media.batchItems.size})" },
                    fontFamily = DmMonoFont,
                    fontSize = 10.sp,
                    color = p.muted,
                    modifier = Modifier.weight(1f)
                )
                Text(
                    text = if (allSelected) {
                        if (isEn) "Clear all" else "Seçimi kaldır"
                    } else {
                        if (isEn) "Select all" else "Tümünü seç"
                    },
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.Bold,
                    fontSize = 11.sp,
                    color = p.sakura,
                    modifier = Modifier
                        .clip(RoundedCornerShape(6.dp))
                        .clickable { onSelectAllBatch(!allSelected) }
                        .padding(horizontal = 6.dp, vertical = 2.dp)
                )
            }
            Spacer(Modifier.height(6.dp))
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(max = 220.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(p.insetBg)
                    .border(1.dp, p.cardBorder.copy(alpha = 0.6f), RoundedCornerShape(12.dp))
                    .verticalScroll(rememberScrollState())
                    .padding(vertical = 4.dp)
            ) {
                media.batchItems.forEach { item ->
                    val checked = item.id in selectedBatchIds
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { onToggleBatchItem(item.id) }
                            .padding(horizontal = 8.dp, vertical = 4.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Checkbox(
                            checked = checked,
                            onCheckedChange = { onToggleBatchItem(item.id) },
                            colors = CheckboxDefaults.colors(
                                checkedColor = p.sakura,
                                checkmarkColor = p.sakuraInk,
                                uncheckedColor = p.muted
                            ),
                            modifier = Modifier.size(30.dp)
                        )
                        Spacer(Modifier.width(6.dp))
                        Text(
                            text = item.label,
                            fontFamily = MPlusRounded,
                            fontWeight = if (checked) FontWeight.Bold else FontWeight.Medium,
                            fontSize = 12.sp,
                            color = if (checked) p.ink else p.muted,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f)
                        )
                    }
                }
            }
        }

        Spacer(Modifier.height(14.dp))

        val batchCount = if (media.batchItems.isNotEmpty()) selectedBatchIds.size else 0
        Button(
            onClick = onStartDownload,
            shape = RoundedCornerShape(14.dp),
            colors = ButtonDefaults.buttonColors(
                containerColor = p.sakura,
                contentColor = p.sakuraInk
            ),
            contentPadding = PaddingValues(vertical = 13.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Icon(Icons.Rounded.Add, contentDescription = null, modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(6.dp))
            Text(
                text = when {
                    batchCount > 1 -> if (isEn) {
                        "Download Selected ($batchCount · ${selectedQuality.shortLabel})"
                    } else {
                        "Seçilenleri İndir ($batchCount · ${selectedQuality.shortLabel})"
                    }
                    else -> if (isEn) {
                        "Download (${selectedQuality.shortLabel})"
                    } else {
                        "İndirmeyi Başlat (${selectedQuality.shortLabel})"
                    }
                },
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.ExtraBold,
                fontSize = 14.sp
            )
        }
    }
}

@Composable
private fun QueueTab(
    state: UiState,
    p: KurumiPalette,
    isEn: Boolean
) {
    val context = LocalContext.current
    val hasFinished = state.tasks.any {
        it.status == DownloadStatus.COMPLETED ||
            it.status == DownloadStatus.FAILED ||
            it.status == DownloadStatus.CANCELED
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(horizontal = 16.dp)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = if (isEn) "DOWNLOAD QUEUE (${state.tasks.size})" else "İNDİRME KUYRUĞU (${state.tasks.size})",
                fontFamily = DmMonoFont,
                fontWeight = FontWeight.Medium,
                fontSize = 11.sp,
                color = p.muted,
                modifier = Modifier.weight(1f)
            )
            if (hasFinished) {
                Text(
                    text = if (isEn) "Clear finished" else "Bitenleri temizle",
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.sp,
                    color = p.sakura,
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .clickable { DownloadRepository.clearFinishedTasks() }
                        .padding(horizontal = 8.dp, vertical = 4.dp)
                )
            }
        }

        if (state.tasks.isEmpty()) {
            Box(
                modifier = Modifier.fillMaxSize(),
                contentAlignment = Alignment.Center
            ) {
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    Image(
                        painter = painterResource(R.drawable.yuyu_logo),
                        contentDescription = null,
                        modifier = Modifier
                            .size(72.dp)
                            .clip(CircleShape)
                    )
                    Spacer(Modifier.height(12.dp))
                    Text(
                        text = if (isEn) "Queue is empty" else "Kuyruk şimdilik boş",
                        fontFamily = MPlusRounded,
                        fontWeight = FontWeight.Bold,
                        fontSize = 15.sp,
                        color = p.ink
                    )
                    Spacer(Modifier.height(4.dp))
                    Text(
                        text = if (isEn) "Paste a link or share from any app" else "Bir link yapıştır veya uygulamadan paylaş",
                        fontFamily = MPlusRounded,
                        fontSize = 12.sp,
                        color = p.muted
                    )
                }
            }
        } else {
            LazyColumn(
                verticalArrangement = Arrangement.spacedBy(10.dp),
                contentPadding = PaddingValues(top = 4.dp, bottom = 16.dp),
                modifier = Modifier.fillMaxSize()
            ) {
                items(state.tasks, key = { it.id }) { task ->
                    QueueTaskCard(
                        task = task,
                        p = p,
                        isEn = isEn,
                        onOpen = { openMediaUri(context, task, isEn) },
                        onShare = { shareMediaUri(context, task) },
                        onRetry = { DownloadRepository.retryTask(context, task.id) },
                        onCancel = { DownloadRepository.cancelTask(context, task.id) },
                        onRemove = { DownloadRepository.removeTask(task.id) }
                    )
                }
            }
        }
    }
}

@Composable
private fun QueueTaskCard(
    task: DownloadTask,
    p: KurumiPalette,
    isEn: Boolean,
    onOpen: () -> Unit,
    onShare: () -> Unit,
    onRetry: () -> Unit,
    onCancel: () -> Unit,
    onRemove: () -> Unit
) {
    KurumiCard(p = p) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(54.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(p.insetBg),
                contentAlignment = Alignment.Center
            ) {
                if (!task.thumbnailUrl.isNullOrBlank()) {
                    AsyncImage(
                        model = task.thumbnailUrl,
                        contentDescription = null,
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.fillMaxSize()
                    )
                } else {
                    Image(
                        painter = painterResource(R.drawable.yuyu_logo),
                        contentDescription = null,
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.fillMaxSize()
                    )
                }
            }

            Spacer(Modifier.width(10.dp))

            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = task.fileName.ifBlank { task.title },
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.sp,
                    color = p.ink,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Spacer(Modifier.height(3.dp))
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Text(
                        text = "${task.platform} · ${task.quality.shortLabel}",
                        fontFamily = DmMonoFont,
                        fontSize = 11.sp,
                        color = p.muted
                    )
                    if (task.fileSizeBytes > 0L) {
                        Text(
                            text = "· ${formatSize(task.fileSizeBytes)}",
                            fontFamily = DmMonoFont,
                            fontSize = 11.sp,
                            color = p.muted
                        )
                    }
                }
                Spacer(Modifier.height(3.dp))
                val statusColor = when (task.status) {
                    DownloadStatus.COMPLETED -> p.success
                    DownloadStatus.FAILED -> p.error
                    DownloadStatus.CANCELED -> p.muted
                    else -> p.sakura
                }
                val statusLabel = when (task.status) {
                    DownloadStatus.QUEUED -> if (isEn) "Queued" else "Sırada"
                    DownloadStatus.DOWNLOADING -> task.statusDetail.ifBlank { if (isEn) "Downloading..." else "İndiriliyor..." }
                    DownloadStatus.PROCESSING -> task.statusDetail.ifBlank { if (isEn) "Processing..." else "İşleniyor..." }
                    DownloadStatus.COMPLETED -> if (isEn) "Saved to Gallery / Music" else "Galeri / Müzik'e kaydedildi"
                    DownloadStatus.FAILED -> task.errorMessage ?: if (isEn) "Failed" else "Başarısız"
                    DownloadStatus.CANCELED -> if (isEn) "Canceled" else "İptal edildi"
                }
                Text(
                    text = statusLabel,
                    fontFamily = MPlusRounded,
                    fontSize = 11.sp,
                    color = statusColor,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }

        if (task.status == DownloadStatus.DOWNLOADING || task.status == DownloadStatus.PROCESSING || task.status == DownloadStatus.QUEUED) {
            Spacer(Modifier.height(10.dp))
            if (task.status == DownloadStatus.PROCESSING || task.status == DownloadStatus.QUEUED) {
                LinearProgressIndicator(
                    color = p.sakura,
                    trackColor = p.insetBg,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(6.dp)
                        .clip(RoundedCornerShape(4.dp))
                )
            } else {
                LinearProgressIndicator(
                    progress = { task.progress.coerceIn(0f, 1f) },
                    color = p.sakura,
                    trackColor = p.insetBg,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(6.dp)
                        .clip(RoundedCornerShape(4.dp))
                )
            }
        }

        Spacer(Modifier.height(10.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            when (task.status) {
                DownloadStatus.QUEUED, DownloadStatus.DOWNLOADING, DownloadStatus.PROCESSING -> {
                    SmallActionPill(
                        label = if (isEn) "Cancel" else "İptal Et",
                        icon = Icons.Rounded.Close,
                        p = p,
                        tint = p.error,
                        onClick = onCancel
                    )
                }
                DownloadStatus.COMPLETED -> {
                    SmallActionPill(
                        label = if (isEn) "Open" else "Aç",
                        icon = Icons.Rounded.PlayArrow,
                        p = p,
                        tint = p.sakura,
                        onClick = onOpen
                    )
                    SmallActionPill(
                        label = if (isEn) "Share" else "Paylaş",
                        icon = Icons.Rounded.Share,
                        p = p,
                        tint = p.ink,
                        onClick = onShare
                    )
                    Spacer(Modifier.weight(1f))
                    SmallActionPill(
                        label = "",
                        icon = Icons.Rounded.Delete,
                        p = p,
                        tint = p.muted,
                        onClick = onRemove
                    )
                }
                DownloadStatus.FAILED, DownloadStatus.CANCELED -> {
                    SmallActionPill(
                        label = if (isEn) "Retry" else "Tekrar Dene",
                        icon = Icons.Rounded.Refresh,
                        p = p,
                        tint = p.sakura,
                        onClick = onRetry
                    )
                    Spacer(Modifier.weight(1f))
                    SmallActionPill(
                        label = "",
                        icon = Icons.Rounded.Delete,
                        p = p,
                        tint = p.muted,
                        onClick = onRemove
                    )
                }
            }
        }
    }
}

@Composable
private fun SettingsTab(
    state: UiState,
    p: KurumiPalette,
    isEn: Boolean,
    context: Context,
    onPickFolder: () -> Unit,
    onOpenCookieLogin: (CookieStore.SiteTarget) -> Unit
) {
    val scroll = rememberScrollState()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(scroll)
            .padding(horizontal = 16.dp, vertical = 6.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Built-in WARP Proxy (In-App SOCKS5 — zero VPN permission required)
        KurumiCard(p = p) {
            Text(
                text = if (isEn) "BUILT-IN CLOUDFLARE WARP PROXY" else "DAHİLİ CLOUDFLARE WARP PROXY",
                fontFamily = DmMonoFont,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(6.dp))
            Text(
                text = when {
                    state.warpConnected -> if (state.warpExitInfo.isNotBlank()) "${state.warpStatus} · ${state.warpExitInfo}" else state.warpStatus
                    state.warpConnecting -> state.warpStatus.ifBlank { if (isEn) "Connecting..." else "Bağlanıyor..." }
                    state.warpStatus.isNotBlank() -> state.warpStatus
                    else -> if (isEn) "Off (in-app SOCKS5 for restricted Wi-Fi / anime sites)" else "Kapalı (okul/yurt ağı ve anime siteleri için uygulama içi SOCKS5)"
                },
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.Bold,
                fontSize = 13.sp,
                color = if (state.warpConnected) p.success else p.ink
            )
            Spacer(Modifier.height(10.dp))
            Button(
                onClick = { DownloadRepository.toggleWarp() },
                shape = RoundedCornerShape(12.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = if (state.warpConnected) p.insetBg else p.sakura,
                    contentColor = if (state.warpConnected) p.ink else p.sakuraInk
                ),
                modifier = Modifier.fillMaxWidth()
            ) {
                if (state.warpConnecting) {
                    CircularProgressIndicator(color = p.sakuraInk, strokeWidth = 2.dp, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(8.dp))
                }
                Text(
                    text = when {
                        state.warpConnected -> if (isEn) "Disconnect WARP" else "WARP Proxy'yi Kapat"
                        state.warpConnecting -> if (isEn) "Connecting..." else "Bağlanıyor..."
                        else -> if (isEn) "Enable WARP Proxy" else "WARP Proxy'yi Aç"
                    },
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 13.sp
                )
            }
        }

        // Default Quality
        KurumiCard(p = p) {
            Text(
                text = if (isEn) "DEFAULT QUALITY" else "VARSAYILAN KALİTE",
                fontFamily = DmMonoFont,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(8.dp))
            Row(
                modifier = Modifier.horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                DownloadQuality.entries.forEach { q ->
                    val selected = q == state.defaultQuality
                    Surface(
                        shape = RoundedCornerShape(10.dp),
                        color = if (selected) p.pillActiveBg else p.pillIdleBg,
                        border = BorderStroke(1.dp, if (selected) p.pillActiveBg else p.cardBorder),
                        modifier = Modifier
                            .clip(RoundedCornerShape(10.dp))
                            .clickable { DownloadRepository.setDefaultQuality(q) }
                    ) {
                        Text(
                            text = q.shortLabel,
                            fontFamily = MPlusRounded,
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.sp,
                            color = if (selected) p.pillActiveFg else p.pillIdleFg,
                            modifier = Modifier.padding(horizontal = 12.dp, vertical = 7.dp)
                        )
                    }
                }
            }
        }

        // yt-dlp Engine Update
        KurumiCard(p = p) {
            Text(
                text = if (isEn) "DOWNLOAD ENGINE (yt-dlp + FFmpeg)" else "İNDİRME MOTORU (yt-dlp + FFmpeg)",
                fontFamily = DmMonoFont,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(6.dp))
            Text(
                text = if (state.ytDlpVersion.isNotBlank()) {
                    "yt-dlp ${state.ytDlpVersion}"
                } else {
                    if (isEn) "Bundled yt-dlp & FFmpeg" else "Gömülü yt-dlp ve FFmpeg"
                },
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.Bold,
                fontSize = 14.sp,
                color = p.ink
            )
            Spacer(Modifier.height(4.dp))
            Text(
                text = if (isEn) {
                    "Update yt-dlp directly inside the app if YouTube, TikTok, or Instagram changes their API."
                } else {
                    "YouTube, TikTok veya Instagram değişiklik yaparsa yt-dlp motorunu buradan tek tıkla güncelleyebilirsin."
                },
                fontFamily = MPlusRounded,
                fontSize = 12.sp,
                color = p.muted,
                lineHeight = 17.sp
            )
            Spacer(Modifier.height(10.dp))
            Button(
                onClick = { DownloadRepository.updateYtDlp() },
                enabled = !state.isUpdatingYtDlp && state.engineReady,
                shape = RoundedCornerShape(12.dp),
                colors = ButtonDefaults.buttonColors(containerColor = p.sakura, contentColor = p.sakuraInk),
                modifier = Modifier.fillMaxWidth()
            ) {
                if (state.isUpdatingYtDlp) {
                    CircularProgressIndicator(color = p.sakuraInk, strokeWidth = 2.dp, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(8.dp))
                }
                Text(
                    text = if (state.isUpdatingYtDlp) {
                        if (isEn) "Updating..." else "Güncelleniyor..."
                    } else {
                        if (isEn) "Update yt-dlp" else "yt-dlp Güncelle"
                    },
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 13.sp
                )
            }
            state.ytDlpUpdateMessage?.let { msg ->
                Spacer(Modifier.height(8.dp))
                Text(
                    text = msg,
                    fontFamily = MPlusRounded,
                    fontSize = 12.sp,
                    color = p.muted
                )
            }
        }

        // App Updates (GitHub)
        KurumiCard(p = p) {
            Text(
                text = if (isEn) "APP UPDATES" else "UYGULAMA GÜNCELLEMELERİ",
                fontFamily = DmMonoFont,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(6.dp))
            Text(
                text = "YuYuInstaller Android · v${DownloadRepository.CURRENT_VERSION}",
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.Bold,
                fontSize = 14.sp,
                color = p.ink
            )
            Spacer(Modifier.height(10.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedButton(
                    onClick = { DownloadRepository.checkAppRelease() },
                    enabled = !state.isCheckingRelease,
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, p.cardBorder),
                    modifier = Modifier.weight(1f)
                ) {
                    Text(
                        text = if (state.isCheckingRelease) {
                            if (isEn) "Checking..." else "Kontrol ediliyor..."
                        } else {
                            if (isEn) "Check Updates" else "Güncelleme Kontrol Et"
                        },
                        fontFamily = MPlusRounded,
                        fontWeight = FontWeight.Bold,
                        fontSize = 12.sp,
                        color = p.ink
                    )
                }
                if (!state.latestReleaseUrl.isNullOrBlank()) {
                    Button(
                        onClick = {
                            runCatching {
                                context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(state.latestReleaseUrl)))
                            }
                        },
                        shape = RoundedCornerShape(12.dp),
                        colors = ButtonDefaults.buttonColors(containerColor = p.sakura, contentColor = p.sakuraInk)
                    ) {
                        Text(
                            text = "GitHub",
                            fontFamily = MPlusRounded,
                            fontWeight = FontWeight.ExtraBold,
                            fontSize = 12.sp
                        )
                    }
                }
            }
            state.releaseStatusMessage?.let { msg ->
                Spacer(Modifier.height(8.dp))
                Text(
                    text = msg,
                    fontFamily = MPlusRounded,
                    fontSize = 12.sp,
                    color = p.muted
                )
            }
        }

        // Storage / Custom Folder Picker
        KurumiCard(p = p) {
            Text(
                text = if (isEn) "SAVE FOLDER" else "KAYIT KLASÖRÜ",
                fontFamily = DmMonoFont,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(6.dp))
            Text(
                text = state.customFolderDisplay.ifBlank {
                    if (isEn) {
                        "Default: Movies/YuYuInstaller & Music/YuYuInstaller"
                    } else {
                        "Varsayılan: Movies/YuYuInstaller & Music/YuYuInstaller"
                    }
                },
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.Bold,
                fontSize = 13.sp,
                color = p.ink
            )
            Spacer(Modifier.height(10.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(
                    onClick = onPickFolder,
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = p.sakura, contentColor = p.sakuraInk),
                    modifier = Modifier.weight(1f)
                ) {
                    Text(
                        text = if (isEn) "Choose Folder" else "Klasör Seç",
                        fontFamily = MPlusRounded,
                        fontWeight = FontWeight.ExtraBold,
                        fontSize = 12.sp
                    )
                }
                if (!state.customFolderUri.isNullOrBlank()) {
                    OutlinedButton(
                        onClick = { DownloadRepository.setCustomFolderUri(null) },
                        shape = RoundedCornerShape(12.dp),
                        border = BorderStroke(1.dp, p.cardBorder)
                    ) {
                        Text(
                            text = if (isEn) "Reset" else "Varsayılan",
                            fontFamily = MPlusRounded,
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.sp,
                            color = p.ink
                        )
                    }
                }
            }
        }

        // In-App Cookie Sign-In (YouTube / Instagram / X)
        KurumiCard(p = p) {
            Text(
                text = if (isEn) "ACCOUNT SIGN-IN (COOKIES)" else "HESAP GİRİŞİ (ÇEREZLER)",
                fontFamily = DmMonoFont,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(6.dp))
            Text(
                text = if (state.hasCookies) {
                    if (isEn) "Local cookies active (${state.cookieCount})" else "Yerel çerezler aktif (${state.cookieCount})"
                } else {
                    if (isEn) "Not signed in (needed on Eduroam / VPN for YouTube)" else "Giriş yapılmadı (Eduroam / VPN'de YouTube için önerilir)"
                },
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.Bold,
                fontSize = 13.sp,
                color = if (state.hasCookies) p.success else p.ink
            )
            Spacer(Modifier.height(4.dp))
            Text(
                text = if (isEn) {
                    "Cookies stay strictly on your device and are never uploaded anywhere."
                } else {
                    "Çerezler yalnızca cihazında yerel olarak saklanır, hiçbir yere gönderilmez."
                },
                fontFamily = MPlusRounded,
                fontSize = 11.sp,
                color = p.muted
            )
            Spacer(Modifier.height(10.dp))
            Row(
                modifier = Modifier.horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                CookieStore.sites.forEach { site ->
                    OutlinedButton(
                        onClick = { onOpenCookieLogin(site) },
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, p.cardBorder),
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp)
                    ) {
                        Text(
                            text = site.label,
                            fontFamily = MPlusRounded,
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.sp,
                            color = p.ink
                        )
                    }
                }
            }
            if (state.hasCookies) {
                Spacer(Modifier.height(8.dp))
                OutlinedButton(
                    onClick = {
                        DownloadRepository.clearCookies()
                        Toast.makeText(
                            context,
                            if (isEn) "Cookies cleared" else "Çerezler temizlendi",
                            Toast.LENGTH_SHORT
                        ).show()
                    },
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, p.error.copy(alpha = 0.6f)),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text(
                        text = if (isEn) "Clear Saved Cookies" else "Kayıtlı Çerezleri Temizle",
                        fontFamily = MPlusRounded,
                        fontWeight = FontWeight.Bold,
                        fontSize = 12.sp,
                        color = p.error
                    )
                }
            }
        }

        Spacer(Modifier.height(8.dp))
    }
}

@Composable
private fun BottomNavBar(
    selectedTab: Int,
    activeCount: Int,
    p: KurumiPalette,
    isEn: Boolean,
    onSelect: (Int) -> Unit
) {
    Surface(
        color = p.cardBg,
        border = BorderStroke(1.dp, p.cardBorder),
        shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp),
        modifier = Modifier.fillMaxWidth()
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            NavPill(
                label = if (isEn) "Download" else "İndir",
                selected = selectedTab == 0,
                badge = 0,
                p = p,
                modifier = Modifier.weight(1f),
                onClick = { onSelect(0) }
            )
            NavPill(
                label = if (isEn) "Queue" else "Kuyruk",
                selected = selectedTab == 1,
                badge = activeCount,
                p = p,
                modifier = Modifier.weight(1f),
                onClick = { onSelect(1) }
            )
            NavPill(
                label = if (isEn) "Settings" else "Ayarlar",
                selected = selectedTab == 2,
                badge = 0,
                p = p,
                modifier = Modifier.weight(1f),
                onClick = { onSelect(2) }
            )
        }
    }
}

@Composable
private fun NavPill(
    label: String,
    selected: Boolean,
    badge: Int,
    p: KurumiPalette,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    val bg by animateColorAsState(
        if (selected) p.sakura else Color.Transparent,
        tween(160),
        label = "navBg"
    )
    val fg by animateColorAsState(
        if (selected) p.sakuraInk else p.muted,
        tween(160),
        label = "navFg"
    )
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(12.dp))
            .background(bg)
            .clickable(onClick = onClick)
            .padding(vertical = 10.dp),
        contentAlignment = Alignment.Center
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Text(
                text = label,
                fontFamily = MPlusRounded,
                fontWeight = if (selected) FontWeight.ExtraBold else FontWeight.Bold,
                fontSize = 13.sp,
                color = fg
            )
            if (badge > 0) {
                Surface(
                    shape = CircleShape,
                    color = if (selected) p.sakuraInk else p.sakura
                ) {
                    Text(
                        text = badge.toString(),
                        fontFamily = DmMonoFont,
                        fontSize = 10.sp,
                        color = if (selected) p.sakura else p.sakuraInk,
                        modifier = Modifier.padding(horizontal = 6.dp, vertical = 1.dp)
                    )
                }
            }
        }
    }
}

@Composable
private fun KurumiCard(
    p: KurumiPalette,
    content: @Composable () -> Unit
) {
    Surface(
        shape = RoundedCornerShape(18.dp),
        color = p.cardBg,
        border = BorderStroke(1.5.dp, p.cardBorder),
        modifier = Modifier.fillMaxWidth()
    ) {
        Column(modifier = Modifier.padding(14.dp)) {
            content()
        }
    }
}

@Composable
private fun QuickChip(
    label: String,
    p: KurumiPalette,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Surface(
        shape = RoundedCornerShape(10.dp),
        color = p.insetBg,
        border = BorderStroke(1.dp, p.cardBorder),
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .clickable(onClick = onClick)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.Center
        ) {
            Icon(Icons.Rounded.Check, contentDescription = null, tint = p.sakura, modifier = Modifier.size(14.dp))
            Spacer(Modifier.width(5.dp))
            Text(
                text = label,
                fontFamily = MPlusRounded,
                fontWeight = FontWeight.Bold,
                fontSize = 12.sp,
                color = p.ink,
                maxLines = 1
            )
        }
    }
}

@Composable
private fun SmallActionPill(
    label: String,
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    p: KurumiPalette,
    tint: Color,
    onClick: () -> Unit
) {
    Surface(
        shape = RoundedCornerShape(9.dp),
        color = p.insetBg,
        border = BorderStroke(1.dp, p.cardBorder.copy(alpha = 0.6f)),
        modifier = Modifier
            .clip(RoundedCornerShape(9.dp))
            .clickable(onClick = onClick)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(5.dp)
        ) {
            Icon(icon, contentDescription = label, tint = tint, modifier = Modifier.size(15.dp))
            if (label.isNotEmpty()) {
                Text(
                    text = label,
                    fontFamily = MPlusRounded,
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.sp,
                    color = tint
                )
            }
        }
    }
}

private fun readClipboard(context: Context): String {
    val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager ?: return ""
    val clip: ClipData = cm.primaryClip ?: return ""
    if (clip.itemCount <= 0) return ""
    return clip.getItemAt(0)?.coerceToText(context)?.toString().orEmpty().trim()
}

private fun openMediaUri(context: Context, task: DownloadTask, isEn: Boolean) {
    val uriStr = task.outputUriString ?: return
    val uri = Uri.parse(uriStr)
    val intent = Intent(Intent.ACTION_VIEW).apply {
        setDataAndType(uri, task.mimeType ?: if (task.quality.isAudio) "audio/*" else "video/*")
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    runCatching { context.startActivity(intent) }.onFailure {
        Toast.makeText(
            context,
            if (isEn) "No app found to open this file" else "Bu dosyayı açacak uygulama bulunamadı",
            Toast.LENGTH_SHORT
        ).show()
    }
}

private fun shareMediaUri(context: Context, task: DownloadTask) {
    val uriStr = task.outputUriString ?: return
    val uri = Uri.parse(uriStr)
    val intent = Intent(Intent.ACTION_SEND).apply {
        type = task.mimeType ?: if (task.quality.isAudio) "audio/*" else "video/*"
        putExtra(Intent.EXTRA_STREAM, uri)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    runCatching { context.startActivity(Intent.createChooser(intent, task.fileName)) }
}

private fun formatDuration(totalSec: Int): String {
    val h = totalSec / 3600
    val m = (totalSec % 3600) / 60
    val s = totalSec % 60
    return if (h > 0) "%d:%02d:%02d".format(h, m, s) else "%d:%02d".format(m, s)
}

private fun formatSize(bytes: Long): String {
    val mb = bytes / (1024.0 * 1024.0)
    return if (mb >= 1.0) "%.1f MB".format(mb) else "${bytes / 1024} KB"
}
