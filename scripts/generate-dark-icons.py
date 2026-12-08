#!/usr/bin/env python3
"""Regenerate the bundled dark SVG variants from the stable icon artwork.

Only complete SVG paint values are changed; arbitrary image data, metadata,
semantic accent colors and gradient highlights are left intact. Review the
rendered variants when the source artwork changes.
"""
from pathlib import Path
import argparse
import re
import xml.etree.ElementTree as ET

ICONS = Path(__file__).resolve().parent.parent / "librecad/res/icons"
DARK = ICONS / "dark"
BLACK = {"#000", "#000000", "black", "rgb(0,0,0)"}
WHITE = {"#fff", "#ffffff", "white", "rgb(255,255,255)"}
# These drawings have SVG's implicit black fill on visible geometry.
IMPLICIT_BLACK = {"dim_arc.svg", "settings.svg", "snap_middle_manual.svg"}
PAINT = re.compile(r"\b(?P<name>fill|stroke|stop-color)\s*=\s*(?P<q>['\"])(?P<value>.*?)(?P=q)", re.I | re.S)
STYLE = re.compile(r"\bstyle\s*=\s*(?P<q>['\"])(?P<value>.*?)(?P=q)", re.I | re.S)
DECLARATION = re.compile(r"(?P<prefix>(?:^|;)\s*(?P<name>fill|stroke|stop-color)\s*:\s*)(?P<value>[^;]+)", re.I)


def edit_tag(text, element, tag_id, edit):
    """Edit one known SVG element and fail if upstream artwork changes."""
    pattern = rf'<{element}\b[^>]*\bid="{re.escape(tag_id)}"[^>]*>'
    text, count = re.subn(pattern, lambda match: edit(match.group()), text, flags=re.S)
    if count != 1:
        raise ValueError(f"Expected one {element} with id {tag_id}; found {count}")
    return text


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Expected one {old!r} in an icon element")
    return text.replace(old, new, 1)


def paint(value, name, filename):
    color = re.sub(r"\s+", "", value).lower()
    name = name.lower()
    # This icon deliberately depicts one black and one white panel.
    if filename == "black_n_white_mode.svg" and name == "fill":
        return value
    if color in BLACK:
        return "#e6e6e6"
    # White gradient stops are highlights, not the icon's background.
    if color in WHITE and name != "stop-color":
        return "#1e1e1e"
    return value


def generate(source):
    text = source.read_text(encoding="utf-8")

    def attribute(match):
        value = match.group("value")
        return match.group(0).replace(value, paint(value, match.group("name"), source.name), 1)

    def style(match):
        def declaration(item):
            return item.group("prefix") + paint(item.group("value"), item.group("name"), source.name)
        value = match.group("value")
        return match.group(0).replace(value, DECLARATION.sub(declaration, value), 1)

    text = PAINT.sub(attribute, text)
    text = STYLE.sub(style, text)
    if source.name == "polygonal_area.svg":
        # The A is painted inside a bright-green shape, not on the palette.
        text = edit_tag(text, "g", "text4254",
                        lambda tag: replace_once(tag, "fill:#e6e6e6", "fill:#000000"))
    if source.name == "explode.svg":
        # The four X marks lie inside green nodes and need a dark stroke.
        for tag_id in ("path10868", "path10870", "path10876", "path10878",
                       "path10884", "path10886", "path10892", "path10894"):
            text = edit_tag(text, "path", tag_id,
                            lambda tag: replace_once(tag, "stroke:#e6e6e6", "stroke:#000000"))
    if source.name in ("close.svg", "close_all.svg"):
        # These green X shapes overlap green pages and extend onto the dark
        # palette. A black keyline distinguishes the X from the page; a light
        # outer halo keeps that keyline visible where it meets the palette.
        ids = ("path10912",) if source.name == "close.svg" else ("path10912-5", "path10912-52")
        for tag_id in ids:
            def outlined(tag):
                halo = replace_once(tag, f'id="{tag_id}"', f'id="{tag_id}-halo"')
                halo = replace_once(halo, "fill:#00ff7f", "fill:none")
                halo = replace_once(halo, "stroke-width:1.69333339", "stroke-width:3.69333339")
                return halo + "\n" + replace_once(tag, "stroke:#e6e6e6", "stroke:#000000")
            text = edit_tag(text, "path", tag_id, outlined)
    if source.name == "visible.svg":
        # The small white spot is the eye's specular highlight, not a background.
        def restore_highlight(match):
            tag = match.group(0)
            return tag.replace("fill:#1e1e1e", "fill:#ffffff") if 'id="circle8058"' in tag else tag
        text = re.sub(r"<circle\b[^>]*>", restore_highlight, text, flags=re.S)
    if source.name in IMPLICIT_BLACK:
        text = re.sub(r"<svg\b", '<svg fill="#e6e6e6"', text, count=1)
    ET.fromstring(text)
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="check generated files and their resource entries")
    args = parser.parse_args()
    sources = sorted(ICONS.glob("*.svg"))
    if args.check:
        stale = [source.name for source in sources
                 if not (DARK / source.name).is_file()
                 or (DARK / source.name).read_text(encoding="utf-8") != generate(source)]
        refs = [node.text for node in ET.parse(ICONS / "icons.qrc").iter("file")
                if node.text and node.text.startswith("dark/")]
        expected = {"dark/" + source.name for source in sources}
        if stale or len(refs) != len(set(refs)) or set(refs) != expected:
            raise SystemExit(f"Dark icons or resource entries out of date: {stale}")
        print(f"Verified {len(sources)} dark icons and resource entries")
        return
    DARK.mkdir(exist_ok=True)
    for source in sources:
        (DARK / source.name).write_text(generate(source), encoding="utf-8")
    print(f"Generated {len(sources)} dark icons in {DARK}")


if __name__ == "__main__":
    main()
