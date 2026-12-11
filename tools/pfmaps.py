#!/usr/bin/env python3
"""
pfmaps.py - make PicoRadar map packs for the PicoCalc's SD card.

Fetches map tiles once (on your PC) for an area and a range of zoom
levels, converts them to RGB565 and writes one pack file per zoom level:

    CARD/PICORADAR/MAPS/<SET>/INFO.TXT
    CARD/PICORADAR/MAPS/<SET>/Z<zoom>.PFT

No accounts or API keys: every source below is free to use without one,
for a small personal cache.  Please keep the areas modest (the script
waits between downloads and keeps a cache so nothing is fetched twice).

Examples
    # topographic map, 120 km around home, zoom 6-11
    python3 tools/pfmaps.py --source topo --lat 51.1124 --lon -0.1831 \
        --radius-km 120 --zooms 6-11 --card ~/CLAUDE/pico/picoradar-card
    # add closer detail (zoom 12-13) for 30 km around home to the same set
    python3 tools/pfmaps.py --source topo --lat 51.1124 --lon -0.1831 \
        --radius-km 30 --zooms 12-13 --card ~/CLAUDE/pico/picoradar-card
    # satellite
    python3 tools/pfmaps.py --source satellite --lat 51.1124 --lon -0.1831 \
        --radius-km 60 --zooms 7-12 --card ~/CLAUDE/pico/picoradar-card
    # tiles you already have, as DIR/z/x/y.png (or .jpg)
    python3 tools/pfmaps.py --from-dir ~/tiles --set MYMAP --name "My map" \
        --lat 51.11 --lon -0.18 --radius-km 50 --zooms 8-12 --card ...

Licence: 0BSD (see COPYING).
"""
import argparse
import io
import math
import os
import struct
import sys
import time
import urllib.request

try:
    from PIL import Image
except ImportError:
    sys.exit("needs Pillow:  pip install pillow")

UA = "PicoRadar-pfmaps/0.1 (personal offline cache for a handheld)"

# name: (folder, display name, url, attribution, max zoom)
SOURCES = {
    "topo": ("TOPO", "OpenTopoMap",
             "https://{abc}.tile.opentopomap.org/{z}/{x}/{y}.png",
             "(c) OpenTopoMap (CC-BY-SA), OpenStreetMap", 17),
    "satellite": ("SAT", "Satellite (Esri)",
                  "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}",
                  "Esri, Maxar, Earthstar Geographics", 18),
    "osm": ("OSM", "OpenStreetMap",
            "https://tile.openstreetmap.org/{z}/{x}/{y}.png",
            "(c) OpenStreetMap contributors", 19),
    # CARTO wants a key since September 2026: Esri's grey canvases don't
    "light": ("EGREY", "Light grey (Esri)",
              "https://server.arcgisonline.com/ArcGIS/rest/services/Canvas/World_Light_Gray_Base/MapServer/tile/{z}/{y}/{x}",
              "Esri, HERE, Garmin, (c) OpenStreetMap", 16),
    "dark": ("EDARK", "Dark grey (Esri)",
             "https://server.arcgisonline.com/ArcGIS/rest/services/Canvas/World_Dark_Gray_Base/MapServer/tile/{z}/{y}/{x}",
             "Esri, HERE, Garmin, (c) OpenStreetMap", 16),
}


def tile_xy(lat, lon, z):
    n = 2 ** z
    lat = max(min(lat, 85.05), -85.05)
    s = math.sin(math.radians(lat))
    x = (lon + 180.0) / 360.0 * n
    y = (0.5 - math.log((1 + s) / (1 - s)) / (4 * math.pi)) * n
    return x, y


def tile_range(lat, lon, radius_km, z):
    dlat = radius_km / 111.32
    dlon = radius_km / (111.32 * max(math.cos(math.radians(lat)), 0.01))
    x0, y0 = tile_xy(lat + dlat, lon - dlon, z)
    x1, y1 = tile_xy(lat - dlat, lon + dlon, z)
    n = 2 ** z
    return (max(int(x0), 0), max(int(y0), 0), min(int(x1), n - 1), min(int(y1), n - 1))


def to565(img, dim):
    img = img.convert("RGB")
    if img.size != (256, 256):
        img = img.resize((256, 256), Image.LANCZOS)
    out = bytearray(256 * 256 * 2)
    px = img.tobytes()
    o = 0
    for i in range(0, len(px), 3):
        r, g, b = px[i], px[i + 1], px[i + 2]
        if dim != 1.0:
            r, g, b = int(r * dim), int(g * dim), int(b * dim)
        v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        out[o] = v & 0xFF
        out[o + 1] = v >> 8
        o += 2
    return bytes(out)


class Fetcher:
    def __init__(self, url, cache, delay):
        self.url, self.cache, self.delay = url, cache, delay
        self.n = 0
        self.last = 0.0

    def get(self, z, x, y):
        path = os.path.join(self.cache, str(z), str(x), "%d.img" % y)
        if os.path.exists(path):
            with open(path, "rb") as f:
                return f.read()
        wait = self.delay - (time.time() - self.last)
        if wait > 0:
            time.sleep(wait)
        url = self.url.format(z=z, x=x, y=y, abc="abc"[(x + y) % 3])
        req = urllib.request.Request(url, headers={"User-Agent": UA})
        for attempt in range(3):
            try:
                with urllib.request.urlopen(req, timeout=30) as r:
                    data = r.read()
                break
            except Exception as e:
                if getattr(e, "code", 0) == 404:
                    return None
                if attempt == 2:
                    print("  failed %s: %s" % (url, e))
                    return None
                time.sleep(2 + attempt * 3)
        self.last = time.time()
        self.n += 1
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        return data


def from_dir(root):
    def get(z, x, y):
        for ext in ("png", "jpg", "jpeg", "webp"):
            p = os.path.join(root, str(z), str(x), "%d.%s" % (y, ext))
            if os.path.exists(p):
                with open(p, "rb") as f:
                    return f.read()
        return None
    return get


def write_pack(path, z, x0, y0, x1, y1, get, dim):
    nx, ny = x1 - x0 + 1, y1 - y0 + 1
    head = b"PFT1" + struct.pack("<B3xIIII", z, x0, y0, nx, ny)
    offsets = [0] * (nx * ny)
    tmp = path + ".tmp"
    got = 0
    with open(tmp, "wb") as f:
        f.write(head)
        f.write(b"\0" * 4 * nx * ny)
        for ty in range(y0, y1 + 1):
            for tx in range(x0, x1 + 1):
                data = get(z, tx, ty)
                if not data:
                    continue
                try:
                    img = Image.open(io.BytesIO(data))
                    raw = to565(img, dim)
                except Exception as e:
                    print("  bad tile %d/%d/%d: %s" % (z, tx, ty, e))
                    continue
                offsets[(ty - y0) * nx + (tx - x0)] = f.tell()
                f.write(raw)
                got += 1
            print("  z%d row %d/%d  (%d tiles)" % (z, ty - y0 + 1, ny, got), end="\r")
        f.seek(len(head))
        f.write(struct.pack("<%dI" % (nx * ny), *offsets))
    print()
    if not got:
        os.remove(tmp)
        return 0
    os.replace(tmp, path)
    return got


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--source", choices=sorted(SOURCES), default="topo")
    ap.add_argument("--from-dir", help="use tiles from DIR/z/x/y.png instead of downloading")
    ap.add_argument("--lat", type=float, required=True)
    ap.add_argument("--lon", type=float, required=True)
    ap.add_argument("--radius-km", type=float, default=80)
    ap.add_argument("--zooms", default="6-11", help="e.g. 6-11 or 12")
    ap.add_argument("--card", required=True, help="the SD card root (or a folder to copy to it)")
    ap.add_argument("--set", help="folder name on the card (default from the source)")
    ap.add_argument("--name", help="name shown in PicoRadar")
    ap.add_argument("--attribution", help="credit line shown on the map")
    ap.add_argument("--dim", type=float, default=1.0, help="darken the map (0.7) so aircraft stand out")
    ap.add_argument("--delay", type=float, default=0.3, help="seconds between downloads")
    ap.add_argument("--cache", default=os.path.expanduser("~/.cache/pfmaps"))
    ap.add_argument("--yes", action="store_true", help="don't ask before big downloads")
    a = ap.parse_args()

    folder, name, url, attrib, maxz = SOURCES[a.source]
    if a.from_dir:
        folder, name, attrib = a.set or "MYMAP", a.name or "My map", a.attribution or ""
        get = from_dir(a.from_dir)
        fetcher = None
    else:
        fetcher = Fetcher(url, os.path.join(a.cache, a.source), a.delay)
        get = fetcher.get
    folder = (a.set or folder).upper()[:15]
    name = a.name or name
    attrib = a.attribution or attrib

    if "-" in a.zooms:
        z0, z1 = (int(v) for v in a.zooms.split("-"))
    else:
        z0 = z1 = int(a.zooms)
    if z0 < 3 or z1 > 16 or z0 > z1:
        sys.exit("zoom levels 3 to 16")
    if z1 > maxz:
        sys.exit("%s goes up to zoom %d" % (a.source, maxz))

    plan = []
    total = 0
    for z in range(z0, z1 + 1):
        x0, y0, x1, y1 = tile_range(a.lat, a.lon, a.radius_km, z)
        n = (x1 - x0 + 1) * (y1 - y0 + 1)
        plan.append((z, x0, y0, x1, y1, n))
        total += n
        print("zoom %2d: %4d tiles  (%.0f MB)" % (z, n, n * 0.128))
    print("total %d tiles, about %.0f MB on the card" % (total, total * 0.128))
    if fetcher and total > 3000 and not a.yes:
        if input("That is a lot of tiles to fetch. Go on? [y/N] ").lower() != "y":
            return

    out = os.path.join(a.card, "PICORADAR", "MAPS", folder)
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "INFO.TXT"), "w") as f:
        f.write("name=%s\nattribution=%s\n" % (name, attrib))
    for z, x0, y0, x1, y1, n in plan:
        got = write_pack(os.path.join(out, "Z%d.PFT" % z), z, x0, y0, x1, y1, get, a.dim)
        print("zoom %d: %d of %d tiles" % (z, got, n))
    if fetcher:
        print("downloaded %d tiles (the rest came from %s)" % (fetcher.n, fetcher.cache))
    print("done: copy %s to the card" % os.path.join(a.card, "PICORADAR"))


if __name__ == "__main__":
    main()
