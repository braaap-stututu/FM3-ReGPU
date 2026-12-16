"""Force feedback trace -> HTML graph (pure Python, no numpy).

The game writes ffb-trace.csv beside fm3.log when wheel_ffb_trace=1 is in settings.ini (launcher Wheel tab
"Force feedback log") or FM3_FFB_TRACE=1 is set: a row every 10 ms with each of the game's effect blocks
(its value, what was sent to the wheel, whether the wheel took it), the game's two rumble motors and the
vibration sent (src/input/wheel/wheel_system.cpp StartTrace).

    python -I tools/analysis/ffbgraph.py ffb-trace.csv [out.html] [--from S] [--to S]

One lane per effect, game value (grey) and sent value (colour) as % of full force; red under a lane where the
wheel rejected that effect. A summary on top: settings, per effect how long it played / was rejected, the
rumble's peaks, and what stands out (rumble off, 0% strength, rejected effects).
"""
import csv
import html
import sys

TYPE_NAMES = {1: "Steering force (constant)", 8: "Centring spring", 9: "Damper", 10: "Inertia", 11: "Friction"}
W, LANE_H, LEFT, GAP = 1500, 150, 70, 34


def load(path, t0, t1):
    rows = []
    with open(path, newline="", encoding="utf-8", errors="replace") as f:
        lines = [ln for ln in f if not ln.startswith("#")]
    for r in csv.DictReader(lines):
        try:
            t = float(r["t"])
        except (KeyError, ValueError):
            continue
        if (t0 is not None and t < t0) or (t1 is not None and t > t1):
            continue
        rows.append(r)
    return rows


def num(r, k):
    try:
        return float(r.get(k, "") or 0)
    except ValueError:
        return 0.0


def series(rows, key, scale):
    return [(num(r, "t"), num(r, key) * scale) for r in rows]


def polyline(pts, x_of, y_of, colour, width=1.4):
    """Min/max per pixel column so peaks (kerbs, impacts) survive any trace length."""
    cols = {}
    for t, v in pts:
        x = int(x_of(t))
        lo, hi, first, last = cols.get(x, (v, v, v, v))
        cols[x] = (min(lo, v), max(hi, v), first, v)
    out = []
    for x in sorted(cols):
        lo, hi, first, last = cols[x]
        out += [(x, first), (x, lo), (x, hi), (x, last)] if lo != hi else [(x, first)]
    d = " ".join(f"{x:.1f},{y_of(v):.1f}" for x, v in out)
    return f'<polyline fill="none" stroke="{colour}" stroke-width="{width}" points="{d}"/>'


def spans(rows, pred):
    """(start, end) times where pred(row) holds."""
    out, start, prev = [], None, None
    for r in rows:
        t = num(r, "t")
        if pred(r):
            if start is None:
                start = t
        elif start is not None:
            out.append((start, prev))
            start = None
        prev = t
    if start is not None:
        out.append((start, prev))
    return out


def main(argv):
    args, t0, t1 = [], None, None
    i = 0
    while i < len(argv):
        if argv[i] == "--from":
            t0 = float(argv[i + 1]); i += 2
        elif argv[i] == "--to":
            t1 = float(argv[i + 1]); i += 2
        else:
            args.append(argv[i]); i += 1
    if not args:
        print(__doc__)
        return 1
    src = args[0]
    dst = args[1] if len(args) > 1 else src.rsplit(".", 1)[0] + ".html"
    rows = load(src, t0, t1)
    if not rows:
        print("no rows in", src)
        return 1
    ta, tb = num(rows[0], "t"), num(rows[-1], "t")
    span = max(tb - ta, 1e-3)
    dt = span / max(len(rows) - 1, 1)
    plot_w = W - LEFT - 20

    def x_of(t):
        return LEFT + (t - ta) / span * plot_w

    # Lanes: one per effect block the game defined, then the rumble from the game and the vibration sent.
    lanes = []
    for b in range(1, 6):
        types = {int(num(r, f"b{b}_type")) for r in rows} - {0}
        if not types or not any(r.get(f"b{b}_on") == "1" for r in rows):
            continue  # an effect the game never played (FM3 defines inertia and friction but leaves them off)
        typ = max(types, key=lambda t: sum(1 for r in rows if int(num(r, f"b{b}_type")) == t))
        signed = typ == 1
        lanes.append(dict(
            title=f"Block {b}: {TYPE_NAMES.get(typ, f'type {typ}')}",
            signed=signed,
            lines=[("game asks", series(rows, f"b{b}_game", 100 / 127), "#9aa0a6", 1.2),
                   # DirectInput's constant force pulls left when positive: drawn in the game's direction
                   # (wheel_ffb_reverse flips it back the other way, so a reversed wheel shows mirrored lines).
                   ("sent to wheel", series(rows, f"b{b}_sent", (-1 if signed else 1) / 100), "#1a73e8", 1.6)],
            rejected=spans(rows, lambda r, b=b: r.get(f"b{b}_state") == "rej"),
            block=b, typ=typ))
    lanes.append(dict(title="Game's rumble motors (left = road, kerbs, impacts; right = engine)", signed=False,
                      lines=[("left motor", series(rows, "rumble_left", 100 / 65535), "#e8710a", 1.4),
                             ("right motor", series(rows, "rumble_right", 100 / 65535), "#9334e6", 1.2)],
                      rejected=[]))
    lanes.append(dict(title="Vibration sent to the wheel", signed=False,
                      lines=[("road sine", series(rows, "sine_road", 1 / 100), "#e8710a", 1.4),
                             ("engine sine", series(rows, "sine_engine", 1 / 100), "#9334e6", 1.2),
                             ("classic sine", series(rows, "sine_classic", 1 / 100), "#188038", 1.2)],
                      rejected=spans(rows, lambda r: r.get("sine_state") == "rej")))

    # Summary.
    first = rows[0]
    notes = []
    if first.get("rumble_setting") == "0":
        peak = max(num(r, "rumble_left") for r in rows) * 100 / 65535
        notes.append(f"Rumble is switched off in the settings (wheel_rumble = 0): the game's left motor (kerbs, impacts) "
                     f"peaked at {peak:.0f}% but nothing was played on the wheel.")
    if num(first, "strength") == 0:
        notes.append("Force feedback strength is 0%: every effect is sent at zero.")
    for ln in lanes:
        if ln.get("block"):
            rej = sum(1 for r in rows if r.get(f"b{ln['block']}_state") == "rej")
            if rej:
                hr = next(r.get(f"b{ln['block']}_hr") for r in rows if r.get(f"b{ln['block']}_state") == "rej")
                notes.append(f"{ln['title']}: rejected by the wheel for {rej * dt:.1f} s (code {hr}).")
    axes = sorted({r.get("axis", "-") for r in rows})
    stats = []
    for ln in lanes:
        if ln.get("block"):
            b = ln["block"]
            on = sum(1 for r in rows if r.get(f"b{b}_on") == "1") * dt
            ok = sum(1 for r in rows if r.get(f"b{b}_state") == "ok") * dt
            stats.append(f"<tr><td>{html.escape(ln['title'])}</td><td>{on:.1f} s</td><td>{ok:.1f} s</td></tr>")

    # Drawing.
    svg = []
    y = 10
    for ln in lanes:
        top, bottom = y + 22, y + 22 + LANE_H
        lo, hi = (-100, 100) if ln["signed"] else (0, 100)

        def y_of(v, top=top, lo=lo, hi=hi):
            v = max(lo, min(hi, v))
            return top + (hi - v) / (hi - lo) * LANE_H
        svg.append(f'<text x="{LEFT}" y="{y + 15}" class="t">{html.escape(ln["title"])}</text>')
        for a, b2 in ln["rejected"]:
            svg.append(f'<rect x="{x_of(a):.1f}" y="{top}" width="{max(1.0, x_of(b2) - x_of(a)):.1f}" height="{LANE_H}" fill="#fce8e6"/>')
        svg.append(f'<rect x="{LEFT}" y="{top}" width="{plot_w}" height="{LANE_H}" fill="none" stroke="#dadce0"/>')
        for v in ((-100, -50, 0, 50, 100) if ln["signed"] else (0, 50, 100)):
            svg.append(f'<line x1="{LEFT}" x2="{LEFT + plot_w}" y1="{y_of(v):.1f}" y2="{y_of(v):.1f}" stroke="#f1f3f4"/>')
            svg.append(f'<text x="{LEFT - 6}" y="{y_of(v) + 4:.1f}" class="a" text-anchor="end">{v}%</text>')
        for name, pts, colour, width in ln["lines"]:
            svg.append(polyline(pts, x_of, y_of, colour, width))
        lx = LEFT + plot_w
        for name, pts, colour, width in reversed(ln["lines"]):
            w = 9 + 7 * len(name)
            lx -= w + 14
            svg.append(f'<rect x="{lx}" y="{y + 6}" width="10" height="10" fill="{colour}"/>'
                       f'<text x="{lx + 14}" y="{y + 15}" class="a">{html.escape(name)}</text>')
        y = bottom + GAP
    # Time axis.
    step = next(s for s in (0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600) if span / s <= 16)
    t = (int(ta / step) + 1) * step
    while t < tb:
        svg.append(f'<line x1="{x_of(t):.1f}" x2="{x_of(t):.1f}" y1="10" y2="{y - GAP + 4}" stroke="#e8eaed" stroke-dasharray="2,3"/>'
                   f'<text x="{x_of(t):.1f}" y="{y - GAP + 18}" class="a" text-anchor="middle">{t:g} s</text>')
        t += step
    height = y - GAP + 26

    page = f"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>Force feedback trace</title>
<style>body{{font:14px system-ui,sans-serif;margin:20px;color:#202124}} .t{{font:600 13px system-ui}} .a{{font:11px system-ui;fill:#5f6368}}
table{{border-collapse:collapse;margin:8px 0 14px}} td,th{{padding:3px 12px 3px 0;text-align:left}} li{{margin:3px 0}}</style></head><body>
<h2>Force feedback trace</h2>
<p>{html.escape(src)}: {ta:.1f} s to {tb:.1f} s ({len(rows)} rows), axis {", ".join(axes)}, playback {html.escape(first.get("mode", "?"))},
strength {html.escape(first.get("strength", "?"))}%, rumble {"on" if first.get("rumble_setting") == "1" else "off"}, device gain {html.escape(first.get("device_gain", "?"))}/255.
Times are seconds since the trace started (it starts when the game first sends force feedback, about 1 s into fm3.log).</p>
<ul>{"".join(f"<li>{html.escape(n)}</li>" for n in notes) or "<li>Nothing rejected; see the lanes.</li>"}</ul>
<table><tr><th>Effect</th><th>Game had it playing</th><th>Playing on the wheel</th></tr>{"".join(stats)}</table>
<svg width="{W}" height="{height}" xmlns="http://www.w3.org/2000/svg">{"".join(svg)}</svg>
<p class="a">Grey = what the game asks (its own scale, before the player's strength); blue = what was sent to the wheel after the
strength settings; red background = the wheel rejected that effect. Steering force: positive turns the wheel right.</p>
</body></html>"""
    with open(dst, "w", encoding="utf-8") as f:
        f.write(page)
    print(f"{dst}: {len(rows)} rows, {span:.1f} s, {len(lanes)} lanes")
    for n in notes:
        print(" -", n)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
