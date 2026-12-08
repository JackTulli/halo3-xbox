#!/usr/bin/env python3
"""xbox_uifont.py: the console's own interface font (port/xbox/render/xr_uifont.c), as a C header.

Renders printable ASCII (32-126) in two faces, the body (Ubuntu Medium, 20 px) and the titles (Ubuntu Bold, 30 px), and
a round button face (a filled disc) as glyph 95 of each face, packs the glyphs onto one atlas 256 texels wide and
writes it with 16 levels of coverage a texel, two texels a byte, the runs of empty texels counted instead of written:

    python3 port/xbox/tools/xbox_uifont.py [--fonts /usr/share/fonts/truetype/ubuntu] > port/xbox/render/xr_uifont_data.h

The Ubuntu Font Family is under the Ubuntu Font Licence 1.0 (port/xbox/render/UIFONT_LICENCE.txt); the header holds
pictures of its letters, not the font. Needs Pillow.
"""
import argparse
import os
import sys

from PIL import Image, ImageDraw, ImageFont

ATLAS_WIDTH = 256
FIRST, LAST = 32, 126
FACES = (("Ubuntu[wdth,wght].ttf", 20, "Medium"), ("Ubuntu[wdth,wght].ttf", 30, "Bold"))
DISC = {0: 22, 1: 30}  # the button disc's diameter in each face


def render_face(path, size, variation, disc):
    font = ImageFont.truetype(path, size)
    if variation:
        font.set_variation_by_name(variation)  # (the Ubuntu family is one variable font)
    ascent, descent = font.getmetrics()
    glyphs = []
    for code in range(FIRST, LAST + 1):
        ch = chr(code)
        advance = int(round(font.getlength(ch)))
        box = font.getbbox(ch, anchor="ls")  # relative to the pen on the baseline
        if box[2] <= box[0] or box[3] <= box[1]:
            glyphs.append(dict(img=None, left=0, top=0, advance=advance))
            continue
        w, h = box[2] - box[0], box[3] - box[1]
        img = Image.new("L", (w, h), 0)
        ImageDraw.Draw(img).text((-box[0], -box[1]), ch, font=font, fill=255, anchor="ls")
        glyphs.append(dict(img=img, left=box[0], top=box[1], advance=advance))
    # the disc: drawn 8 times larger and scaled down (its edge smooth); centred on the x-height's middle
    big = Image.new("L", (disc * 8, disc * 8), 0)
    ImageDraw.Draw(big).ellipse((0, 0, disc * 8 - 1, disc * 8 - 1), fill=255)
    img = big.resize((disc, disc), Image.LANCZOS)
    x_height = -font.getbbox("x", anchor="ls")[1]
    glyphs.append(dict(img=img, left=0, top=-(x_height // 2) - disc // 2, advance=disc))
    return dict(glyphs=glyphs, ascent=ascent, descent=descent, line=ascent + descent)


def pack(faces):
    items = []
    for f, face in enumerate(faces):
        for g, glyph in enumerate(face["glyphs"]):
            if glyph["img"] is not None:
                items.append((glyph["img"].size[1], glyph["img"].size[0], f, g))
    items.sort(reverse=True)
    x = y = shelf = 0
    for h, w, f, g in items:
        if x + w + 1 > ATLAS_WIDTH:
            x, y, shelf = 0, y + shelf + 1, 0
        faces[f]["glyphs"][g]["x"], faces[f]["glyphs"][g]["y"] = x, y
        x += w + 1
        shelf = max(shelf, h)
    height = y + shelf + 1
    side = 1
    while side < height:
        side *= 2
    atlas = Image.new("L", (ATLAS_WIDTH, side), 0)
    for face in faces:
        for glyph in face["glyphs"]:
            if glyph["img"] is not None:
                atlas.paste(glyph["img"], (glyph["x"], glyph["y"]))
    return atlas


def encode(atlas):
    """The atlas's texels as coverage 0-15, two a byte (low nibble first), then as codes: 0x00-0x7F = that many + 1
    such bytes follow, 0x80-0xFF = (code - 0x7F) bytes of empty texels."""
    data = atlas.tobytes()
    nibbles = [min(15, (v * 15 + 127) // 255) for v in data]
    pairs = [nibbles[i] | (nibbles[i + 1] << 4) for i in range(0, len(nibbles), 2)]
    out = []
    i = 0
    while i < len(pairs):
        if pairs[i] == 0:
            n = 1
            while i + n < len(pairs) and pairs[i + n] == 0 and n < 128:
                n += 1
            out.append(0x7F + n)
            i += n
        else:
            n = 1
            while i + n < len(pairs) and pairs[i + n] != 0 and n < 128:
                n += 1
            out.append(n - 1)
            out.extend(pairs[i:i + n])
            i += n
    return out, len(pairs)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--fonts", default="/usr/share/fonts/truetype/ubuntu")
    args = parser.parse_args()
    faces = [render_face(os.path.join(args.fonts, name), size, variation, DISC[i])
             for i, (name, size, variation) in enumerate(FACES)]
    atlas = pack(faces)
    stream, pairs = encode(atlas)
    w = sys.stdout.write
    w("/* xr_uifont_data.h: written by port/xbox/tools/xbox_uifont.py (Ubuntu Medium 20 px, Ubuntu Bold 30 px, a\n")
    w("button disc as glyph 95 of each); pictures of the Ubuntu Font Family's letters (port/xbox/render/\n")
    w("UIFONT_LICENCE.txt). Do not edit: run the tool again. */\n\n")
    w("#define XR_UIFONT_ATLAS_WIDTH %d\n#define XR_UIFONT_ATLAS_HEIGHT %d\n" % atlas.size)
    w("#define XR_UIFONT_GLYPHS %d\n#define XR_UIFONT_STREAM_BYTES %d\n\n" % (LAST - FIRST + 2, len(stream)))
    w("static const struct xr_uifont_face xr_uifont_faces[%d] =\n{\n" % len(faces))
    for face in faces:
        w("\t{ %d, %d, %d,\n\t\t{\n" % (face["ascent"], face["descent"], face["line"]))
        for glyph in face["glyphs"]:
            img = glyph["img"]
            if img is None:
                w("\t\t\t{ 0, 0, 0, 0, 0, 0, %d },\n" % glyph["advance"])
            else:
                w("\t\t\t{ %d, %d, %d, %d, %d, %d, %d },\n" % (glyph["x"], glyph["y"], img.size[0], img.size[1],
                    glyph["left"], glyph["top"], glyph["advance"]))
        w("\t\t}\n\t},\n")
    w("};\n\n")
    w("/* the atlas: codes 0x00-0x7F = that many + 1 bytes of two texels follow (low nibble first, coverage 0-15),\n")
    w("0x80-0xFF = (code - 0x7F) bytes of empty texels */\n")
    w("static const unsigned char xr_uifont_stream[%d] =\n{\n" % len(stream))
    for i in range(0, len(stream), 20):
        w("\t" + ", ".join("0x%02X" % b for b in stream[i:i + 20]) + ",\n")
    w("};\n")
    sys.stderr.write("atlas %dx%d, %d texel pairs, stream %d bytes\n" % (atlas.size[0], atlas.size[1], pairs,
        len(stream)))


if __name__ == "__main__":
    main()
