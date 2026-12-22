/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.bar

import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.data.prefs.SplitKeyboardStateManager
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.input.bar.ui.IdleUi
import org.fcitx.fcitx5.android.input.config.ButtonsLayoutConfig
import org.fcitx.fcitx5.android.input.config.ConfigurableButton
import org.fcitx.fcitx5.android.input.config.displayedKawaiiBarButtons
import org.fcitx.fcitx5.android.input.config.displayedStatusAreaButtons
import org.fcitx.fcitx5.android.input.keyboard.CommonKeyActionListener
import org.fcitx.fcitx5.android.input.popup.PopupComponent
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class VoiceToolbarButtonsTest {
    private class HostActivity : SettingsUiActivity()

    @Test fun oldToolbarConfigsDropTheMicrophoneAndKeepJsTools() {
        val voice = ConfigurableButton("voice_input")
        val tools = ConfigurableButton("js_tools")
        val deploy = ConfigurableButton("reload_config")
        val config = ButtonsLayoutConfig(
            kawaiiBarButtons = listOf(voice, tools),
            statusAreaButtons = listOf(deploy, voice),
            statusAreaVersion = ButtonsLayoutConfig.STATUS_AREA_VERSION,
        )
        assertEquals(listOf(tools), config.displayedKawaiiBarButtons())
        assertEquals(listOf(deploy), config.displayedStatusAreaButtons())
    }

    @Test fun toolbarSwitchControlsVoiceButtonsWithoutChangingSpaceHold() {
        val controller = Robolectric.buildActivity(HostActivity::class.java).setup()
        try {
            val activity = controller.get()
            SplitKeyboardStateManager.init(activity)
            val ui = IdleUi(activity, ThemePreset.PixelLight, PopupComponent(), CommonKeyActionListener(),
                buttonsConfig = listOf(ConfigurableButton("js_tools")))
            activity.setContentView(ui.root)
            assertFalse(ui.voiceStartButton.isShown)
            ui.showVoiceStatus("Listening", canStop = true)
            assertFalse(ui.voiceStopButton.isShown)
            ui.hideVoiceStatus()

            ui.setVoiceShortcutEnabled(true)
            assertTrue(ui.voiceStartButton.isShown)
            var stopClicks = 0
            ui.voiceStopButton.setOnClickListener { stopClicks++ }
            for (state in IdleUi.State.entries) {
                ui.updateState(state)
                assertEquals(state == IdleUi.State.Toolbar, ui.voiceStartButton.isShown)
                ui.showVoiceStatus("Listening")
                assertFalse(ui.voiceStartButton.isShown)
                assertFalse(ui.voiceStopButton.isShown)
                ui.showVoiceStatus("Listening", canStop = true)
                assertTrue(ui.voiceStopButton.isShown)
                assertTrue(ui.hideKeyboardButton.isShown)
                assertFalse(ui.buttonsUi.root.isShown)
                assertFalse(ui.numberRow.isShown)
                assertTrue(ui.voiceStopButton.performClick())
                ui.showVoiceStatus("Recognizing")
                assertFalse(ui.voiceStartButton.isShown)
                assertFalse(ui.voiceStopButton.isShown)
                ui.hideVoiceStatus()
                assertEquals(state == IdleUi.State.Toolbar, ui.buttonsUi.root.isShown)
                assertEquals(state == IdleUi.State.NumberRow, ui.numberRow.isShown)
            }
            assertEquals(IdleUi.State.entries.size, stopClicks)
            ui.updateState(IdleUi.State.Toolbar)
            ui.setVoiceShortcutEnabled(false)
            assertFalse(ui.voiceStartButton.isShown)
        } finally {
            controller.pause().stop().destroy()
        }
    }
}
