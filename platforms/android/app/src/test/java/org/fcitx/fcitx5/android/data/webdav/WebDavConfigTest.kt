/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data.webdav

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WebDavConfigTest {
    @Test
    fun rootUrlKeepsBasePathAndEncodesEverySegment() {
        val config = WebDavConfig(
            baseUrl = "https://example.com/dav/",
            remoteDir = "资料/rime sync",
            username = "user",
            password = "pass"
        )
        assertEquals(
            "https://example.com/dav/%E8%B5%84%E6%96%99/rime%20sync/",
            config.rootUrl
        )
    }

    @Test
    fun emptyRemoteDirFallsBackToBaseUrl() {
        val config = WebDavConfig("https://example.com/dav", " / ", "", "")
        assertEquals("https://example.com/dav/", config.rootUrl)
    }

    @Test
    fun fileUrlAppendsEncodedRelativePath() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertEquals(
            "https://example.com/dav/sync/a%20b%2Bc.txt",
            config.fileUrl("a b+c.txt")
        )
    }

    @Test
    fun relativePathOfStripsTheConfiguredRoot() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertEquals(
            "sub/a.txt",
            config.relativePathOf("https://example.com/dav/sync/sub/a.txt")
        )
        assertEquals("a.txt", config.relativePathOf("/dav/sync/a.txt"))
        assertNull(config.relativePathOf("/dav/other/a.txt"))
        assertNull(config.relativePathOf("/dav/sync/"))
    }

    @Test
    fun relativePathOfPreservesLiteralPlus() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertEquals("a+b.txt", config.relativePathOf("/dav/sync/a+b.txt"))
        assertEquals("a+b.txt", config.relativePathOf("/dav/sync/a%2Bb.txt"))
    }

    @Test
    fun relativePathOfIgnoresPercentEscapeHexCaseOnly() {
        val config = WebDavConfig("https://example.com/dav/", "资料/sync", "", "")
        assertEquals(
            "device/file.txt",
            config.relativePathOf("/dav/%e8%b5%84%e6%96%99/sync/device/file.txt")
        )
        assertNull(config.relativePathOf("/dav/%e8%b5%84%e6%96%99/SYNC/device/file.txt"))
    }

    @Test
    fun relativePathOfRejectsTraversalAndEncodedSeparators() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertNull(config.relativePathOf("/dav/sync/../private.txt"))
        assertNull(config.relativePathOf("/dav/sync/%2e%2e/private.txt"))
        assertNull(config.relativePathOf("/dav/sync/%2e%2e%2fprivate.txt"))
    }

    @Test
    fun validatesSchemeAndHost() {
        assertTrue(WebDavConfig("https://example.com/dav/", "x", "", "").isValid())
        assertTrue(WebDavConfig("http://127.0.0.1:8080/", "x", "", "").isValid())
        assertFalse(WebDavConfig("example.com/dav", "x", "", "").isValid())
        assertFalse(WebDavConfig("ftp://example.com", "x", "", "").isValid())
        assertFalse(WebDavConfig("https://", "x", "", "").isValid())
    }
}
