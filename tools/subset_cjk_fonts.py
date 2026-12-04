#!/usr/bin/env python3
"""Subset Noto Sans JP / SC / KR into the CJK faces bundled with SakuraEngine.

The engine rasterises text with stb_truetype from a single 1024x1024 atlas: rows
0-255 hold ASCII, rows 256-511 hold Phosphor icons, and rows 512+ are a lazily
packed band filled from `assets/fonts/NotoSans{JP,SC,KR}-CJK.ttf`. Those three
files are subsets of the upstream Noto Sans CJK faces (SIL OFL 1.1), because the
full faces are 16-20 MB each.

Usage
-----
    python3 tools/subset_cjk_fonts.py --woff-dir /tmp/fontsource --out-dir assets/fonts

`--woff-dir` must contain the @fontsource packages, e.g.

    npm pack @fontsource/noto-sans-jp@5.3.1 @fontsource/noto-sans-sc@5.3.1 \
             @fontsource/noto-sans-kr@5.3.1
    for t in *.tgz; do tar -xzf "$t" -C /tmp/fontsource/ --strip-components=1; done

which leaves `package/files/noto-sans-{jp,sc}-*/noto-sans-*-400-normal.woff2` in
`--woff-dir/files/`.

Notes
-----
* `flavor` must be cleared before saving, otherwise fontTools writes the WOFF2
  container back out (which is what produced "init=0" files in an earlier pass:
  stb_truetype cannot parse wOF2).
* Passing `unicodes=` to `populate()` is mandatory; without it the subset is a
  valid but empty font.
* Layout tables and hinting are dropped: stb_truetype ignores them and they are
  most of the byte weight.
"""

from __future__ import annotations

import argparse
import os
import sys

try:
    from fontTools import subset
    from fontTools.ttLib import TTFont
except ImportError:  # pragma: no cover - developer tool
    sys.exit("fonttools is required: pip install fonttools brotli")

# Coverage the engine actually needs for the shipped localization tables:
# Basic Latin + Latin-1, general punctuation, arrows, geometric shapes,
# CJK punctuation, Hiragana, Katakana, fullwidth forms, unified ideographs,
# Hangul syllables and compatibility jamo.
UNICODE_RANGES = ",".join(
    [
        "U+0020-007E",
        "U+00A0-00FF",
        "U+2000-206F",
        "U+2190-2193",
        "U+25A0-25FF",
        "U+3000-303F",
        "U+3040-30FF",
        "U+FF01-FF60",
        "U+FFE0-FFE5",
        "U+4E00-9FFF",
        "U+AC00-D7A3",
        "U+3130-318F",
    ]
)

DROP_TABLES = [
    "GSUB",
    "GPOS",
    "GDEF",
    "BASE",
    "STAT",
    "jstf",
    "kern",
    "vmtx",
    "vhea",
    "MATH",
    "DSIG",
    "post",
    "gasp",
]

FAMILIES = [
    ("noto-sans-jp-japanese-400-normal.woff2", "NotoSansJP-CJK.ttf"),
    ("noto-sans-sc-chinese-simplified-400-normal.woff2", "NotoSansSC-CJK.ttf"),
    ("noto-sans-kr-korean-400-normal.woff2", "NotoSansKR-CJK.ttf"),
]


def build_subset(source: str, destination: str) -> None:
    options = subset.Options()
    options.layout_features = []
    options.drop_tables = list(DROP_TABLES)
    options.hinting = False
    options.glyph_names = False
    options.name_IDs = [1, 2, 3, 4, 6]
    options.notdef_outline = True

    font = TTFont(source)
    subsetter = subset.Subsetter(options=options)
    subsetter.populate(unicodes=subset.parse_unicodes(UNICODE_RANGES))
    subsetter.subset(font)

    font.flavor = None  # write a plain TTF, not the WOFF2 the input came in
    font.save(destination)


def find_source(woff_dir: str, file_name: str) -> str:
    for root, _dirs, files in os.walk(woff_dir):
        if file_name in files:
            return os.path.join(root, file_name)
    raise FileNotFoundError(f"{file_name} not found under {woff_dir}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--woff-dir", required=True, help="extracted @fontsource packages")
    parser.add_argument("--out-dir", default="assets/fonts", help="destination for the subset TTFs")
    args = parser.parse_args()

    os.makedirs(args.out_dir, exist_ok=True)
    for source_name, target_name in FAMILIES:
        source = find_source(args.woff_dir, source_name)
        target = os.path.join(args.out_dir, target_name)
        build_subset(source, target)
        with open(target, "rb") as handle:
            magic = handle.read(4)
        if magic == b"wOF2":
            sys.exit(f"{target} is still WOFF2: stb_truetype will refuse it")
        print(f"{target}: {os.path.getsize(target) // 1024} KB, magic={magic!r}")

    print("Remember to keep assets/fonts/NotoSans-CJK-LICENSE.txt next to the faces (SIL OFL 1.1).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
