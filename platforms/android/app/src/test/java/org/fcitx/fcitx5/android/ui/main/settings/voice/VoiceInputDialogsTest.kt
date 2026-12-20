/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.voice

import android.content.ContextWrapper
import android.widget.CheckedTextView
import android.graphics.Color
import android.os.Looper
import android.os.UserManager
import androidx.appcompat.app.AlertDialog
import kotlinx.coroutines.runBlocking
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.SettingsUiPreferences
import com.google.android.material.color.MaterialColors
import org.fcitx.fcitx5.android.input.dialog.VoiceInputPickerDialog
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceInputBackend
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceModel
import org.fcitx.fcitx5.android.input.voice.VoiceInputChoices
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
        AppPrefs.getInstance().keyboard.preferredVoiceInput.setValue("")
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

    @Test fun pickerChecksCurrentEnginePersistsSelectionAndCancelKeepsIt() {
        val context = controller.get()
        val choices = VoiceInputChoices.list(context)
        val targetIndex = choices.indexOfFirst { it.id == OfflineVoiceInputBackend.ID }
        assertTrue(targetIndex >= 0)
        assertTrue(choices.none { it.id.startsWith("js:") })
        var selected: String? = null
        val dialog = VoiceInputPickerDialog.build(context) { selected = it }.apply { show() }
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(0, dialog.listView.firstVisiblePosition)
        assertEquals(choices.indexOfFirst { it.id.isEmpty() }, dialog.listView.checkedItemPosition)
        dialog.listView.performItemClick(null, targetIndex, targetIndex.toLong())
        assertEquals(OfflineVoiceInputBackend.ID, selected)
        assertEquals(OfflineVoiceInputBackend.ID, AppPrefs.getInstance().keyboard.preferredVoiceInput.getValue())

        val next = VoiceInputPickerDialog.build(context) { fail("Cancel must not select an engine") }.apply { show() }
        assertEquals(targetIndex, next.listView.checkedItemPosition)
        next.getButton(AlertDialog.BUTTON_NEGATIVE).performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(OfflineVoiceInputBackend.ID, AppPrefs.getInstance().keyboard.preferredVoiceInput.getValue())
    }

    @Test fun pickerCheckmarkFollowsSharedChoiceColorsInLightAndDarkMode() {
        val context = controller.get()
        val original = SettingsUiPreferences.read(context)
        try {
            for (mode in listOf(SettingsUiPreferences.MODE_LIGHT, SettingsUiPreferences.MODE_DARK)) {
                SettingsUiPreferences.save(context, original.copy(mode = mode,
                    palette = SettingsUiPreferences.PALETTE_BERRY, followKeyboardTheme = false))
                val dialog = VoiceInputPickerDialog.build(context) {}.apply { show() }
                try {
                    val row = dialog.listView.adapter.getView(0, null, dialog.listView) as CheckedTextView
                    val tint = requireNotNull(row.checkMarkTintList)
                    val unchecked = tint.getColorForState(intArrayOf(android.R.attr.state_enabled), Color.MAGENTA)
                    val checked = tint.getColorForState(intArrayOf(android.R.attr.state_enabled,
                        android.R.attr.state_checked), Color.MAGENTA)
                    assertEquals(mode, Color.TRANSPARENT, unchecked)
                    assertEquals(mode, MaterialColors.getColor(row, com.google.android.material.R.attr.colorOnSecondaryContainer), checked)
                    assertNotEquals(mode, Color.MAGENTA, unchecked)
                    assertNotEquals(mode, unchecked, checked)
                    // Recycled rows must keep the stateful tint, rather than one flat checked color.
                    val recycled = dialog.listView.adapter.getView(1, row, dialog.listView) as CheckedTextView
                    assertTrue(recycled.checkMarkTintList!!.isStateful)
                } finally { dialog.dismiss() }
            }
        } finally { SettingsUiPreferences.save(context, original) }
    }
}
