import QtQuick
import QtQuick.Controls
import YuYuInstaller

Item {
    id: root

    Flickable {
        anchors.fill: parent
        anchors.margins: 28
        contentHeight: contentCol.height + 40
        clip: true

        Column {
            id: contentCol
            width: Math.min(parent.width, 760)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 24

            Column {
                spacing: 4
                Text {
                    text: I18n.t("updateSection")
                    color: Theme.textPrimary
                    font.pixelSize: 22
                    font.family: Theme.fontFamily
                    font.weight: Font.Bold
                }
                Text {
                    text: I18n.t("updateSubtitle")
                    color: Theme.textSecondary
                    font.pixelSize: 13
                    font.family: Theme.fontFamily
                }
            }

            Rectangle {
                width: parent.width
                implicitHeight: updateCardCol.implicitHeight + 40
                radius: Theme.radiusLg
                color: Theme.bgCard
                border.color: (typeof updateManager !== "undefined" && updateManager.updateAvailable) ? Theme.accent : Theme.borderDim
                border.width: (typeof updateManager !== "undefined" && updateManager.updateAvailable) ? 2 : 1

                Column {
                    id: updateCardCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 14

                    Row {
                        spacing: 8

                        Item {
                            width: 12; height: 12
                            anchors.verticalCenter: parent.verticalCenter

                            Rectangle {
                                anchors.centerIn: parent
                                width: 12; height: 12; radius: 6
                                color: Theme.accent
                                opacity: 0.35
                                visible: (typeof updateManager !== "undefined" && updateManager.updateAvailable)
                                SequentialAnimation on scale {
                                    running: (typeof updateManager !== "undefined" && updateManager.updateAvailable)
                                    loops: Animation.Infinite
                                    NumberAnimation { from: 0.8; to: 1.4; duration: 1000; easing.type: Easing.InOutQuad }
                                    NumberAnimation { from: 1.4; to: 0.8; duration: 1000; easing.type: Easing.InOutQuad }
                                }
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: 6; height: 6; radius: 3
                                color: Theme.accent
                            }
                        }

                        Text {
                            text: I18n.t("updateSection")
                            color: Theme.textPrimary
                            font.pixelSize: 14
                            font.family: Theme.fontFamily
                            font.weight: Font.DemiBold
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Text {
                            text: "• " + I18n.t("updateSubtitle")
                            color: Theme.textMuted
                            font.pixelSize: 11
                            font.family: Theme.fontFamily
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    Row {
                        width: parent.width
                        spacing: 12

                        Rectangle {
                            height: 42
                            width: parent.width - 150
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Row {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 10
                                anchors.verticalCenter: parent.verticalCenter

                                Text {
                                    text: I18n.t("currentVersionLabel") + ": v" + ((typeof updateManager !== "undefined") ? updateManager.currentVersion : "1.0.0")
                                    color: Theme.textPrimary
                                    font.pixelSize: 12
                                    font.family: Theme.fontFamily
                                    font.weight: Font.DemiBold
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                Rectangle {
                                    width: 1; height: 16
                                    color: Theme.borderDim
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                Text {
                                    text: (typeof updateManager !== "undefined") ? updateManager.statusMessage : ""
                                    color: (typeof updateManager !== "undefined" && updateManager.updateAvailable) ? Theme.accent : Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideRight
                                    width: parent.width - 180
                                }
                            }
                        }

                        Rectangle {
                            width: 142
                            height: 42
                            radius: 21
                            scale: checkBtnMouse.pressed ? 0.95 : (checkBtnMouse.containsMouse ? 1.04 : 1.0)
                            Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutQuad } }
                            Behavior on color { ColorAnimation { duration: 150 } }
                            Behavior on border.color { ColorAnimation { duration: 150 } }

                            color: {
                                if (typeof updateManager === "undefined") return Theme.bgElevated
                                if (updateManager.downloading) return Theme.bgElevated
                                if (updateManager.updateAvailable) return Theme.accent
                                if (checkBtnMouse.containsMouse) return "#25ffffff"
                                return Theme.bgElevated
                            }
                            border.color: {
                                if (typeof updateManager === "undefined") return Theme.borderDim
                                if (updateManager.updateAvailable) return Theme.accentHover
                                if (checkBtnMouse.containsMouse) return Theme.accent
                                return Theme.borderDim
                            }
                            border.width: 1

                            MouseArea {
                                id: checkBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                enabled: (typeof updateManager !== "undefined" && !updateManager.checking && !updateManager.downloading)
                                onClicked: {
                                    if (updateManager.updateAvailable) {
                                        updateManager.startDownloadAndInstall()
                                    } else {
                                        updateManager.checkForUpdates(false)
                                    }
                                }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: {
                                    if (typeof updateManager === "undefined") return I18n.t("checkUpdatesBtn")
                                    if (updateManager.checking) return I18n.t("checkingUpdates")
                                    if (updateManager.downloading) return updateManager.downloadProgress + "%"
                                    if (updateManager.updateAvailable) return I18n.t("downloadAndInstallBtn")
                                    return I18n.t("checkUpdatesBtn")
                                }
                                color: (typeof updateManager !== "undefined" && updateManager.updateAvailable && !updateManager.downloading) ? "#07090e" : Theme.textPrimary
                                font.pixelSize: 11
                                font.family: Theme.fontFamily
                                font.weight: Font.Bold
                            }
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 6
                        visible: (typeof updateManager !== "undefined" && updateManager.downloading)

                        Row {
                            width: parent.width
                            Text {
                                text: I18n.t("downloadingUpdate")
                                color: Theme.accent
                                font.pixelSize: 11
                                font.family: Theme.fontFamily
                            }
                            Item { width: parent.width - 200; height: 1 }
                            Text {
                                text: (typeof updateManager !== "undefined") ? (updateManager.downloadProgress + "%") : "0%"
                                color: Theme.textPrimary
                                font.pixelSize: 11
                                font.family: Theme.fontFamily
                                font.weight: Font.Bold
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 6
                            radius: 3
                            color: Theme.bgInput
                            clip: true

                            Rectangle {
                                height: parent.height
                                width: (typeof updateManager !== "undefined") ? (parent.width * (updateManager.downloadProgress / 100.0)) : 0
                                radius: 3
                                color: Theme.accent
                            }
                        }
                    }

                    Rectangle {
                        width: parent.width
                        implicitHeight: Math.min(notesText.implicitHeight + 16, 120)
                        radius: Theme.radiusMd
                        color: Theme.bgInput
                        border.color: Theme.borderDim
                        border.width: 1
                        clip: true
                        visible: (typeof updateManager !== "undefined" && updateManager.updateAvailable && updateManager.releaseNotes.length > 0)

                        Text {
                            id: notesText
                            anchors.fill: parent
                            anchors.margins: 10
                            text: (typeof updateManager !== "undefined") ? updateManager.releaseNotes : ""
                            color: Theme.textSecondary
                            font.pixelSize: 11
                            font.family: Theme.fontFamily
                            wrapMode: Text.WordWrap
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            Rectangle {
                width: parent.width
                implicitHeight: changelogCol.implicitHeight + 40
                radius: Theme.radiusLg
                color: Theme.bgCard
                border.color: Theme.borderDim
                border.width: 1

                Column {
                    id: changelogCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 14

                    Row {
                        spacing: 8
                        Rectangle {
                            width: 6; height: 6; radius: 3
                            color: Theme.accent
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            text: I18n.t("updateLogTitle")
                            color: Theme.textPrimary
                            font.pixelSize: 14
                            font.family: Theme.fontFamily
                            font.weight: Font.DemiBold
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            text: "• " + I18n.t("updateLogSubtitle")
                            color: Theme.textMuted
                            font.pixelSize: 11
                            font.family: Theme.fontFamily
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    Rectangle {
                        width: parent.width
                        implicitHeight: remoteNotesCol.implicitHeight + 20
                        radius: Theme.radiusMd
                        color: Theme.bgInput
                        border.color: Theme.accent
                        border.width: 1
                        visible: (typeof updateManager !== "undefined" && updateManager.releaseNotes.length > 0)

                        Column {
                            id: remoteNotesCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 6

                            Row {
                                spacing: 6
                                Rectangle {
                                    width: 46; height: 18; radius: 4
                                    color: Theme.accent
                                    Text {
                                        anchors.centerIn: parent
                                        text: (typeof updateManager !== "undefined" && updateManager.latestVersion.length > 0) ? updateManager.latestVersion : "LATEST"
                                        color: "#07090e"
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }
                                }
                                Text {
                                    text: "GitHub Notes"
                                    color: Theme.textPrimary
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }

                            Text {
                                width: parent.width
                                text: (typeof updateManager !== "undefined") ? updateManager.releaseNotes : ""
                                color: Theme.textSecondary
                                font.pixelSize: 11
                                font.family: Theme.fontFamily
                                wrapMode: Text.WordWrap
                            }
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 10

                        Rectangle {
                            width: parent.width
                            implicitHeight: log131Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log131Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.accent
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.3.1"
                                            color: "#07090e"
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                    Rectangle {
                                        width: 54; height: 18; radius: 9
                                        color: "#162338"
                                        border.color: Theme.accent
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "CURRENT"
                                            color: Theme.accent
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: I18n.language === "tr"
                                          ? "• Spotify Çalma Listesi & Albüm İndirme: Spotify playlist ve albüm linkleri yapıştırıldığında tüm şarkılar seçim listesiyle açılır, tek tek veya toplu halde MP3 (320k) / M4A olarak indirilebilir\n• Desteklenen Platformlar Paneli: Ayarlar → Tanılama & Hakkında kartına 27 platformun canlı durum göstergesi (yeşil/kırmızı nokta), tek tıkla siteye gitme ve canlı erişim testi eklendi"
                                          : (I18n.language === "uk"
                                             ? "• Плейлисти та альбоми Spotify: Вставляйте посилання на плейлисти або альбоми Spotify, вибирайте окремі треки або всі одразу для завантаження у MP3 (320k) / M4A\n• Панель підтримуваних платформ: Додано 27 платформ з живим індикатором доступності (зелений/червоний) та переходом по кліку"
                                             : "• Spotify Playlist & Album Batch Download: Paste any Spotify playlist or album URL to pick individual tracks or download the entire list in MP3 (320k) / M4A\n• Supported Platforms Status Grid: Added 27 supported platforms directly inside Diagnostics & About with live green/red status dots, one-click site links, and live connectivity test")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log130Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log130Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.borderBright
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.3.0"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: I18n.language === "tr"
                                          ? "• DNS/Ağ Kesintisinde Otomatik Yeniden Bağlanma: DNS git-gel yaptığında 'Resuming...' durumunda sonsuza kadar takılma sorunu çözüldü; ölü soketler ve DNS önbelleği temizlenip indirme kaldığı yerden otomatik devam eder\n• Failed İndirme Koruması: 'Tamamlananları Temizle' butonuna basıldığında başarısız (Failed) indirmeler artık kuyruktan silinmez, tek tıkla yeniden başlatılabilir\n• Native Üst Bar & Aero Snap: Üst çubuktan sürükleyerek tam ekran yapma, kenar boyutlandırma, tam ekrandan küçültüp geri açma ve görev çubuğu hizalaması tamamen düzeltildi"
                                          : (I18n.language === "uk"
                                             ? "• Автоперепідключення при збої DNS/мережі: Виправлено зависання у стані 'Resuming...'; кеш DNS та завислі сокети очищуються, а завантаження автоматично продовжується\n• Захист невдалих завантажень: Кнопка 'Очистити завершені' більше не видаляє елементи зі статусом Failed\n• Нативна верхня панель і Aero Snap: Виправлено розгортання перетягуванням, зміну розміру за краї та відновлення повноекранного стану після згортання"
                                             : "• Auto-Reconnect on DNS/Network Flicker: Fixed permanent 'Resuming...' hangs in both HTTP and yt-dlp downloaders by clearing stale DNS/connection caches, adding inactivity watchdogs, and auto-retrying seamlessly\n• Preserve Failed Queue Items: 'Clear Completed' no longer removes Failed items so batch downloads can be retried easily\n• Native Title Bar & Aero Snap: Added native Windows Aero Snap, smooth edge resizing, taskbar-safe maximize, and maximized state restoration after minimize")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log129Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log129Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.borderBright
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.9"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: I18n.language === "tr"
                                          ? "• Yeni Anime Platformları: AniArşiv (aniarsiv.com), HiAnimes (hianimes.se / ZokoAnime) ve TürkAnime TV (turkanime.to) dizi ve bölüm çözümleyici desteği eklendi\n• Uqload & PlayMogo Çözümleyici: TürkAnime TV üzerinde Uqload (Dean Edwards JS açıcı ile doğrudan 1080p HLS) desteği, DoodStream -> PlayMogo yönlendirme düzeltmesi ve alternatif kaynaklara otomatik geçiş eklendi\n• Çok Kanallı HLS Ses Birleştirme: Ayrı ses izine sahip HLS (.m3u8) akışlarında video ve yüksek kaliteli ses akışının otomatik birleştirilmesi sağlandı"
                                          : (I18n.language === "uk"
                                             ? "• Нові аніме-платформи: Додано підтримку серіалів та епізодів AniArşiv (aniarsiv.com), HiAnimes (hianimes.se / ZokoAnime) та TürkAnime TV (turkanime.to)\n• Підтримка Uqload та PlayMogo: Додано розпакувальник Uqload 1080p HLS, виправлено перенаправлення DoodStream -> PlayMogo та автоматичне перемикання між дзеркалами\n• Багатопотокове аудіо HLS: Автоматичне об'єднання окремих відео- та аудіодоріжок для потоків HLS (.m3u8)"
                                             : "• New Anime Platforms: Added series and episode resolver support for AniArşiv (aniarsiv.com), HiAnimes (hianimes.se / ZokoAnime), and TürkAnime TV (turkanime.to)\n• Uqload & PlayMogo Resolver: Added native Uqload Dean Edwards JS unpacker (1080p HLS), fixed DoodStream -> PlayMogo redirect handling, and added automatic mirror failover\n• Multi-Stream HLS Audio Muxing: Enabled automatic separate-audio HLS track merging for crystal-clear audio on demuxed streams")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log128Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log128Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: "#222c3c"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.8"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: I18n.language === "tr"
                                          ? "• Diziwatch & HLS İndirme Düzeltmesi: .m3u8 akışlarında 'Starting...' aşamasında takılmaya yol açan parça boyutu parametresi düzeltildi; manifest okunurken anlık bağlanma durumu ve tahmini dosya boyutu eklendi\n• Çoklu Sezon Taşma Düzeltmesi: 6-20+ sezonlu uzun dizilerde sezon butonlarının sola taşıp başlıkla çakışması engellendi; sezon butonları otomatik olarak düzenli alt şeride (Flow) taşınıyor\n• Oynatıcı & Hata Raporlama: NP_GATE proof-of-work korumalı oynatıcılarda erken hata bildirimi ve toplu bölüm çözümlemede çift deneme hatası giderildi"
                                          : (I18n.language === "uk"
                                             ? "• Виправлення HLS та Diziwatch: Усунуто зависання на 'Starting...' для потоків .m3u8, додано миттєвий статус підключення та коректний розрахунок приблизного розміру\n• Адаптивний вибір сезонів: Для серіалів із великою кількістю сезонів (6-20+) кнопки сезонів автоматично переносяться в акуратну сітку без накладання на заголовок\n• Діагностика плеєрів: Додано зрозуміле сповіщення про захист NP_GATE та усунуто повторний запит при помилці розпізнавання серії"
                                             : "• Diziwatch & HLS Stall Fix: Removed chunk-size throttling on HLS (.m3u8) streams causing downloads to stall on 'Starting...', added instant connecting feedback and decimal size-estimate parsing\n• Multi-Season Layout Fix: Fixed season selector overflow on 6-20+ season series by automatically wrapping season pills into a clean Flow strip below the header\n• Player & Error Diagnostics: Added clear detection for NP_GATE proof-of-work protected players and prevented duplicate episode-resolution retries")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log127Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log127Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: "#222c3c"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.7"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: I18n.language === "tr"
                                          ? "• Çoklu Anime Bölüm & Sezon Seçici: SonAnime, OpenAnime, Animecix ve Diziwatch linklerinde tüm sezon ve bölümleri otomatik algılayan tiklenebilir bölüm ızgarası eklendi\n• Dinamik Sezon Butonları (S1 / S2 / S3): Çok sezonlu animelerde tek tıkla istediğiniz sezonun tüm bölümlerini seçme özelliği getirildi\n• Akıllı Toplu İndirme Kuyruğu: Seçilen bölümleri tek tıkla kuyruğa ekleyip sıra geldiğinde otomatik çözümleyerek (auto-resolve) indiren toplu kuyruk motoru"
                                          : (I18n.language === "uk"
                                             ? "• Вибір сезонів та серій аніме: Додано сітку вибору всіх доступних серій для SonAnime, OpenAnime, Animecix та Diziwatch\n• Динамічні кнопки сезонів (S1 / S2 / S3): Швидкий вибір усіх серій потрібного сезону одним кліком\n• Пакетне завантаження: Автоматичне додавання вибраних серій у чергу та фонове розпізнавання потоків"
                                             : "• Multi-Episode & Season Selector: Interactive checkbox grid automatically listing all seasons and episodes on SonAnime, OpenAnime, Animecix and Diziwatch\n• Dynamic Season Buttons (S1 / S2 / S3): One-click full season selection for multi-season anime series\n• Smart Batch Queue Engine: Queues all checked episodes at once and automatically resolves episode streams on the fly")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log126Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log126Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: "#222c3c"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.6"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: I18n.language === "tr"
                                          ? "• Yenilenen Arayüz & Morph Sidebar: Ayarlar sayfası gruplu listeye, Proxy sayfası tekil ana kontrol kartına ve 3'lü özellik ızgarasına dönüştürüldü; sol menüye Morph & Tilt animasyonu eklendi\n• 60 FPS GPU Video Motoru: Arka plan videosu ayrı bir worker thread ve doğrudan GPU texture (QSGImageNode) üzerine taşınarak sayfa kaydırma takılmaları ve açılış gecikmesi sıfırlandı\n• Performans & Boyut Optimizasyonu: Gecikmeli sayfa yükleme (Loader), YouTube JPG kapak düzeltmesi ve MSVC /LTCG derleyici optimizasyonu ile kurulum boyutu küçültüldü"
                                          : (I18n.language === "uk"
                                             ? "• Оновлений інтерфейс та Morph Sidebar: Налаштування перероблено на груповий список, сторінку проксі об'єднано в єдину картку керування, додано анімацію Morph & Tilt\n• 60 FPS GPU Відео-рушій: Фонове відео перенесено в окремий потік із прямим рендерингом через GPU-текстуру (QSGImageNode) для ідеально плавної прокрутки\n• Оптимізація продуктивності: Відкладене завантаження сторінок (Loader), виправлення YouTube JPG обкладинок та оптимізація компілятора MSVC /LTCG"
                                             : "• Redesigned UI & Morph Sidebar: Grouped Settings layout, unified Proxy hero card with 3-column architecture grid, and Morph & Tilt sidebar animations\n• 60 FPS GPU Video Engine: Offloaded video decoding to a worker thread with direct QSGImageNode GPU texture rendering for zero scroll stutter and instant frame #1 startup\n• Performance & Size Optimization: Lazy-loaded views via Loader, YouTube JPG thumbnail fix, and MSVC /LTCG whole-program optimization")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log125Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log125Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: "#222c3c"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.5"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: I18n.language === "tr"
                                          ? "• Cloudflare WARP MASQUE (TCP 443): Eduroam, üniversite ve yurt ağlarındaki engelleri aşan yerleşik tünel motoru (usque) entegrasyonu\n• Sadeleştirilmiş Proxy & Gizlilik Arayüzü: Çalışmayan genel proxy modları kaldırılarak tek tıkla izole Cloudflare WARP tünel kontrolü sağlandı\n• Arayüz İyileştirmeleri: Ayarlar ve proxy sayfalarındaki emojiler temizlendi, modern sistem ikonlarıyla yenilendi\n• Otomatik Güncelleme Optimizasyonu: Dahili sürüm denetimi ve tünel durum bildirimleri güncellendi"
                                          : (I18n.language === "uk"
                                             ? "• Cloudflare WARP MASQUE (TCP 443): Інтеграція нового рушія тунелювання (usque) для обходу блокувань у мережах eduroam та університетах\n• Спрощений інтерфейс Proxy & Privacy: Видалено неробочі загальнодоступні проксі на користь швидкого ізольованого тунелю Cloudflare WARP\n• Оновлення інтерфейсу: Очищено емодзі в налаштуваннях та замінено на сучасні системні іконки\n• Оптимізація оновлень: Оновлено внутрішню перевірку версій та повідомлення про стан тунелю"
                                             : "• Cloudflare WARP MASQUE (TCP 443): Integrated new tunnel engine (usque) overcoming strict campus/eduroam firewall restrictions\n• Streamlined Proxy & Privacy Interface: Removed dysfunctional public proxies in favor of an instant, isolated one-click Cloudflare WARP tunnel\n• UI Refinements: Cleaned up emojis across settings and proxy views, replacing with modern sleek vector icons\n• Versioning & Diagnostics: Upgraded in-app update checks and live connection diagnostics")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log124Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log124Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: "#222c3c"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.4"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log124_1") + "\n• " + I18n.t("log124_2") + "\n• " + I18n.t("log124_3") + "\n• " + I18n.t("log124_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log123Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log123Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.3"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log123_1") + "\n• " + I18n.t("log123_2") + "\n• " + I18n.t("log123_3") + "\n• " + I18n.t("log123_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log120Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log120Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.2.0"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log120_1") + "\n• " + I18n.t("log120_2") + "\n• " + I18n.t("log120_3") + "\n• " + I18n.t("log120_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log119Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log119Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.9"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log119_1") + "\n• " + I18n.t("log119_2") + "\n• " + I18n.t("log119_3") + "\n• " + I18n.t("log119_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log118Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log118Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.8"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log118_1") + "\n• " + I18n.t("log118_2") + "\n• " + I18n.t("log118_3")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log117Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log117Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.7"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log117_1") + "\n• " + I18n.t("log117_2") + "\n• " + I18n.t("log117_3") + "\n• " + I18n.t("log117_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log116Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log116Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.6"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log116_1") + "\n• " + I18n.t("log116_2") + "\n• " + I18n.t("log116_3") + "\n• " + I18n.t("log116_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log115Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log115Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.5"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log115_1") + "\n• " + I18n.t("log115_2") + "\n• " + I18n.t("log115_3") + "\n• " + I18n.t("log115_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log114Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log114Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.4"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log114_1") + "\n• " + I18n.t("log114_2") + "\n• " + I18n.t("log114_3") + "\n• " + I18n.t("log114_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log113Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log113Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.3"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log113_1") + "\n• " + I18n.t("log113_2") + "\n• " + I18n.t("log113_3") + "\n• " + I18n.t("log113_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log112Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log112Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.2"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log112_1") + "\n• " + I18n.t("log112_2") + "\n• " + I18n.t("log112_3") + "\n• " + I18n.t("log112_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log111Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log111Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.1"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log111_1") + "\n• " + I18n.t("log111_2") + "\n• " + I18n.t("log111_3") + "\n• " + I18n.t("log111_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log110Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log110Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.1.0"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log110_1") + "\n• " + I18n.t("log110_2") + "\n• " + I18n.t("log110_3") + "\n• " + I18n.t("log110_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log109Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log109Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.9"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log109_1") + "\n• " + I18n.t("log109_2") + "\n• " + I18n.t("log109_3") + "\n• " + I18n.t("log109_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log108Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log108Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.8"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log108_1") + "\n• " + I18n.t("log108_2") + "\n• " + I18n.t("log108_3") + "\n• " + I18n.t("log108_4")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log107Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log107Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.7"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log107_1") + "\n• " + I18n.t("log107_2") + "\n• " + I18n.t("log107_3")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log106Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log106Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.6"
                                            color: Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log106_1") + "\n• " + I18n.t("log106_2")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log105Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log105Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.5"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log105_1") + "\n• " + I18n.t("log105_2")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log104Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log104Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.4"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log104_1") + "\n• " + I18n.t("log104_2") + "\n• " + I18n.t("log104_3")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log103Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log103Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.3"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log103_1")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log102Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log102Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.2"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log102_1") + "\n• " + I18n.t("log102_2")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log101Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log101Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.1"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log101_1") + "\n• " + I18n.t("log101_2")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            implicitHeight: log100Col.implicitHeight + 20
                            radius: Theme.radiusMd
                            color: Theme.bgInput
                            border.color: Theme.borderDim
                            border.width: 1

                            Column {
                                id: log100Col
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 58; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: Theme.borderDim
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: "v1.0.0"
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width
                                    text: "• " + I18n.t("log100_1")
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: Theme.fontFamily
                                    lineHeight: 1.45
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
