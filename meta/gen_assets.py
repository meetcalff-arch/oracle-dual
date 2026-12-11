import struct, zlib, math

def write_png(path, w, h, rgba):
    raw = b"".join(b"\x00" + rgba[y*w*4:(y+1)*w*4] for y in range(h))
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

def draw_triforce_png(path, w, h, bg, sz):
    buf = bytearray(w * h * 4)
    for i in range(w * h):
        buf[i*4:i*4+4] = bytes(bg)
    cx, top_y = w / 2.0, (h - sz * math.sqrt(3)) / 2.0
    th = sz * math.sqrt(3) / 2.0
    tris = [
        (cx, top_y, cx - sz/2, top_y + th, cx + sz/2, top_y + th),
        (cx - sz/2, top_y + th, cx - sz, top_y + th*2, cx, top_y + th*2),
        (cx + sz/2, top_y + th, cx, top_y + th*2, cx + sz, top_y + th*2),
    ]
    def inside(px, py, x1, y1, x2, y2, x3, y3):
        d1 = (px - x2)*(y1 - y2) - (x1 - x2)*(py - y2)
        d2 = (px - x3)*(y2 - y3) - (x2 - x3)*(py - y3)
        d3 = (px - x1)*(y3 - y1) - (x3 - x1)*(py - y1)
        return not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0))
    for y in range(h):
        for x in range(w):
            for t in tris:
                if inside(x + 0.5, y + 0.5, *t):
                    idx = (y * w + x) * 4
                    buf[idx:idx+4] = b"\xf0\xb8\x20\xff"
                    break
    write_png(path, w, h, buf)

draw_triforce_png("meta/icon.png", 48, 48, (32, 44, 68, 255), 18)
draw_triforce_png("meta/banner.png", 256, 128, (24, 34, 54, 255), 48)
