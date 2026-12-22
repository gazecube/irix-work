#!/usr/bin/env python3
import argparse
import math
import re
import sys
import xml.etree.ElementTree as ET

NAMED = {
    "iconcolor": "#c8c8c8",
    "shadowcolor": "#555555",
    "outlinecolor": "#000000",
}
CSS = {
    "black": "#000000", "white": "#ffffff", "red": "#ff0000",
    "green": "#008000", "lime": "#00ff00", "blue": "#0000ff",
    "yellow": "#ffff00", "gray": "#808080", "grey": "#808080",
    "silver": "#c0c0c0", "none": None,
}
NUM = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def nibble_rgb(k):
    """One half of color(-n): bits 0/1/2 = R/G/B, bit 3 = "dim" (levels 85/170
    in place of 0/255).  color(-n) is the low and high nibble of n, which the
    desktop dithers 50/50."""
    lo, hi = (85, 170) if k & 8 else (0, 255)
    return tuple(hi if k & m else lo for m in (1, 2, 4))


def ident():
    return [1.0, 0.0, 0.0, 1.0, 0.0, 0.0]


def mul(m, n):
    a, b, c, d, e, f = m
    A, B, C, D, E, F = n
    return [a * A + c * B, b * A + d * B, a * C + c * D, b * C + d * D,
            a * E + c * F + e, b * E + d * F + f]


def apply(m, x, y):
    return (m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5])


def parse_transform(text):
    m = ident()
    for name, args in re.findall(r"(\w+)\s*\(([^)]*)\)", text or ""):
        v = [float(x) for x in NUM.findall(args)]
        if name == "matrix" and len(v) == 6:
            t = v
        elif name == "translate":
            t = [1, 0, 0, 1, v[0], v[1] if len(v) > 1 else 0]
        elif name == "scale":
            t = [v[0], 0, 0, v[1] if len(v) > 1 else v[0], 0, 0]
        elif name == "rotate":
            r = math.radians(v[0])
            t = [math.cos(r), math.sin(r), -math.sin(r), math.cos(r), 0, 0]
            if len(v) == 3:
                t = mul(mul([1, 0, 0, 1, v[1], v[2]], t),
                        [1, 0, 0, 1, -v[1], -v[2]])
        elif name == "skewX":
            t = [1, 0, math.tan(math.radians(v[0])), 1, 0, 0]
        elif name == "skewY":
            t = [1, math.tan(math.radians(v[0])), 0, 1, 0, 0]
        else:
            continue
        m = mul(m, t)
    return m


def bez(p0, p1, p2, p3, steps):
    out = []
    for i in range(1, steps + 1):
        t = i / steps
        u = 1 - t
        out.append((u**3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0]
                    + t**3 * p3[0],
                    u**3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1]
                    + t**3 * p3[1]))
    return out


def arc_points(p0, rx, ry, phi, large, sweep, p1, steps):
    if rx == 0 or ry == 0:
        return [p1]
    rx, ry = abs(rx), abs(ry)
    phi = math.radians(phi)
    cp, sp = math.cos(phi), math.sin(phi)
    dx, dy = (p0[0] - p1[0]) / 2, (p0[1] - p1[1]) / 2
    x1 = cp * dx + sp * dy
    y1 = -sp * dx + cp * dy
    lam = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry)
    if lam > 1:
        s = math.sqrt(lam)
        rx, ry = rx * s, ry * s
    num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1
    den = rx * rx * y1 * y1 + ry * ry * x1 * x1
    co = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large == sweep:
        co = -co
    cxp = co * rx * y1 / ry
    cyp = -co * ry * x1 / rx
    cx = cp * cxp - sp * cyp + (p0[0] + p1[0]) / 2
    cy = sp * cxp + cp * cyp + (p0[1] + p1[1]) / 2

    def ang(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a

    th1 = ang(1, 0, (x1 - cxp) / rx, (y1 - cyp) / ry)
    dth = ang((x1 - cxp) / rx, (y1 - cyp) / ry, (-x1 - cxp) / rx,
              (-y1 - cyp) / ry)
    if not sweep and dth > 0:
        dth -= 2 * math.pi
    elif sweep and dth < 0:
        dth += 2 * math.pi
    out = []
    for i in range(1, steps + 1):
        t = th1 + dth * i / steps
        x = rx * math.cos(t)
        y = ry * math.sin(t)
        out.append((cp * x - sp * y + cx, sp * x + cp * y + cy))
    return out


def path_subpaths(d, steps):
    toks = re.findall(r"[MmLlHhVvCcSsQqTtAaZz]|" + NUM.pattern, d)
    i = 0
    subs = []
    cur = None
    pos = (0.0, 0.0)
    start = pos
    cmd = None
    last_ctrl = None
    last_cmd = None

    def num():
        nonlocal i
        v = float(toks[i])
        i += 1
        return v

    while i < len(toks):
        if re.match(r"[A-Za-z]", toks[i]):
            cmd = toks[i]
            i += 1
            if cmd in "Zz":
                if cur:
                    subs.append((cur, True))
                    cur = None
                pos = start
                last_cmd = cmd
                continue
        rel = cmd.islower()
        c = cmd.upper()
        if c == "M":
            x, y = num(), num()
            if rel:
                x, y = pos[0] + x, pos[1] + y
            if cur:
                subs.append((cur, False))
            pos = start = (x, y)
            cur = [pos]
            cmd = "l" if rel else "L"
        elif c == "L":
            x, y = num(), num()
            if rel:
                x, y = pos[0] + x, pos[1] + y
            pos = (x, y)
            cur = cur or [start]
            cur.append(pos)
        elif c == "H":
            x = num()
            pos = (pos[0] + x if rel else x, pos[1])
            cur = cur or [start]
            cur.append(pos)
        elif c == "V":
            y = num()
            pos = (pos[0], pos[1] + y if rel else y)
            cur = cur or [start]
            cur.append(pos)
        elif c in "CS":
            if c == "C":
                x1, y1 = num(), num()
                if rel:
                    x1, y1 = pos[0] + x1, pos[1] + y1
            else:
                if last_cmd and last_cmd.upper() in "CS" and last_ctrl:
                    x1, y1 = 2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]
                else:
                    x1, y1 = pos
            x2, y2, x, y = num(), num(), num(), num()
            if rel:
                x2, y2 = pos[0] + x2, pos[1] + y2
                x, y = pos[0] + x, pos[1] + y
            cur = cur or [start]
            cur.extend(bez(pos, (x1, y1), (x2, y2), (x, y), steps))
            last_ctrl = (x2, y2)
            pos = (x, y)
        elif c in "QT":
            if c == "Q":
                qx, qy = num(), num()
                if rel:
                    qx, qy = pos[0] + qx, pos[1] + qy
            else:
                if last_cmd and last_cmd.upper() in "QT" and last_ctrl:
                    qx, qy = 2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]
                else:
                    qx, qy = pos
            x, y = num(), num()
            if rel:
                x, y = pos[0] + x, pos[1] + y
            c1 = (pos[0] + 2 / 3 * (qx - pos[0]), pos[1] + 2 / 3 * (qy - pos[1]))
            c2 = (x + 2 / 3 * (qx - x), y + 2 / 3 * (qy - y))
            cur = cur or [start]
            cur.extend(bez(pos, c1, c2, (x, y), steps))
            last_ctrl = (qx, qy)
            pos = (x, y)
        elif c == "A":
            rx, ry, rot, lg, sw, x, y = (num(), num(), num(), num(), num(),
                                         num(), num())
            if rel:
                x, y = pos[0] + x, pos[1] + y
            cur = cur or [start]
            cur.extend(arc_points(pos, rx, ry, rot, int(lg), int(sw), (x, y),
                                  steps))
            pos = (x, y)
        last_cmd = cmd
    if cur:
        subs.append((cur, False))
    return subs


def area(p):
    return sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1]
               for i in range(len(p))) / 2.0


def inside(pt, poly):
    x, y = pt
    c = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            c = not c
        j = i
    return c


def merge_holes(subs):
    """subs: list of (pts, closed). Fold contours nested at odd depth into
    their parent as a bridged single polygon (even-odd rule)."""
    closed = [(p, c) for p, c in subs if c and len(p) >= 3]
    other = [(p, c) for p, c in subs if not (c and len(p) >= 3)]
    if len(closed) < 2:
        return subs
    depth = []
    parent = []
    for i, (p, _) in enumerate(closed):
        containers = [j for j, (q, _) in enumerate(closed)
                      if j != i and inside(p[0], q)]
        depth.append(len(containers))
        parent.append(min(containers, key=lambda j: abs(area(closed[j][0])))
                      if containers else None)
    outers = {}
    for i, (p, c) in enumerate(closed):
        if depth[i] % 2 == 0:
            outers[i] = [list(p)]
    for i, (p, c) in enumerate(closed):
        if depth[i] % 2 == 1:
            root = parent[i]
            while root is not None and depth[root] % 2 == 1:
                root = parent[root]
            if root in outers:
                outers[root].append(list(p))
    out = []
    for i, polys in outers.items():
        outer = polys[0]
        if area(outer) < 0:
            outer = outer[::-1]
        for hole in polys[1:]:
            if area(hole) > 0:
                hole = hole[::-1]
            best = None
            for a, pa in enumerate(outer):
                for b, pb in enumerate(hole):
                    d = (pa[0] - pb[0]) ** 2 + (pa[1] - pb[1]) ** 2
                    if best is None or d < best[0]:
                        best = (d, a, b)
            _, a, b = best
            outer = (outer[:a + 1] + hole[b:] + hole[:b + 1] + [outer[a]]
                     + outer[a + 1:])
        out.append((outer, True))
    return out + other


def ellipse_pts(cx, cy, rx, ry, steps):
    return [(cx + rx * math.cos(2 * math.pi * k / steps),
             cy + ry * math.sin(2 * math.pi * k / steps)) for k in range(steps)]


def stroke_polygons(pts, closed, w):
    """Stroke as filled polygons: one quad per segment plus a disc at sharp
    joins (flat colour, so overlaps are invisible)."""
    out = []
    n = len(pts)
    h = w / 2.0
    if closed and n >= 8:
        dirs = []
        for i in range(n):
            x0, y0 = pts[i]
            x1, y1 = pts[(i + 1) % n]
            ln = math.hypot(x1 - x0, y1 - y0) or 1.0
            dirs.append(((x1 - x0) / ln, (y1 - y0) / ln))
        smooth = all(dirs[i - 1][0] * dirs[i][0] + dirs[i - 1][1] * dirs[i][1]
                     > math.cos(math.radians(35)) for i in range(n))
        if smooth:
            outer, inner = [], []
            for i in range(n):
                n1 = (-dirs[i - 1][1], dirs[i - 1][0])
                n2 = (-dirs[i][1], dirs[i][0])
                k = h / (1.0 + n1[0] * n2[0] + n1[1] * n2[1])
                ox, oy = (n1[0] + n2[0]) * k, (n1[1] + n2[1]) * k
                outer.append((pts[i][0] + ox, pts[i][1] + oy))
                inner.append((pts[i][0] - ox, pts[i][1] - oy))
            return [p for p, _ in merge_holes([(outer, True), (inner, True)])]
    segs = [(pts[i], pts[(i + 1) % n]) for i in range(n if closed else n - 1)]
    for (x0, y0), (x1, y1) in segs:
        dx, dy = x1 - x0, y1 - y0
        ln = math.hypot(dx, dy)
        if ln == 0:
            continue
        nx, ny = -dy / ln * h, dx / ln * h
        out.append([(x0 + nx, y0 + ny), (x1 + nx, y1 + ny),
                    (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)])
    for i in range(n if closed else n):
        if not closed and i in (0, n - 1):
            sharp = True
        else:
            a, b, c = pts[i - 1], pts[i], pts[(i + 1) % n]
            v1 = (b[0] - a[0], b[1] - a[1])
            v2 = (c[0] - b[0], c[1] - b[1])
            l1, l2 = math.hypot(*v1), math.hypot(*v2)
            if not l1 or not l2:
                continue
            cosang = (v1[0] * v2[0] + v1[1] * v2[1]) / (l1 * l2)
            sharp = cosang < math.cos(math.radians(20))
        if sharp:
            out.append(ellipse_pts(pts[i][0], pts[i][1], h, h, 16))
    return out


def parse_style(el):
    st = {}
    for k in ("fill", "stroke", "opacity", "fill-opacity", "display"):
        if el.get(k) is not None:
            st[k] = el.get(k)
    for part in (el.get("style") or "").split(";"):
        if ":" in part:
            k, v = part.split(":", 1)
            st[k.strip()] = v.strip()
    return st


def norm_color(v):
    if v is None:
        return None
    v = v.strip().lower()
    if v in CSS:
        return CSS[v]
    if v.startswith("url(") or v == "currentcolor":
        return None
    if re.match(r"#[0-9a-f]{3}$", v):
        return "#" + "".join(ch * 2 for ch in v[1:])
    if re.match(r"#[0-9a-f]{6}$", v):
        return v
    m = re.match(r"rgb\(([^)]*)\)", v)
    if m:
        p = [x.strip() for x in m.group(1).split(",")]
        vals = [round(float(x[:-1]) * 2.55) if x.endswith("%") else int(float(x))
                for x in p[:3]]
        return "#%02x%02x%02x" % tuple(vals)
    return None


def stop_props(ch):
    props = {}
    for part in (ch.get("style") or "").split(";"):
        if ":" in part:
            k, v = part.split(":", 1)
            props[k.strip()] = v.strip()
    for k in ("stop-color", "stop-opacity"):
        if ch.get(k) is not None:
            props[k] = ch.get(k)
    return props


def gradient_colors(root):
    grads = {}
    for el in root.iter():
        tag = el.tag.split("}")[-1]
        if tag in ("linearGradient", "radialGradient"):
            stops = []
            for ch in el:
                if ch.tag.split("}")[-1] == "stop":
                    p = stop_props(ch)
                    c = norm_color(p.get("stop-color", "#000000"))
                    try:
                        a = float(p.get("stop-opacity", "1"))
                    except ValueError:
                        a = 1.0
                    if c:
                        stops.append((c, a))
            href = el.get("{http://www.w3.org/1999/xlink}href") or el.get("href")
            grads[el.get("id")] = (stops, href[1:] if href else None)
    out = {}
    for gid in grads:
        stops, href = grads[gid]
        seen = set()
        while not stops and href and href not in seen and href in grads:
            seen.add(href)
            stops, href = grads[href]
        if stops:
            n = len(stops)
            alpha = sum(a for _, a in stops) / n
            tot = sum(a for _, a in stops) or 1.0
            r = int(sum(int(c[1:3], 16) * a for c, a in stops) / tot)
            g = int(sum(int(c[3:5], 16) * a for c, a in stops) / tot)
            b = int(sum(int(c[5:7], 16) * a for c, a in stops) / tot)
            if min(a for _, a in stops) != max(a for _, a in stops):
                alpha = 0.0
            out[gid] = ("#%02x%02x%02x" % (r, g, b), alpha)
    return out


class Conv:
    def __init__(self, colors, steps, warn, hairline=2.0):
        self.hairline = hairline  # strokes thinner than this (icon units) stay 1-pixel lines
        self.grad = {}
        self.vbmax = 100.0
        self.colors = colors
        self.names = {v: k for k, v in colors.items()}
        self.steps = steps
        self.shapes = []
        self.warn = warn

    def resolve(self, v):
        c = norm_color(v)
        if c is None and v and v.strip().startswith("url("):
            gid = re.match(r"url\(\s*#([^)\s]+)", v.strip())
            gid = gid.group(1) if gid else None
            c = None
            if gid in self.grad:
                c, alpha = self.grad[gid]
                if alpha < 0.5:
                    self.warn("gradient #%s fades or is transparent (a shading "
                              "overlay); shape skipped" % gid)
                    return None
                self.warn("gradient #%s flattened to its average colour %s"
                          % (gid, c))
            else:
                self.warn("fill %s not supported; shape skipped" % v)
        return c

    def color_ref(self, hexv):
        if hexv in self.names:
            return self.names[hexv]
        r, g, b = (int(hexv[i:i + 2], 16) for i in (1, 3, 5))
        # A tinted dark colour (a dark green, say) is nearest a plain grey in
        # RGB distance; keep its hue by only considering colours whose
        # strongest channel matches (chroma of 8 or more counts as tinted).
        tinted = max(r, g, b) - min(r, g, b) >= 8
        dom = max(range(3), key=lambda i: (r, g, b)[i])
        best = None
        for n in range(2, 256):
            lo, hi = nibble_rgb(n & 15), nibble_rgb(n >> 4)
            avg = [(x + y) / 2.0 for x, y in zip(lo, hi)]
            if tinted and max(range(3), key=lambda i: avg[i]) != dom:
                continue
            if tinted and sorted(avg)[2] == sorted(avg)[1]:
                continue
            err = math.sqrt(sum((a - c) ** 2 for a, c in zip(avg, (r, g, b))))
            cost = err + (8.0 if lo != hi else 0.0)   # prefer undithered
            if best is None or cost < best[0]:
                best = (cost, n, err, lo != hi)
        self.warn("colour %s has no FTI name; using color(-%d)%s, error %.0f"
                  % (hexv, best[1], " (dithered)" if best[3] else "", best[2]))
        return str(-best[1])

    def walk(self, el, m, inherited):
        tag = el.tag.split("}")[-1]
        st = dict(inherited)
        st.update(parse_style(el))
        if st.get("display") == "none":
            return
        m = mul(m, parse_transform(el.get("transform")))
        if tag in ("g", "svg", "a", "switch"):
            for ch in el:
                self.walk(ch, m, st)
            return
        subs = []
        f = lambda k, d=0.0: float(NUM.findall(el.get(k, str(d)))[0])
        if tag == "rect":
            x, y, w, h = f("x"), f("y"), f("width"), f("height")
            rx = f("rx", f("ry")) if el.get("rx") or el.get("ry") else 0.0
            ry = f("ry", rx) if el.get("ry") else rx
            rx, ry = min(rx, w / 2), min(ry, h / 2)
            if rx > 0 and ry > 0:
                pts = []
                for cx, cy, a0 in ((x + w - rx, y + ry, -90), (x + w - rx, y + h - ry, 0),
                                   (x + rx, y + h - ry, 90), (x + rx, y + ry, 180)):
                    for k in range(self.steps + 1):
                        t = math.radians(a0 + 90.0 * k / self.steps)
                        pts.append((cx + rx * math.cos(t), cy + ry * math.sin(t)))
                subs = [(pts, True)]
            else:
                subs = [([(x, y), (x + w, y), (x + w, y + h), (x, y + h)], True)]
        elif tag == "circle":
            subs = [(ellipse_pts(f("cx"), f("cy"), f("r"), f("r"), self.steps * 4),
                     True)]
        elif tag == "ellipse":
            subs = [(ellipse_pts(f("cx"), f("cy"), f("rx"), f("ry"), self.steps * 4),
                     True)]
        elif tag in ("polygon", "polyline"):
            v = [float(x) for x in NUM.findall(el.get("points", ""))]
            pts = list(zip(v[0::2], v[1::2]))
            subs = [(pts, tag == "polygon")]
        elif tag == "line":
            subs = [([(f("x1"), f("y1")), (f("x2"), f("y2"))], False)]
        elif tag == "path":
            subs = path_subpaths(el.get("d", ""), self.steps)
        else:
            return
        def num(key, default=1.0):
            try:
                return float(st.get(key, default))
            except ValueError:
                return default

        base = num("opacity")
        fill = self.resolve(st.get("fill", "#000000"))
        stroke = self.resolve(st.get("stroke"))
        if base * num("fill-opacity") < 0.5:
            fill = None
        if base * num("stroke-opacity") < 0.5:
            stroke = None
        sw = 0.0
        if stroke:
            sw = num("stroke-width", 1.0) * math.sqrt(abs(m[0] * m[3] - m[1] * m[2]))
        if not fill and not stroke:
            return
        subs = [([apply(m, x, y) for x, y in pts], closed) for pts, closed in subs]
        fixed = []
        for pts, closed in subs:
            if (len(pts) >= 4 and
                    math.hypot(pts[0][0] - pts[-1][0], pts[0][1] - pts[-1][1])
                    < 1e-3 * self.vbmax):
                pts, closed = pts[:-1], True
            fixed.append((pts, closed))
        subs = fixed
        thick = stroke and sw * 100.0 / self.vbmax > self.hairline
        if fill and (not stroke or thick):
            filled = merge_holes(subs)
        else:
            filled = subs
        if fill and stroke and not thick and len(subs) > 1:
            self.warn("%s: holes with an outline are not merged" % (el.get("id") or tag))
        for pts, closed in filled:
            if len(pts) >= 2 and pts[0] == pts[-1]:
                pts = pts[:-1]
            if len(pts) < 2:
                continue
            self.shapes.append((el.get("id") or tag, pts, closed, fill,
                                None if thick else stroke))
        if thick:
            for pts, closed in subs:
                if len(pts) >= 2 and pts[0] == pts[-1]:
                    pts = pts[:-1]
                for q in stroke_polygons(pts, closed, sw):
                    self.shapes.append((el.get("id") or tag, q, True, stroke, None))

    def emit(self, root):
        vb = [float(x) for x in NUM.findall(root.get("viewBox", ""))]
        if len(vb) != 4:
            w = float(NUM.findall(root.get("width", "100"))[0])
            h = float(NUM.findall(root.get("height", "100"))[0])
            vb = [0, 0, w, h]
        self.vbmax = max(vb[2], vb[3])
        self.grad = gradient_colors(root)
        if any(e.tag.split("}")[-1] in ("mask", "clipPath", "filter")
               for e in root.iter()):
            self.warn("mask/clipPath/filter are ignored; flatten them to "
                      "plain paths in Inkscape (Path > Intersection/Difference)")
        self.walk(root, ident(), {})
        s = 100.0 / max(vb[2], vb[3])
        ox = (100.0 - vb[2] * s) / 2
        oy = (100.0 - vb[3] * s) / 2
        out = []
        for name, pts, closed, fill, stroke in self.shapes:
            q = [((x - vb[0]) * s + ox, 100.0 - ((y - vb[1]) * s + oy))
                 for x, y in pts]
            out.append("#\t%s" % name)
            if closed and len(q) >= 3 and fill:
                col = self.color_ref(fill)
                out.append("\t\tcolor(%s);" % col)
                if stroke:
                    out.append("\t\tbgnoutlinepolygon();")
                else:
                    out.append("\t\tbgnpolygon();")
                out.extend("\t\t\tvertex(%.2f, %.2f);" % p for p in q)
                if stroke:
                    out.append("\t\tendoutlinepolygon(%s);"
                               % self.color_ref(stroke))
                else:
                    out.append("\t\tendpolygon();")
            elif stroke:
                out.append("\t\tcolor(%s);" % self.color_ref(stroke))
                out.append("\t\tbgn%sline();" % ("closed" if closed else ""))
                out.extend("\t\t\tvertex(%.2f, %.2f);" % p for p in q)
                out.append("\t\tend%sline();" % ("closed" if closed else ""))
            out.append("")
        return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(
        description="Convert a flat SVG to an IRIX .fti icon. Circles, "
                    "ellipses, rectangles, curves and arcs are flattened to "
                    "polygons; transforms are applied; the viewBox is fitted "
                    "to the 0..100 icon grid (y up).")
    ap.add_argument("svg")
    ap.add_argument("fti", nargs="?")
    ap.add_argument("--steps", type=int, default=12,
                    help="segments per curve or per circle quadrant (default 12)")
    ap.add_argument("--hairline", type=float, default=2.0,
                    help="strokes thinner than this many icon units (of 100) "
                         "stay 1-pixel lines at every zoom; thicker ones "
                         "become polygons that scale with the icon "
                         "(default 2.0; try 0.2 for thin outlines that grow "
                         "with zoom)")
    ap.add_argument("--color", action="append", default=[],
                    help="name=#rrggbb: fills of this colour become color(name)")
    a = ap.parse_args()
    colors = dict(NAMED)
    for c in a.color:
        k, v = c.split("=", 1)
        colors[k] = v.lower()
    seen = set()

    def warn(msg):
        if msg not in seen:
            seen.add(msg)
            sys.stderr.write("svg2fti: %s\n" % msg)

    root = ET.parse(a.svg).getroot()
    text = Conv(colors, a.steps, warn, a.hairline).emit(root)
    if a.fti:
        open(a.fti, "w").write(text)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
