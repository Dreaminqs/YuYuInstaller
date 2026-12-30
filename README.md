# YuYuInstaller

[Türkçe](#turkce) | [English](#english)

<a id="turkce"></a>

YuYuInstaller, modern ve yüksek performanslı bir Windows medya indirme ve dönüştürme yazılımıdır. 4K'ya kadar video indirme, tek tıkla 320 kbps MP3 dönüştürme, Spotify çalma listesi/albüm toplu indirme, dahili Cloudflare WARP tüneli ve akıcı bir anime arayüzü sunar.

> [!NOTE]
> **Otomatik Güncelleme:** Uygulamayı bir kez kurduktan sonra yeni sürümleri uygulama içindeki **Güncellemeler** sekmesinden tek tıkla otomatik olarak alabilirsiniz.

---

## Özellikler

- **Çoklu Platform (28+ Site):** YouTube, Instagram, TikTok, X/Twitter, Facebook, Reddit, Twitch, Spotify, SoundCloud, Bandcamp, AnimeciX, TürkAnime TV, TRAnimeİzle, HiAnimes, AniArşiv, SonAnime ve daha fazlası.
- **Spotify Çalma Listesi & Albüm İndirme:** Spotify şarkı, çalma listesi veya albüm linklerini yapıştırıp tüm parçaları tek tek veya toplu halde 320 kbps MP3 / M4A olarak indirin; çoklu sanatçı sadeleştirme, süre eşleştirme ve otomatik SoundCloud yedeği ile telifli/kaldırılmış parçaları bile bulun.
- **Yüksek Kalite Video & Ses:** 4K UHD, 2K QHD ve 1080p FHD video seçenekleri; indirmeden önce dosya adını düzenleyebilme ve FFmpeg ile 320 kbps MP3 ses ayıklama.
- **Akıllı Kuyruk & Otomatik Yeniden Bağlanma:** Maksimum 3 eşzamanlı indirme (RAM dostu) veya sıralı indirme modu, hız sınırı (MB/s), DNS/ağ kesintisinde otomatik yeniden bağlanma ve başarısız indirme koruması.
- **Dahili Proxy & Gizli Tünel:** Dahili Cloudflare WARP tüneli (usque), SOCKS5 ve HTTP proxy desteği ile okul/yurt ağlarında kesintisiz indirme.
- **Native Windows Arayüzü:** Aero Snap destekli çerçevesiz cam tasarım, 45fps donanım hızlandırmalı arka plan videosu (odak dışındayken otomatik durur) ve **Türkçe / İngilizce** dil desteği.

---

## Hızlı Başlangıç

1. [Releases](https://github.com/Dreaminqs/YuYuInstaller/releases/latest) sayfasından `YuYuInstaller_Setup.exe` dosyasını indirip kurun.
2. İndirmek istediğiniz video, anime veya Spotify linkini yapıştırıp **Analiz Et** butonuna basın.
3. Kaliteyi veya MP3/M4A seçeneğini belirleyip **İndirmeyi Başlat**'a tıklayın.

---

## Kaynak Koddan Derleme

```powershell
git clone https://github.com/Dreaminqs/YuYuInstaller.git
cd YuYuInstaller
.\build.bat        # Uygulamayı derler (MSVC + Qt 6 + Ninja)
.\deploy.bat       # Qt bağımlılıklarını hazırlar
.\make_setup.bat   # Kurulum paketini üretir (Inno Setup 6)
```

---

<a id="english"></a>

## English

YuYuInstaller is a high-performance Windows media downloader and audio converter built with modern C++20 and Qt 6. It offers up to 4K video downloads, 1-click 320 kbps MP3 extraction, Spotify playlist & album batch downloading, an integrated Cloudflare WARP tunnel, and a fluid dark anime interface.

> [!NOTE]
> **Auto-Update:** Once installed, updates can be installed with 1-click directly from the **Updates** tab.

### Features
- **Multi-Platform (28+ Sites):** YouTube, Instagram, TikTok, X/Twitter, Facebook, Reddit, Twitch, Spotify, SoundCloud, Bandcamp, AnimeciX, TürkAnime TV, TRAnimeİzle, HiAnimes, AniArşiv, SonAnime, and more.
- **Spotify Playlist & Album Batch Download:** Paste any Spotify track, playlist, or album URL to select individual tracks or batch-download the entire list as 320 kbps MP3 / M4A, complete with official studio audio scoring and automatic SoundCloud fallback.
- **High Resolution Video & Audio:** Up to 4K UHD, 2K QHD, and 1080p FHD video, editable filenames before download, and FFmpeg-powered 320 kbps MP3 extraction.
- **Smart Queue & Auto-Reconnect:** RAM-safe 3-way parallel or sequential download modes, MB/s speed limits, automatic DNS/network reconnect without losing progress, and failed-item preservation.
- **Built-in Proxy & Stealth Tunnel:** Integrated Cloudflare WARP tunnel (`usque`), SOCKS5, and HTTP proxy support for restricted campus/dormitory networks.
- **Native Windows UI:** Frameless glass UI with native Aero Snap, 45fps hardware-accelerated video background (auto-pauses when unfocused), and **English / Turkish** localization.

### Quick Start
1. Download and run `YuYuInstaller_Setup.exe` from [Releases](https://github.com/Dreaminqs/YuYuInstaller/releases/latest).
2. Paste a video, anime, or Spotify link and click **Analyze**.
3. Select your desired resolution or MP3/M4A format, then click **Start Download**.

### Build from Source
```powershell
git clone https://github.com/Dreaminqs/YuYuInstaller.git
cd YuYuInstaller
.\build.bat        # Compiles the application (MSVC + Qt 6 + Ninja)
.\deploy.bat       # Deploys Qt runtime binaries
.\make_setup.bat   # Packages the installer (Inno Setup 6)
```

[↑ Başa Dön / Back to Top](#yuyuinstaller)

---

## Lisans / License

Bu proje [MIT Lisansı](LICENSE) ile lisanslanmıştır.
