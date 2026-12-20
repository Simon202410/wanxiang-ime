/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.DialogInterface
import android.widget.Toast
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.SettingsUiPreferences
import org.fcitx.fcitx5.android.input.FcitxInputMethodService
import org.fcitx.fcitx5.android.ui.main.update.DownloadSpaceException
import timber.log.Timber

internal object OfflineVoiceModelDialog {
    fun show(service: FcitxInputMethodService) {
        val themed = SettingsUiPreferences.themedContext(service, SettingsUiPreferences.read(service))
        val dialog = MaterialAlertDialogBuilder(themed)
            .setTitle(R.string.offline_voice_name)
            .setMessage(R.string.offline_voice_download_message)
            .setPositiveButton(R.string.offline_voice_download, null)
            .setNegativeButton(android.R.string.cancel, null)
            .create()
        var download: Job? = null
        val main = ContextCompat.getMainExecutor(service)
        dialog.setOnShowListener {
            val button = dialog.getButton(DialogInterface.BUTTON_POSITIVE)
            button.setOnClickListener {
                button.isEnabled = false
                dialog.setMessage(service.getString(R.string.offline_voice_download_progress, 0))
                download = service.lifecycleScope.launch {
                    try {
                        OfflineVoiceModel.install(service.applicationContext) { percent ->
                            main.execute {
                                if (dialog.isShowing) {
                                    val message = if (percent == 100) service.getString(R.string.offline_voice_unpacking)
                                    else service.getString(R.string.offline_voice_download_progress, percent)
                                    dialog.setMessage(message)
                                }
                            }
                        }
                        if (dialog.isShowing) {
                            Toast.makeText(service, R.string.offline_voice_download_done, Toast.LENGTH_SHORT).show()
                            dialog.dismiss()
                        }
                    } catch (cancelled: CancellationException) {
                        throw cancelled
                    } catch (error: Exception) {
                        Timber.w(error, "Downloading offline voice model")
                        if (dialog.isShowing) {
                            dialog.setMessage(service.getString(
                                if (error is DownloadSpaceException) R.string.offline_voice_storage
                                else R.string.offline_voice_download_failed,
                            ))
                            button.isEnabled = true
                        }
                    }
                }
            }
        }
        service.showDialog(dialog) { download?.cancel() }
    }
}
