#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Test the APK rule with the same TextNormalizer used by sherpa-onnx."""

import unittest
from pathlib import Path

from kaldifst import TextNormalizer

RULE = Path(__file__).resolve().parents[1] / "app/src/main/assets/offline-voice/number-itn.fst"


class OfflineVoiceNumberItnTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.normalizer = TextNormalizer(str(RULE))

    def test_numbers(self):
        cases = (
            ("二百五十", "250"),
            ("两百五十元。", "250元。"),
            ("这东西二百五块。", "这东西250块。"),
            ("一千零五", "1005"),
            ("三千五块", "3500块"),
            ("十万两千三百四十五", "102345"),
            ("一亿两千三百四十五万六千七百八十九", "123456789"),
            ("负二百五十", "-250"),
            ("零点五公斤", "0.5公斤"),
            ("二点五米", "2.5米"),
            ("二百五十.", "250."),
            ("他是个二百五，报价是二百五十元。", "他是个二百五，报价是250元。"),
        )
        for text, expected in cases:
            with self.subTest(text=text):
                self.assertEqual(expected, self.normalizer.normalize(text))
                self.assertEqual(expected, self.normalizer.normalize(expected))

    def test_preserves_ambiguous_spans(self):
        for text in (
            "二百五",
            "他是个二百五。",
            "两百五",
            "一千五",
            "下午两点三分",
            "十一点二十上课",
            "三心二意",
            "一五一十",
            "十分满意",
            "十足",
            "二百五百",
            "十七八岁",
            "收入是250元。",
            "Android 端离线输入。",
        ):
            with self.subTest(text=text):
                self.assertEqual(text, self.normalizer.normalize(text))


if __name__ == "__main__":
    unittest.main()
