/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2026 Fcitx5 for Android Contributors
 */

import org.gradle.api.JavaVersion

object Versions {

    val java = JavaVersion.VERSION_17
    const val compileSdk = 36
    const val minSdk = 28
    const val targetSdk = 36

    const val defaultCMake = "3.31.6"
    const val defaultNDK = "28.0.13004108"
    const val defaultBuildTools = "36.1.0"

    // Release Please updates this together with the repository's version.txt.
    const val baseVersionName = "0.1.22" // x-release-please-version

    // Preserve Android's per-ABI suffix and monotonic upgrades, including manual
    // major/minor releases. Old 0.1.22 had base code 30; the new mapping is higher.
    val baseVersionCode: Int = baseVersionName.split('.').map(String::toInt).let { parts ->
        require(parts.size == 3 && parts[0] in 0..209 && parts[1] in 0..999 && parts[2] in 0..999)
        (parts[0] * 1_000_000 + parts[1] * 1_000 + parts[2]).also {
            require(it in 1..209_999_999)
        }
    }

    val supportedABIs = setOf("armeabi-v7a", "arm64-v8a", "x86", "x86_64")
    const val fallbackABI = "arm64-v8a"

    fun calculateVersionCode(abi: String = fallbackABI): Int {
        val abiId = when (abi) {
            "armeabi-v7a" -> 1
            "arm64-v8a" -> 2
            "x86" -> 3
            "x86_64" -> 4
            else -> 0
        }
        return baseVersionCode * 10 + abiId
    }
}
