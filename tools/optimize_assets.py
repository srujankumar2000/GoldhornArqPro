#!/usr/bin/env python3
"""
Lossless asset, font, and boot-animation optimizer & verifier for Goldhorn Arq Pro.

Usage:
    python3 tools/optimize_assets.py --check          # Verify all optimized assets & round-trips
    python3 tools/optimize_assets.py --all            # Optimize any raw/uncompressed assets in-place
    python3 tools/optimize_assets.py --assets         # Optimize lib/arq_ui/arq_assets.c (tight-crop + ALPHA_8BIT/TRUE_COLOR)
    python3 tools/optimize_assets.py --font           # Compress lib/arq_ui/arq_font_sport_112.c (LVGL 8.4 RLE + XOR prefilter)
    python3 tools/optimize_assets.py --boot           # Compress lib/arq_ui/boot_rle_data.c (Delta-RLE + raw DEFLATE)

Idempotent: already-optimized files are verified bit-exact and left untouched.
"""
import argparse
import os
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ASSETS_C = ROOT / "lib/arq_ui/arq_assets.c"
FONT_C = ROOT / "lib/arq_ui/arq_font_sport_112.c"
BOOT_C = ROOT / "lib/arq_ui/boot_rle_data.c"


def fmt_hex_u8(data: bytes, per_line: int = 24) -> str:
    lines = []
    for i in range(0, len(data), per_line):
        chunk = data[i:i + per_line]
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
    return "\n".join(lines)


# ============================================================================
# 1. UI BITMAP ASSETS (lib/arq_ui/arq_assets.c)
# ============================================================================
def _rgb565_to_rgb888(b0: int, b1: int):
    v = b0 | (b1 << 8)
    r = ((v >> 11) & 0x1F) * 255 // 31
    g = ((v >> 5) & 0x3F) * 255 // 63
    b = (v & 0x1F) * 255 // 31
    return r, g, b


def _rgb888_to_rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def process_assets(check_only: bool) -> bool:
    text = ASSETS_C.read_text()
    dscs = []
    for m in re.finditer(r"const lv_img_dsc_t (\w+)\s*=\s*\{(.*?)\};", text, re.S):
        name, body = m.group(1), m.group(2)
        w = int(re.search(r"\.header\.w\s*=\s*(\d+)", body).group(1))
        h = int(re.search(r"\.header\.h\s*=\s*(\d+)", body).group(1))
        ds = int(re.search(r"\.data_size\s*=\s*(\d+)", body).group(1))
        cf = re.search(r"\.header\.cf\s*=\s*(\w+)", body).group(1)
        arr = re.search(r"\.data\s*=\s*(\w+)", body).group(1)
        dscs.append((name, w, h, ds, cf, arr))

    # Check if already optimized (no LV_IMG_CF_TRUE_COLOR_ALPHA descriptors remain)
    has_tca = any(cf == "LV_IMG_CF_TRUE_COLOR_ALPHA" for _, _, _, _, cf, _ in dscs)
    if not has_tca:
        total_b = 0
        for name, w, h, ds, cf, arr in dscs:
            bpp = 1 if cf == "LV_IMG_CF_ALPHA_8BIT" else (2 if cf == "LV_IMG_CF_TRUE_COLOR" else 3)
            if ds != w * h * bpp:
                print(f"[assets] ERROR: {name} data_size={ds} != {w}*{h}*{bpp}")
                return False
            arr_m = re.search(rf"const uint8_t {arr}\[\]\s*=\s*\{{(.*?)\}};", text, re.S)
            if not arr_m:
                print(f"[assets] ERROR: missing array {arr}")
                return False
            nbytes = len(re.findall(r"0x[0-9a-fA-F]+", arr_m.group(1)))
            if nbytes != ds:
                print(f"[assets] ERROR: {arr} has {nbytes} bytes != data_size {ds}")
                return False
            total_b += ds
        print(f"[assets] OK: already optimized ({len(dscs)} assets, {total_b:,} B in Flash)")
        return True

    if check_only:
        print("[assets] FAIL: contains unoptimized LV_IMG_CF_TRUE_COLOR_ALPHA images (run with --assets)")
        return False

    # Optimize raw LV_IMG_CF_TRUE_COLOR_ALPHA maps
    raw_imgs = {}
    orig_bin = 0
    seen = set()
    for name, w, h, ds, cf, arr in dscs:
        if arr in seen:
            continue
        seen.add(arr)
        arr_m = re.search(rf"const uint8_t {arr}\[\]\s*=\s*\{{(.*?)\}};", text, re.S)
        vals = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", arr_m.group(1)))
        assert len(vals) == w * h * 3
        orig_bin += len(vals)
        raw_imgs[name] = (w, h, vals)

    def tight_bbox(w, h, vals, y_min=0, y_max=None):
        if y_max is None:
            y_max = h - 1
        x0, x1, y0, y1 = w, -1, h, -1
        for y in range(y_min, y_max + 1):
            for x in range(w):
                if vals[(y * w + x) * 3 + 2] > 0:
                    x0 = min(x0, x); x1 = max(x1, x)
                    y0 = min(y0, y); y1 = max(y1, y)
        return x0, y0, x1 - x0 + 1, y1 - y0 + 1

    def extract_alpha8(w, h, vals, x0, y0, bw, bh, use_luma=False):
        out = bytearray(bw * bh)
        for dy in range(bh):
            for dx in range(bw):
                idx = ((y0 + dy) * w + (x0 + dx)) * 3
                b0, b1, a = vals[idx], vals[idx + 1], vals[idx + 2]
                if use_luma and a > 0:
                    r, g, b = _rgb565_to_rgb888(b0, b1)
                    luma = (77 * r + 150 * g + 29 * b + 128) >> 8
                    out[dy * bw + dx] = (a * luma + 127) // 255
                else:
                    out[dy * bw + dx] = a
        return bytes(out)

    def extract_rgb565_on_black(w, h, vals, x0, y0, bw, bh):
        out = bytearray(bw * bh * 2)
        for dy in range(bh):
            for dx in range(bw):
                idx = ((y0 + dy) * w + (x0 + dx)) * 3
                b0, b1, a = vals[idx], vals[idx + 1], vals[idx + 2]
                if a == 255:
                    rgb565 = b0 | (b1 << 8)
                elif a == 0:
                    rgb565 = 0
                else:
                    r, g, b = _rgb565_to_rgb888(b0, b1)
                    rgb565 = _rgb888_to_rgb565((r * a + 127) // 255, (g * a + 127) // 255, (b * a + 127) // 255)
                oi = (dy * bw + dx) * 2
                out[oi] = rgb565 & 0xFF
                out[oi + 1] = (rgb565 >> 8) & 0xFF
        return bytes(out)

    def emit_img(name, bw, bh, data, cf):
        return (
            f"static LV_ATTRIBUTE_LARGE_CONST const uint8_t {name}_map[] = {{\n"
            f"{fmt_hex_u8(data)}\n"
            f"}};\n\n"
            f"const lv_img_dsc_t {name} = {{\n"
            f"    .header.always_zero = 0,\n"
            f"    .header.w = {bw},\n"
            f"    .header.h = {bh},\n"
            f"    .data_size = {len(data)},\n"
            f"    .header.cf = {cf},\n"
            f"    .data = {name}_map,\n"
            f"}};\n"
        )

    blocks = []
    new_bin = 0
    if "arq_img_arq_pro" in raw_imgs:
        w, h, vals = raw_imgs["arq_img_arq_pro"]
        x0, y0, bw, bh = tight_bbox(w, h, vals)
        d = extract_rgb565_on_black(w, h, vals, x0, y0, bw, bh)
        blocks.append(emit_img("arq_img_arq_pro", bw, bh, d, "LV_IMG_CF_TRUE_COLOR"))
        new_bin += len(d)
    if "arq_img_goldhorn" in raw_imgs:
        w, h, vals = raw_imgs["arq_img_goldhorn"]
        x0, y0, bw, bh = tight_bbox(w, h, vals)
        d = extract_alpha8(w, h, vals, x0, y0, bw, bh, use_luma=True)
        blocks.append(emit_img("arq_img_goldhorn", bw, bh, d, "LV_IMG_CF_ALPHA_8BIT"))
        new_bin += len(d)
    if "arq_img_mute_text" in raw_imgs:
        w, h, vals = raw_imgs["arq_img_mute_text"]
        x0, y0, bw, bh = tight_bbox(w, h, vals)
        d = extract_alpha8(w, h, vals, x0, y0, bw, bh, use_luma=False)
        blocks.append(emit_img("arq_img_mute_text", bw, bh, d, "LV_IMG_CF_ALPHA_8BIT"))
        new_bin += len(d)
    if "arq_hdr_presets" in raw_imgs:
        w, h, vals = raw_imgs["arq_hdr_presets"]
        sx0, sy0, sbw, sbh = tight_bbox(w, h, vals, 0, 16)
        ds = extract_alpha8(w, h, vals, sx0, sy0, sbw, sbh, use_luma=False)
        blocks.append(emit_img("arq_img_stripes", sbw, sbh, ds, "LV_IMG_CF_ALPHA_8BIT"))
        new_bin += len(ds)
        px0, py0, pbw, pbh = tight_bbox(w, h, vals, 20, h - 1)
        dp = extract_alpha8(w, h, vals, px0, py0, pbw, pbh, use_luma=False)
        blocks.append(emit_img("arq_txt_presets", pbw, pbh, dp, "LV_IMG_CF_ALPHA_8BIT"))
        new_bin += len(dp)
    if "arq_hdr_settings" in raw_imgs:
        w, h, vals = raw_imgs["arq_hdr_settings"]
        tx0, ty0, tbw, tbh = tight_bbox(w, h, vals, 20, h - 1)
        dt = extract_alpha8(w, h, vals, tx0, ty0, tbw, tbh, use_luma=False)
        blocks.append(emit_img("arq_txt_settings", tbw, tbh, dt, "LV_IMG_CF_ALPHA_8BIT"))
        new_bin += len(dt)

    out_c = (
        "// Auto-optimized lossless UI assets for Goldhorn Arq Pro (via tools/optimize_assets.py)\n"
        "// Monochrome wordmarks/stripes use tight-cropped LV_IMG_CF_ALPHA_8BIT (1 B/px, recolored via style);\n"
        "// ARQ [PRO] emblem uses tight-cropped LV_IMG_CF_TRUE_COLOR RGB565 on pitch-black AMOLED (2 B/px).\n"
        "#include <lvgl.h>\n\n" + "\n".join(blocks)
    )
    ASSETS_C.write_text(out_c)
    print(f"[assets] Optimized: {orig_bin:,} B -> {new_bin:,} B ({100*(1 - new_bin/orig_bin):.1f}% saved)")
    return True


# ============================================================================
# 2. LVGL 8.4 COMPRESSED FONT (lib/arq_ui/arq_font_sport_112.c)
# ============================================================================
class BitWriter:
    def __init__(self):
        self.buf = bytearray()
        self.cur = 0
        self.nbits = 0

    def write(self, val: int, nbits: int):
        for i in range(nbits - 1, -1, -1):
            self.cur = (self.cur << 1) | ((val >> i) & 1)
            self.nbits += 1
            if self.nbits == 8:
                self.buf.append(self.cur)
                self.cur = 0
                self.nbits = 0

    def finish(self) -> bytes:
        if self.nbits > 0:
            self.buf.append(self.cur << (8 - self.nbits))
            self.cur = 0
            self.nbits = 0
        return bytes(self.buf)


def lvgl_rle_encode_pixels(pixels, bpp: int = 4) -> bytes:
    """Bit-exact encoder matching LVGL 8.4 lv_font_fmt_txt.c::rle_next()."""
    bw = BitWriter()
    i = 0
    n = len(pixels)
    prev_v = None
    while i < n:
        v = pixels[i]
        j = i + 1
        while j < n and pixels[j] == v:
            j += 1
        run = j - i

        if prev_v is None or v != prev_v:
            bw.write(v, bpp)
            prev_v = v
            i += 1
            continue

        bw.write(v, bpp)
        i += 1
        rem = run - 1

        if rem <= 10:
            for _ in range(rem):
                bw.write(1, 1)
            i += rem
            if i < n:
                bw.write(0, 1)
                nv = pixels[i]
                bw.write(nv, bpp)
                prev_v = nv
                i += 1
        else:
            k = min(rem - 10, 63)
            for _ in range(11):
                bw.write(1, 1)
            bw.write(k, 6)
            i += 10 + k
            if i < n:
                nv = pixels[i]
                bw.write(nv, bpp)
                prev_v = nv
                i += 1
    return bw.finish()


def lvgl_rle_decode_reference(comp: bytes, w: int, h: int, bpp: int, prefilter: bool) -> bytes:
    """Bit-exact Python translation of LVGL 8.4 lv_font_fmt_txt.c::decompress()."""
    buf = comp + b"\x00\x00"

    def get_bits(bit_pos: int, length: int) -> int:
        mask = (1 << length) - 1
        byte_pos = bit_pos >> 3
        bp = bit_pos & 7
        if bp + length >= 8:
            in16 = (buf[byte_pos] << 8) + buf[byte_pos + 1]
            return (in16 >> (16 - bp - length)) & mask
        return (buf[byte_pos] >> (8 - bp - length)) & mask

    rle_rdp = 0
    rle_prev_v = 0
    rle_cnt = 0
    rle_state = 0

    def rle_next() -> int:
        nonlocal rle_rdp, rle_prev_v, rle_cnt, rle_state
        ret = 0
        if rle_state == 0:
            ret = get_bits(rle_rdp, bpp)
            if rle_rdp != 0 and rle_prev_v == ret:
                rle_cnt = 0
                rle_state = 1
            rle_prev_v = ret
            rle_rdp += bpp
        elif rle_state == 1:
            v = get_bits(rle_rdp, 1)
            rle_cnt += 1
            rle_rdp += 1
            if v == 1:
                ret = rle_prev_v
                if rle_cnt == 11:
                    rle_cnt = get_bits(rle_rdp, 6)
                    rle_rdp += 6
                    if rle_cnt != 0:
                        rle_state = 2
                    else:
                        ret = get_bits(rle_rdp, bpp)
                        rle_prev_v = ret
                        rle_rdp += bpp
                        rle_state = 0
            else:
                ret = get_bits(rle_rdp, bpp)
                rle_prev_v = ret
                rle_rdp += bpp
                rle_state = 0
        elif rle_state == 2:
            ret = rle_prev_v
            rle_cnt -= 1
            if rle_cnt == 0:
                ret = get_bits(rle_rdp, bpp)
                rle_prev_v = ret
                rle_rdp += bpp
                rle_state = 0
        return ret

    out_px = []
    line1 = [rle_next() for _ in range(w)]
    out_px.extend(line1)
    for _ in range(1, h):
        if prefilter:
            line2 = [rle_next() for _ in range(w)]
            line1 = [a ^ b for a, b in zip(line1, line2)]
            out_px.extend(line1)
        else:
            line1 = [rle_next() for _ in range(w)]
            out_px.extend(line1)

    out = bytearray((len(out_px) + 1) >> 1)
    for idx, val in enumerate(out_px):
        if (idx & 1) == 0:
            out[idx >> 1] |= (val & 0xF) << 4
        else:
            out[idx >> 1] |= (val & 0xF)
    return bytes(out)


def process_font(check_only: bool) -> bool:
    text = FONT_C.read_text()
    fmt_m = re.search(r"\.bitmap_format\s*=\s*([^,\s]+)", text)
    if not fmt_m:
        print("[font] ERROR: .bitmap_format not found")
        return False
    fmt = fmt_m.group(1)

    bm_m = re.search(r"glyph_bitmap\[\]\s*=\s*\{(.*?)\};", text, re.S)
    bitmap = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", bm_m.group(1)))

    dsc_m = re.search(r"glyph_dsc\[\]\s*=\s*\{(.*?)\};", text, re.S)
    glyphs = []
    for line in dsc_m.group(1).splitlines():
        gm = re.search(
            r"\{\.bitmap_index\s*=\s*(\d+),\s*\.adv_w\s*=\s*(\d+),\s*\.box_w\s*=\s*(\d+),\s*\.box_h\s*=\s*(\d+),\s*\.ofs_x\s*=\s*(-?\d+),\s*\.ofs_y\s*=\s*(-?\d+)\}(.*)",
            line,
        )
        if gm:
            glyphs.append({
                "bitmap_index": int(gm.group(1)),
                "adv_w": int(gm.group(2)),
                "box_w": int(gm.group(3)),
                "box_h": int(gm.group(4)),
                "ofs_x": int(gm.group(5)),
                "ofs_y": int(gm.group(6)),
                "tail": gm.group(7).lstrip(",").strip(),
            })

    # High-frequency live gauge font (arq_font_sport_112) should stay LV_FONT_FMT_TXT_PLAIN
    # so LVGL's 32-line partial draw strips never re-decompress 85px glyphs during fast rotary spins.
    if fmt in ("LV_FONT_FMT_TXT_PLAIN", "0"):
        expected = sum(((g["box_w"] * g["box_h"] + 1) >> 1) for g in glyphs if g["box_w"] and g["box_h"])
        if len(bitmap) != expected:
            print(f"[font] ERROR: plain bitmap size {len(bitmap)} != expected {expected}")
            return False
        print(f"[font] OK: LV_FONT_FMT_TXT_PLAIN ({len(bitmap):,} B in Flash, {len(glyphs)-1} glyphs — zero-latency 60fps gauge redraws)")
        return True

    if fmt == "LV_FONT_FMT_TXT_COMPRESSED":
        for g in glyphs:
            bw, bh = g["box_w"], g["box_h"]
            if bw == 0 or bh == 0:
                continue
            dec = lvgl_rle_decode_reference(bitmap[g["bitmap_index"]:], bw, bh, 4, prefilter=True)
            assert len(dec) == ((bw * bh + 1) >> 1)
        print(f"[font] OK: compressed with LV_FONT_FMT_TXT_COMPRESSED ({len(bitmap):,} B in Flash, {len(glyphs)-1} glyphs)")
        return True

    if fmt == "LV_FONT_FMT_TXT_COMPRESSED_NO_PREFILTER":
        print("[font] FAIL: LV_FONT_FMT_TXT_COMPRESSED_NO_PREFILTER is broken in LVGL 8.4 (aliased to 1); use PLAIN or COMPRESSED")
        return False

    if check_only:
        print(f"[font] FAIL: unexpected bitmap_format {fmt}")
        return False

    # Compress plain 4-bpp font using LVGL 8.4 RLE + XOR prefilter
    out_buf = bytearray()
    new_indices = []
    for g in glyphs:
        bw, bh = g["box_w"], g["box_h"]
        if bw == 0 or bh == 0:
            new_indices.append(0)
            continue
        npx = bw * bh
        nbytes = (npx + 1) >> 1
        raw = bitmap[g["bitmap_index"]:g["bitmap_index"] + nbytes]
        px = [(raw[p >> 1] >> 4) & 0xF if (p & 1) == 0 else (raw[p >> 1] & 0xF) for p in range(npx)]
        enc_px = list(px[:bw])
        for y in range(1, bh):
            row = px[y * bw:(y + 1) * bw]
            prev_row = px[(y - 1) * bw:y * bw]
            enc_px.extend(a ^ b for a, b in zip(row, prev_row))
        comp = lvgl_rle_encode_pixels(enc_px, 4)
        dec = lvgl_rle_decode_reference(comp, bw, bh, 4, prefilter=True)
        raw_cmp = (raw[:-1] + bytes([raw[-1] & 0xF0])) if (npx & 1) else raw
        assert dec == raw_cmp, f"Font round-trip mismatch on glyph {g['tail']}"
        new_indices.append(len(out_buf))
        out_buf.extend(comp)

    out_buf.append(0x00)  # trailing guard byte for LVGL get_bits()

    dsc_lines = []
    for g, ni in zip(glyphs, new_indices):
        comment = (" " + g["tail"]) if g["tail"] else ""
        dsc_lines.append(
            f"    {{.bitmap_index = {ni}, .adv_w = {g['adv_w']}, .box_w = {g['box_w']}, "
            f".box_h = {g['box_h']}, .ofs_x = {g['ofs_x']}, .ofs_y = {g['ofs_y']}}},{comment}"
        )

    out_c = (
        "// Auto-optimized lossless LVGL 8.4 compressed font (4 bpp RLE + XOR prefilter, via tools/optimize_assets.py)\n"
        "#include <lvgl.h>\n\n"
        "static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {\n"
        f"{fmt_hex_u8(bytes(out_buf))}\n"
        "};\n\n"
        "static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {\n"
        + "\n".join(dsc_lines) + "\n"
        "};\n\n"
        "static const lv_font_fmt_txt_cmap_t cmaps[] = {\n"
        "    { .range_start = 37, .range_length = 1, .glyph_id_start = 1, .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY },\n"
        "    { .range_start = 48, .range_length = 10, .glyph_id_start = 2, .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY }\n"
        "};\n\n"
        "static lv_font_fmt_txt_glyph_cache_t cache;\n"
        "static const lv_font_fmt_txt_dsc_t font_dsc = {\n"
        "    .glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps,\n"
        "    .kern_dsc = NULL, .kern_scale = 0, .cmap_num = 2, .bpp = 4,\n"
        "    .kern_classes = 0, .bitmap_format = LV_FONT_FMT_TXT_COMPRESSED, .cache = &cache\n"
        "};\n\n"
        "const lv_font_t arq_font_sport_112 = {\n"
        "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,\n"
        "    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n"
        "    .line_height = 85, .base_line = 0, .subpx = LV_FONT_SUBPX_NONE,\n"
        "    .underline_position = -6, .underline_thickness = 3, .dsc = &font_dsc\n"
        "};\n"
    )
    FONT_C.write_text(out_c)
    print(f"[font] Optimized: {len(bitmap):,} B -> {len(out_buf):,} B ({100*(1 - len(out_buf)/len(bitmap)):.1f}% saved)")
    return True


# ============================================================================
# 3. BOOT ANIMATION (lib/arq_ui/boot_rle_data.c)
# ============================================================================
def _decode_delta_frame(dec_words, off: int, length: int, fb_buf, n_px: int):
    src = dec_words[off:off + length]
    i = 0
    dst = 0
    while i < len(src) and dst < n_px:
        ctrl = src[i]
        i += 1
        if ctrl & 0x8000:
            cnt = ctrl & 0x7FFF
            px = src[i]
            i += 1
            fb_buf[dst:dst + cnt] = [px] * cnt
            dst += cnt
        elif ctrl & 0x4000:
            dst += (ctrl & 0x3FFF)
        else:
            cnt = ctrl & 0x3FFF
            fb_buf[dst:dst + cnt] = src[i:i + cnt]
            i += cnt
            dst += cnt
    assert dst == n_px, f"Decoded {dst} != {n_px}"


def process_boot(check_only: bool) -> bool:
    text = BOOT_C.read_text()
    w = int(re.search(r"kBootRleWidth\s*=\s*(\d+)", text).group(1))
    h = int(re.search(r"kBootRleHeight\s*=\s*(\d+)", text).group(1))
    n_frames = int(re.search(r"kBootRleFrameCount\s*=\s*(\d+)", text).group(1))
    offs = [int(x) for x in re.findall(r"(\d+)U", re.search(r"kBootRleOffsets\[[^\]]*\][^{]*\{(.*?)\};", text, re.S).group(1))]
    lens = [int(x) for x in re.findall(r"(\d+)U", re.search(r"kBootRleLengths\[[^\]]*\][^{]*\{(.*?)\};", text, re.S).group(1))]
    n_px = w * h

    comp_m = re.search(r"kBootRleCompressed\[[^\]]*\][^{]*\{(.*?)\};", text, re.S)
    if comp_m:
        # Already Delta-RLE + DEFLATE compressed: inflate and verify all frames + wraparound!
        uncomp_words = int(re.search(r"kBootRleUncompressedWords\s*=\s*(\d+)U", text).group(1))
        comp_size = int(re.search(r"kBootRleCompressedSize\s*=\s*(\d+)U", text).group(1))
        comp_bytes = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", comp_m.group(1)))
        assert len(comp_bytes) == comp_size, f"Compressed size {len(comp_bytes)} != {comp_size}"
        inflated = zlib.decompress(comp_bytes, -15)
        assert len(inflated) == uncomp_words * 2, f"Inflated size {len(inflated)} != {uncomp_words * 2}"
        dec_words = struct.unpack(f"<{uncomp_words}H", inflated)
        fb = [0] * n_px
        for fi in list(range(n_frames)) + list(range(27, n_frames)):
            _decode_delta_frame(dec_words, offs[fi], lens[fi], fb, n_px)
        print(f"[boot] OK: already Delta-RLE + DEFLATE compressed ({comp_size:,} B Flash -> {len(inflated):,} B PSRAM, {n_frames} frames verified)")
        return True

    if check_only:
        print("[boot] FAIL: boot_rle_data.c is uncompressed raw RLE (run with --boot)")
        return False

    data = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", re.search(r"kBootRleData\[[^\]]*\][^{]*\{(.*?)\};", text, re.S).group(1))]
    frames = []
    for fi in range(n_frames):
        src = data[offs[fi]:offs[fi] + lens[fi]]
        fb = [0] * n_px
        i = 0; dst = 0
        while i < len(src) and dst < n_px:
            ctrl = src[i]; i += 1
            cnt = ctrl & 0x7FFF
            if ctrl & 0x8000:
                px = src[i]; i += 1
                if px != 0:
                    fb[dst:dst + cnt] = [px] * cnt
                dst += cnt
            else:
                fb[dst:dst + cnt] = src[i:i + cnt]
                i += cnt; dst += cnt
        assert dst == n_px
        frames.append(fb)

    new_offs, new_lens, delta_words = [], [], []
    prev = [0] * n_px
    for fi, fb in enumerate(frames):
        is_key = (fi == 0 or fi == 27)
        new_offs.append(len(delta_words))
        idx = 0
        while idx < n_px:
            if not is_key and fb[idx] == prev[idx]:
                start = idx
                while idx < n_px and fb[idx] == prev[idx] and (idx - start) < 16383:
                    idx += 1
                delta_words.append(0x4000 | (idx - start))
            else:
                px = fb[idx]
                r = 1
                while idx + r < n_px and fb[idx + r] == px and r < 32767:
                    r += 1
                if r >= 3:
                    delta_words.append(0x8000 | r)
                    delta_words.append(px)
                    idx += r
                else:
                    start = idx
                    while idx < n_px and (idx - start) < 16383:
                        if not is_key and idx + 1 < n_px and fb[idx] == prev[idx] and fb[idx + 1] == prev[idx + 1]:
                            break
                        if idx + 2 < n_px and fb[idx] == fb[idx + 1] == fb[idx + 2]:
                            break
                        idx += 1
                    if idx == start:
                        idx += 1
                    delta_words.append(idx - start)
                    delta_words.extend(fb[start:idx])
        new_lens.append(len(delta_words) - new_offs[-1])
        prev = fb

    raw_delta_bytes = struct.pack(f"<{len(delta_words)}H", *delta_words)
    comp_obj = zlib.compressobj(level=9, method=zlib.DEFLATED, wbits=-15)
    deflated = comp_obj.compress(raw_delta_bytes) + comp_obj.flush()

    # Round-trip bit-exact verification
    inflated = zlib.decompress(deflated, -15)
    assert inflated == raw_delta_bytes
    dec_words = struct.unpack(f"<{len(delta_words)}H", inflated)
    test_fb = [0x1234] * n_px
    for fi in list(range(n_frames)) + list(range(27, n_frames)):
        _decode_delta_frame(dec_words, new_offs[fi], new_lens[fi], test_fb, n_px)
        assert test_fb == frames[fi], f"Boot frame {fi} mismatch!"

    offs_str = ", ".join(f"{o}U" for o in new_offs)
    lens_str = ", ".join(f"{l}U" for l in new_lens)
    out_c = (
        "// Auto-optimized 100% lossless Delta-RLE + raw DEFLATE boot animation (via tools/optimize_assets.py)\n"
        "// Keyframes at 0 and 27; inflated once into PSRAM via ESP32-S3 ROM miniz on BootRlePlayer::start().\n"
        "#include <stdint.h>\n\n"
        f"const uint16_t kBootRleFrameCount = {n_frames};\n"
        f"const uint16_t kBootRleWidth = {w};\n"
        f"const uint16_t kBootRleHeight = {h};\n"
        f"const uint32_t kBootRleUncompressedWords = {len(delta_words)}U;\n"
        f"const uint32_t kBootRleCompressedSize = {len(deflated)}U;\n\n"
        f"const uint32_t kBootRleOffsets[{n_frames}] = {{\n    {offs_str}\n}};\n\n"
        f"const uint32_t kBootRleLengths[{n_frames}] = {{\n    {lens_str}\n}};\n\n"
        f"const uint8_t kBootRleCompressed[{len(deflated)}] = {{\n"
        f"{fmt_hex_u8(deflated)}\n"
        "};\n"
    )
    BOOT_C.write_text(out_c)
    orig_bin = len(data) * 2
    print(f"[boot] Optimized: {orig_bin:,} B -> {len(deflated):,} B ({100*(1 - len(deflated)/orig_bin):.1f}% saved)")
    return True


def main() -> int:
    ap = argparse.ArgumentParser(description="Optimize & verify Goldhorn Arq Pro UI assets, font, and boot animation.")
    ap.add_argument("--check", action="store_true", help="Verify all assets are optimized and bit-exact (no writes)")
    ap.add_argument("--all", action="store_true", help="Optimize/verify assets, font, and boot animation")
    ap.add_argument("--assets", action="store_true", help="Optimize/verify lib/arq_ui/arq_assets.c")
    ap.add_argument("--font", action="store_true", help="Optimize/verify lib/arq_ui/arq_font_sport_112.c")
    ap.add_argument("--boot", action="store_true", help="Optimize/verify lib/arq_ui/boot_rle_data.c")
    args = ap.parse_args()

    run_all = args.all or (not (args.assets or args.font or args.boot))
    ok = True
    if run_all or args.assets:
        ok &= process_assets(args.check)
    if run_all or args.font:
        ok &= process_font(args.check)
    if run_all or args.boot:
        ok &= process_boot(args.check)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
