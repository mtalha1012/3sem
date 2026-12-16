"""Build static/geant-map.js, the Europe base map and GEANT node positions for VNE Studio.

Input: Natural Earth 50m countries (public domain) from the npm package world-atlas 2.0.2.
Usage: python build_geant_map.py countries-50m.json geant-map.js
"""
import json
import math
import re
import sys

R = 6371.0          # earth radius in km
UNIT = 0.4          # map units per km
LON0, LAT0 = 12.0, 52.0
BOX = (-45.0, 15.0, 75.0, 80.0)   # lon min, lat min, lon max, lat max kept in the file

# GEANT PoPs by the label in Geant.gml, latitude and longitude, the three without coordinates use their capital
# PoPs on a coast or a border are moved a little inland so the whole dot sits on its own country
POPS = {
    "NL": (52.2, 5.4), "BE": (50.85045, 4.34878), "DK": (56.2, 9.3), "PL": (52.41667, 16.96667),
    "DE": (50.11667, 8.68333), "CZ": (50.08804, 14.42076), "LU": (49.61167, 6.13), "FR": (48.85341, 2.3488),
    "CH": (46.94809, 7.44744), "IT": (45.46427, 9.18951), "UA": (50.4501, 30.5234), "MD": (47.0105, 28.8638),
    "BG": (42.69751, 23.32415), "RO": (44.43225, 26.10626), "TR": (39.05901, 34.91155), "GR": (39.4, 22.0),
    "CY": (34.9, 32.75), "IL": (30.85, 34.8), "MT": (35.90917, 14.42556), "BY": (53.9006, 27.5590),
    "MK": (41.6, 21.7), "ME": (42.85, 19.15), "HU": (47.49801, 19.03991), "SK": (48.74, 19.15),
    "PT": (39.1, -8.4), "ES": (40.4165, -3.70256), "RS": (44.80401, 20.46513), "HR": (45.75, 16.35),
    "SL": (46.05108, 14.50513), "AT": (48.20849, 16.37208), "LT": (54.9, 23.9), "RU": (55.75222, 37.61556),
    "IS": (64.25, -20.7), "IE": (53.35, -7.0), "UK": (51.50853, -0.12574), "NO": (62.0, 10.0),
    "SE": (59.45, 17.2), "FI": (60.75, 23.0), "EE": (59.1, 25.2), "LV": (56.85, 24.6),
}
MEMBER_NAMES = {
    "Netherlands", "Belgium", "Denmark", "Poland", "Germany", "Czechia", "Luxembourg", "France", "Switzerland", "Italy",
    "Ukraine", "Moldova", "Bulgaria", "Romania", "Turkey", "Greece", "Cyprus", "Israel", "Malta", "Belarus",
    "North Macedonia", "Macedonia", "Montenegro", "Hungary", "Slovakia", "Portugal", "Spain", "Serbia", "Croatia", "Slovenia",
    "Austria", "Lithuania", "Russia", "Iceland", "Ireland", "United Kingdom", "Norway", "Sweden", "Finland",
    "Estonia", "Latvia",
}


# Lambert azimuthal equal area, the projection of the European standard map, x east and y south in map units
def project(lon, lat):
    p, l = math.radians(lat), math.radians(lon - LON0)
    p0 = math.radians(LAT0)
    k = math.sqrt(2 / (1 + math.sin(p0) * math.sin(p) + math.cos(p0) * math.cos(p) * math.cos(l)))
    x = R * k * math.cos(p) * math.sin(l)
    y = R * k * (math.cos(p0) * math.sin(p) - math.sin(p0) * math.cos(p) * math.cos(l))
    return x * UNIT, -y * UNIT


# Decode the arcs of a TopoJSON file into lists of longitude and latitude points
def decode_arcs(topo):
    sx, sy = topo["transform"]["scale"]
    tx, ty = topo["transform"]["translate"]
    arcs = []
    for arc in topo["arcs"]:
        x = y = 0
        pts = []
        for dx, dy in arc:
            x += dx
            y += dy
            pts.append((x * sx + tx, y * sy + ty))
        arcs.append(pts)
    return arcs


# Join the arcs of one ring
def ring_points(arcs, ids):
    pts = []
    for i in ids:
        a = arcs[i] if i >= 0 else arcs[~i][::-1]
        pts.extend(a if not pts else a[1:])
    return pts


# Cut a ring to a rectangle in longitude and latitude, Sutherland and Hodgman
def clip_ring(pts, box):
    x0, y0, x1, y1 = box
    edges = [
        (lambda p: p[0] >= x0, lambda a, b: (x0, a[1] + (b[1] - a[1]) * (x0 - a[0]) / (b[0] - a[0]))),
        (lambda p: p[0] <= x1, lambda a, b: (x1, a[1] + (b[1] - a[1]) * (x1 - a[0]) / (b[0] - a[0]))),
        (lambda p: p[1] >= y0, lambda a, b: (a[0] + (b[0] - a[0]) * (y0 - a[1]) / (b[1] - a[1]), y0)),
        (lambda p: p[1] <= y1, lambda a, b: (a[0] + (b[0] - a[0]) * (y1 - a[1]) / (b[1] - a[1]), y1)),
    ]
    for inside, cut in edges:
        out = []
        for i, cur in enumerate(pts):
            prev = pts[i - 1]
            if inside(cur):
                if not inside(prev):
                    out.append(cut(prev, cur))
                out.append(cur)
            elif inside(prev):
                out.append(cut(prev, cur))
        pts = out
        if not pts:
            break
    return pts


# Drop points that lie within a tolerance of the line between their neighbours, Douglas and Peucker
def simplify(pts, tol):
    if len(pts) < 5:
        return pts
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    while stack:
        a, b = stack.pop()
        ax, ay = pts[a]
        bx, by = pts[b]
        dx, dy = bx - ax, by - ay
        norm = math.hypot(dx, dy) or 1e-9
        far, at = 0.0, -1
        for i in range(a + 1, b):
            d = abs(dy * (pts[i][0] - ax) - dx * (pts[i][1] - ay)) / norm
            if d > far:
                far, at = d, i
        if far > tol:
            keep[at] = True
            stack.extend([(a, at), (at, b)])
    return [p for p, k in zip(pts, keep) if k]


# SVG path text for a ring
def ring_path(pts):
    return "M" + "L".join(f"{x:.1f} {y:.1f}" for x, y in pts) + "Z"


# A line of constant latitude or longitude as a path, with many points so that it curves
def graticule():
    paths = []
    for lat in range(20, 81, 10):
        pts = [project(lon / 2, lat) for lon in range(-90, 151)]
        paths.append("M" + "L".join(f"{x:.1f} {y:.1f}" for x, y in pts))
    for lon in range(-40, 71, 10):
        pts = [project(lon, lat / 2) for lat in range(40, 161)]
        paths.append("M" + "L".join(f"{x:.1f} {y:.1f}" for x, y in pts))
    return paths


def main(src, dst):
    topo = json.load(open(src, encoding="utf-8"))
    arcs = decode_arcs(topo)
    countries = []
    for geom in topo["objects"]["countries"]["geometries"]:
        name = geom["properties"]["name"]
        polys = geom["arcs"] if geom["type"] == "MultiPolygon" else [geom["arcs"]] if geom["type"] == "Polygon" else []
        parts = []
        for poly in polys:
            for k, ring in enumerate(poly):
                pts = clip_ring(ring_points(arcs, ring), BOX)
                if len(pts) < 3:
                    continue
                full = [project(lon, lat) for lon, lat in pts]
                mid = len(full) // 2
                proj = simplify(full[:mid + 1], 0.45)[:-1] + simplify(full[mid:] + full[:1], 0.45)[:-1]
                if len(proj) >= 3:
                    parts.append(ring_path(proj))
        if parts:
            countries.append({"name": name, "member": name in MEMBER_NAMES, "d": "".join(parts)})
    coords = {code: [round(v, 1) for v in project(lon, lat)] for code, (lat, lon) in POPS.items()}
    data = {"countries": countries, "graticule": graticule(), "coords": coords, "unit": UNIT}
    with open(dst, "w", encoding="utf-8") as f:
        f.write("// Europe base map for the GEANT network, made by build_geant_map.py from Natural Earth 50m (public domain)\n")
        f.write("window.GEANT_MAP = " + json.dumps(data, separators=(",", ":")) + ";\n")
    print(len(countries), "countries", len(open(dst, encoding="utf-8").read()) // 1024, "KB")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
