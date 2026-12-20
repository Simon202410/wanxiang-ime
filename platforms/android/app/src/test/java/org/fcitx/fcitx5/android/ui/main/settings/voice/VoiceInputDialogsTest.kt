/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.voice

import android.content.ContextWrapper
import android.os.UserManager
import kotlinx.coroutines.runBlocking
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceModel
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ActivityController
import org.robolectric.annotation.Config
import java.io.File

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class VoiceInputDialogsTest {
    private class HostActivity : SettingsUiActivity()
    private lateinit var controller: ActivityController<HostActivity>
    @get:Rule val temporary = TemporaryFolder()

    @Before fun setUp() {
        controller = Robolectric.buildActivity(HostActivity::class.java).setup()
    }
    @After fun tearDown() {
        controller.pause().stop().destroy()
    }

    @Test fun modelRemovalRequiresReleaseAndKeepsOtherFiles() = runBlocking {
        val noBackup = temporary.newFolder()
        val context = object : ContextWrapper(controller.get()) {
            override fun getNoBackupFilesDir() = noBackup
        }
        shadowOf(context.getSystemService(UserManager::class.java)).setUserUnlocked(true)
        val root = File(noBackup, "offline-voice")
        val version = "sherpa-onnx-x-asr-480ms-streaming-zipformer-transducer-zh-en-punct-int8-2026-06-05"
        val model = File(root, version).apply { mkdirs() }
        val tokens = File(model, OfflineVoiceModel.TOKENS).apply { writeText("sample") }
        val other = File(root, "other-version").apply { writeText("keep") }

        assertFalse(OfflineVoiceModel.remove(context) { false })
        assertTrue(tokens.isFile)
        assertTrue(OfflineVoiceModel.remove(context) {
            assertTrue(tokens.isFile)
            true
        })
        assertFalse(model.exists())
        assertEquals("keep", other.readText())
    }
}
