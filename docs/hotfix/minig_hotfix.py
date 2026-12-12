#!/usr/bin/env python3
"""minig_hotfix.py: the pictures of the Mini G GPIO0 hotfix (docs/hotfix/minig-hotfix-{g,g2g3}-{en,ru}.png).

The bottom side of the board as KiCad plots it (kicad-cli, mirrored: as you see the board turned over), a part of it
cropped, and over it the wire in the look of Fritzing: GPIO0 of the ESP-12 (R52 pad 1, or U17 pin 18) through a
resistor of 330 ohm to the net CONF_IO3 of FPGA pin P12: test point TP12 on rev G2 / G3, pin 7 (HOLD#) of the
configuration flash U20 on rev G (no TP12 there). The boards come from the git history of karabas-mini-pcb; pad
positions and nets from the .kicad_pcb.

  minig_hotfix.py KARABAS_MINI_PCB_REPO OUT_DIR
"""
import math, os, re, subprocess, sys, tempfile

# rev: commit of karabas-mini-pcb, the target pad (ref, pad) on CONF_IO3
REVS = {
    "g2g3": dict(commit="dda789b", target=("TP12", "1"), rev="rev G2 / G3"),
    "g": dict(commit="e4a938d", target=("U20", "7"), rev="rev G"),
}
TEXT = {
    "en": dict(title="Karabas Go Mini %s: the GPIO0 wire (bottom side)",
               r52="R52 pad 1: GPIO0 of the module", u17="or U17 pin 18 (dashed ring)",
               g2g3="TP12, marked IO3 (FPGA P12)", g="U20 pin 7 (HOLD# of the flash, FPGA P12)",
               res="330 ohm (300-470)",
               note="Only the ESP Flash core pulls this line low; all other cores keep it high."),
    "ru": dict(title="Karabas Go Mini %s: проводок GPIO0 (нижняя сторона)",
               r52="R52, площадка 1: GPIO0", u17="или U17, ножка 18 (пунктир)",
               g2g3="TP12, подпись IO3 (FPGA P12)", g="U20, ножка 7 (HOLD# флешки, FPGA P12)",
               res="330 Ом (300-470)",
               note="В 0 эту линию опускает только ядро ESP Flash, остальные держат 1."),
}


def footprint(s, ref):
    i = s.find('"Reference" "%s"' % ref)
    j = s.rfind("(footprint ", 0, i)
    d = 0
    for k in range(j, len(s)):
        d += {"(": 1, ")": -1}.get(s[k], 0)
        if d == 0:
            return s[j:k + 1]


def pad_xy(s, ref, pad):
    t = footprint(s, ref)
    x, y, a = re.search(r"\(at ([\-\d.]+) ([\-\d.]+)(?: ([\-\d.]+))?\)", t).groups()
    m = re.search(r'\(pad "%s".*?\(at ([\-\d.]+) ([\-\d.]+)' % pad, t, re.S)
    px, py = float(m.group(1)), float(m.group(2))
    r = math.radians(float(a or 0))
    # KiCad: positive angles turn counter-clockwise on the screen (y down)
    return (float(x) + px * math.cos(r) + py * math.sin(r), float(y) - px * math.sin(r) + py * math.cos(r))


def net_of(s, ref, pad):
    m = re.search(r'\(pad "%s".*?\(net (?:\d+ )?"([^"]+)"\)' % pad, footprint(s, ref), re.S)
    return m.group(1)


def main(repo, out):
    for key, rv in REVS.items():
        draw(repo, out, key, rv)


def draw(repo, out, key, rv):
    with tempfile.TemporaryDirectory() as tmp:
        pcb = os.path.join(tmp, "b.kicad_pcb")
        s = subprocess.run(["git", "-C", repo, "show", rv["commit"] + ":karabas-mini.kicad_pcb"], check=True,
                           capture_output=True, text=True).stdout
        open(pcb, "w").write(s)
        assert net_of(s, "R52", "1") == "Net-(U17-GPIO0)" and net_of(s, "U17", "18") == "Net-(U17-GPIO0)"
        assert net_of(s, *rv["target"]) == "CONF_IO3"
        bsvg = os.path.join(tmp, "b.svg")
        subprocess.run(["kicad-cli", "pcb", "export", "svg", "--mode-single", "-o", bsvg, "-l",
                        "B.Cu,B.Mask,B.Silkscreen,Edge.Cuts", "--mirror", "--page-size-mode", "2",
                        "--exclude-drawing-sheet", pcb], check=True, capture_output=True)
        board = open(bsvg).read()
    body = board[board.index(">", board.index("<svg")) + 1:board.rindex("</svg>")]
    # the plot frame: x mirrored from the right edge; checked against the pads of TP11 / TP12 / R52 / U17 by eye
    X0, Y0 = 122.8, 41.4
    sx = lambda p: (X0 - p[0], p[1] - Y0)
    r52, u17, tp12 = sx(pad_xy(s, "R52", "1")), sx(pad_xy(s, "U17", "18")), sx(pad_xy(s, *rv["target"]))
    vx, vy, vw, vh = 16.0, 36.0, 48.0, 31.0          # the crop, in mm
    res_a, res_b = (35.0, 53.0), (42.0, 53.0)        # the resistor leads (mm)
    for lang, t in TEXT.items():
        wire = "#f2c200"
        def path(d):
            return ('<path d="%s" fill="none" stroke="#3a2c00" stroke-width="0.95" stroke-linecap="round"/>'
                    '<path d="%s" fill="none" stroke="%s" stroke-width="0.62" stroke-linecap="round"/>' % (d, d, wire))
        w1 = "M %.3f %.3f C %.3f %.3f %.3f %.3f %.3f %.3f" % (r52[0], r52[1], r52[0] - 7, r52[1] + 0.5, res_b[0] + 5, res_b[1],
                                                         res_b[0], res_b[1])
        w2 = "M %.3f %.3f C %.3f %.3f %.3f %.3f %.3f %.3f" % (res_a[0], res_a[1], res_a[0] - 5, res_a[1], tp12[0] + 1, tp12[1] + 4,
                                                         tp12[0], tp12[1])
        cx = (res_a[0] + res_b[0]) / 2
        resistor = (
            '<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" stroke="#9aa0a6" stroke-width="0.35"/>' % (res_a[0], res_a[1], res_b[0], res_b[1]) +
            '<rect x="%.2f" y="%.2f" width="4.2" height="1.6" rx="0.7" fill="#e8d2a8" stroke="#5a4a30" stroke-width="0.12"/>' % (cx - 2.1, res_a[1] - 0.8) +
            "".join('<rect x="%.2f" y="%.2f" width="0.4" height="1.6" fill="%s"/>' % (cx - 1.4 + 0.75 * i, res_a[1] - 0.8, c)
                    for i, c in enumerate(["#f08a00", "#f08a00", "#7a4a1e", "#c8a400"])))
        def dot(p):
            return '<circle cx="%.3f" cy="%.3f" r="0.55" fill="#c0c0c0" stroke="#3a3a3a" stroke-width="0.15"/>' % p
        def label(x, y, lines, anchor_pt, w):
            h = 1.25 * len(lines) + 0.5
            out = '<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" stroke="#ffffff" stroke-width="0.22"/>' % (anchor_pt[0], anchor_pt[1], x + w / 2, y + h / 2)
            out += '<rect x="%.2f" y="%.2f" width="%.2f" height="%.2f" rx="0.5" fill="#1b1f24" fill-opacity="0.88" stroke="#ffffff" stroke-width="0.12"/>' % (x, y, w, h)
            for i, l in enumerate(lines):
                out += '<text x="%.2f" y="%.2f" font-family="DejaVu Sans" font-size="0.9" fill="#ffffff">%s</text>' % (x + 0.45, y + 1.2 + 1.25 * i, l)
            return out
        labels = (label(31.5, 41.0, [t[key]], tp12, 21.5) +
                  label(48.3, 54.6, [t["r52"], t["u17"]], r52, 15.4) +
                  label(25.5, 56.3, [t["res"]], (cx, res_a[1] + 0.8), 10.5))
        svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="%dmm" height="%dmm" viewBox="%g %g %g %g">'
               '<rect x="%g" y="%g" width="%g" height="%g" fill="#1b1f24"/>'
               '<g opacity="0.92">%s</g>'
               '<rect x="%g" y="%g" width="%g" height="2.3" fill="#1b1f24" fill-opacity="0.9"/>'
               '<text x="%g" y="%g" font-family="DejaVu Sans" font-weight="bold" font-size="1.05" fill="#ffffff">%s</text>'
               '<text x="%g" y="%g" font-family="DejaVu Sans" font-size="0.85" fill="#e0e0e0">%s</text>'
               '%s%s%s%s%s%s%s</svg>') % (
            vw, vh, vx, vy, vw, vh, vx, vy, vw, vh, body, vx, vy, vw, vx + 0.8, vy + 1.55, t["title"] % rv["rev"],
            vx + 0.8, vy + vh - 0.6, t["note"],
            path(w1), path(w2), resistor, dot(r52), dot(tp12),
            '<circle cx="%.3f" cy="%.3f" r="0.9" fill="none" stroke="#ff5a5a" stroke-width="0.2" stroke-dasharray="0.4 0.3"/>' % u17,
            labels)
        # the note band at the bottom goes over the board: a dark strip under it
        svg = svg.replace('<text x="%g" y="%g" font-family="DejaVu Sans" font-size="0.85"' % (vx + 0.8, vy + vh - 0.6),
                          '<rect x="%g" y="%g" width="%g" height="1.8" fill="#1b1f24" fill-opacity="0.9"/>'
                          '<text x="%g" y="%g" font-family="DejaVu Sans" font-size="0.85"' % (vx, vy + vh - 1.8, vw, vx + 0.8, vy + vh - 0.6))
        p = os.path.join(out, "minig-hotfix-%s-%s" % (key, lang))
        open(p + ".svg", "w").write(svg)
        subprocess.run(["rsvg-convert", "-w", "1920", p + ".svg", "-o", p + ".png"], check=True)
        os.remove(p + ".svg")
        print("minig_hotfix:", p + ".png")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
