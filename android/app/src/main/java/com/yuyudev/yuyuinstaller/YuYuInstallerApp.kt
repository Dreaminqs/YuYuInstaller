package com.yuyudev.yuyuinstaller

import android.app.Application
import com.yuyudev.yuyuinstaller.state.DownloadRepository

class YuYuInstallerApp : Application() {
    override fun onCreate() {
        super.onCreate()
        DownloadRepository.init(this)
    }
}
