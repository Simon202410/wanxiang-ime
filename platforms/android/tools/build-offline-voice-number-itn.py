#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Compile the bundled Chinese ASR number rule with Pynini 2.1.7."""

import argparse
from pathlib import Path

import pynini
from pynini.lib import pynutil, utf8


def pad_to(number, width):
    digit = pynini.union(*"0123456789")
    padding = pynini.union(*(
        pynutil.insert("0" * (width - length)) + digit ** length
        for length in range(1, width + 1)
    ))
    return (number @ padding).optimize()


def build_rule():
    digit = pynini.string_map([
        (char, str(value)) for value, char in enumerate("一二三四五六七八九", 1)
    ] + [("两", "2")])
    zero = pynini.union("零", "〇")
    skip_zero = pynutil.delete(zero)
    write_zero = pynini.cross(zero, "0")

    # The unit must be present or separated by an explicit zero. A bare
    # last digit in 二百五 is ambiguous and must not be split into 200 + 5.
    two_digits = digit + pynutil.delete("十") + (digit | pynutil.insert("0"))
    tens = two_digits | (pynini.cross("十", "1") + (digit | pynutil.insert("0")))
    hundreds = digit + pynutil.delete("百") + (
        tens | skip_zero + pynutil.insert("0") + digit | pynutil.insert("00")
    )
    thousands = digit + pynutil.delete("千") + (
        hundreds | skip_zero.ques + pynutil.insert("0") + tens
        | skip_zero + pynutil.insert("00") + digit | pynutil.insert("000")
    )
    section_with_unit = tens | hundreds | thousands
    section = digit | section_with_unit

    ten_thousand = section + pynutil.delete("万") + (
        skip_zero.ques + pad_to(section_with_unit, 4)
        | skip_zero + pynutil.insert("000") + digit
        | pynutil.insert("0000")
    )
    hundred_million = section + pynutil.delete("亿") + (
        skip_zero.ques + pad_to(ten_thousand | section_with_unit, 8)
        | skip_zero + pynutil.insert("0000000") + digit
        | pynutil.insert("00000000")
    )
    # Lone 十 can be part of an ordinary word such as 十足.
    integer = (
        two_digits | pynini.cross("十", "1") + digit
        | hundreds | thousands | ten_thousand | hundred_million
    )
    decimal = (section | ten_thousand | hundred_million | write_zero) + (
        pynini.cross("点", ".") + (digit | write_zero).plus
    )
    sign = pynini.cross("负", "-").ques

    # 幺 marks digit-by-digit reading. Keep short names such as 幺幺 intact.
    serial_digit = digit | write_zero | pynini.cross("幺", "1") | pynini.union(*"0123456789")
    serial_chars = pynini.project(serial_digit, "input").star
    serial_number = (
        (serial_chars + "幺" + serial_chars) @ pynini.closure(serial_digit, 3)
    ).optimize()

    # Treat the span of numeral characters as a unit so a failed match
    # cannot rewrite a shorter prefix or suffix.
    numeral_char = pynini.union(*"零〇一二两三四五六七八九幺十百千万亿点负0123456789－-")
    boundary = pynini.difference(utf8.VALID_UTF8_CHAR, numeral_char)
    left = boundary | "[BOS]"
    right = boundary | "[EOS]"
    sigma = utf8.VALID_UTF8_CHAR.star.optimize()

    # Explicit measurement words disambiguate common shorthand such as 二百五块.
    shorthand = (
        digit + pynutil.delete("百") + digit + pynutil.insert("0")
        | digit + pynutil.delete("千") + digit + pynutil.insert("00")
        | section + pynutil.delete("万") + digit + pynutil.insert("000")
        | section + pynutil.delete("亿") + digit + pynutil.insert("0000000")
    )
    measures = pynini.union(
        "元", "块", "美元", "港元", "日元", "欧元", "公斤", "千克", "斤", "克",
        "吨", "公里", "千米", "米", "厘米", "毫米",
    )
    short_numbers = pynini.cdrewrite(sign + shorthand, left, measures, sigma)
    whole_numbers = pynini.cdrewrite(sign + integer | serial_number, left, right, sigma)
    # Decimal notation and spoken times overlap before 分、刻、秒 and 半.
    decimal_right = pynini.difference(boundary, pynini.union("分", "刻", "秒", "半", "整")) | "[EOS]"
    decimal_numbers = pynini.cdrewrite(sign + decimal, left, decimal_right, sigma)
    return (short_numbers @ whole_numbers @ decimal_numbers).optimize()


if __name__ == "__main__":
    default_path = Path(__file__).resolve().parents[1] / "app/src/main/assets/offline-voice/number-itn.fst"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?", default=default_path)
    output = parser.parse_args().output
    output.parent.mkdir(parents=True, exist_ok=True)
    build_rule().write(str(output))
