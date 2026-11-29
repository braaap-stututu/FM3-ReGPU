// Button icon sets (PlayStation, Nintendo Switch, GameCube, keyboard) for FM3's menus and HUD, drawn here from
// scratch: nothing is taken from the game's own images. tools\glyphs\make_glyphs.ps1 compiles this file (Windows
// PowerShell's C# 5, System.Drawing) and writes assets\glyphs.zip: <set>/<path in Media\UI\Textures.zip>, each a
// ready .xds texture of the size the game's own icon has. fm3.exe carries the zip as a resource and
// src/kernel/zip_overlay.cpp puts the chosen set's members in place of the game's (settings.ini button_icons).
//
// The game's icons come in a few looks, each drawn here the same way:
//   F3       help bar of the menus: 40 x 30, opaque white, a light grey button in a socket
//   DF3      the same on the dark pop-ups (opaque dark grey)
//   I        in a race (pause menu, HUD): transparent, a translucent black button, light symbol
//   Colored  32 x 32, transparent, a coloured button (lobby, auction house, loading screen)
//   F32      32 x 32, transparent, a white button (calendar results)
// plus the LB / RB tab hints (Common\Tab_Button_*), bumpers and triggers.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;

public static class GlyphArt
{
    const int S = 8; // every image is drawn S times larger and averaged down
    const string LabelFont = "Verdana"; // one or two letters
    const string WordFont = "Arial";    // words on key caps

    enum Kind { F3, DF3, I, Colored, F32 }
    enum Sym { Text, Cross, Circle, Square, Triangle, Options, Create, Plus, Minus }
    enum Body { Round, Small, Tall, Flat, Key, WideKey }

    sealed class Face
    {
        public Sym Sym;
        public string Text;
        public Color Tint; // the button's colour in the Colored look
        public Color Ink;  // the symbol's colour in the Colored look
        public Body Body;
        public Face(Sym sym, string text, int tint, int ink, Body body)
        {
            Sym = sym; Text = text; Tint = Rgb(tint); Ink = Rgb(ink); Body = body;
        }
    }

    sealed class Set
    {
        public string Name;
        public Face A, B, X, Y, Back, Start; // by Xbox position; Back / Start null = the game's own stay
        public string LB, RB, LT, RT;
        public bool Keys; // keyboard: key caps, and the d-pad as arrow keys
    }

    static List<Set> Sets()
    {
        List<Set> sets = new List<Set>();
        const int dark = 0x34343A, white = 0xFFFFFF;

        Set ps = new Set();
        ps.Name = "playstation";
        ps.A = new Face(Sym.Cross, null, dark, 0x7CA7E6, Body.Round);
        ps.B = new Face(Sym.Circle, null, dark, 0xEE5F66, Body.Round);
        ps.X = new Face(Sym.Square, null, dark, 0xE08FCB, Body.Round);
        ps.Y = new Face(Sym.Triangle, null, dark, 0x45C7A2, Body.Round);
        ps.Back = new Face(Sym.Create, null, dark, white, Body.Round);
        ps.Start = new Face(Sym.Options, null, dark, white, Body.Round);
        ps.LB = "L1"; ps.RB = "R1"; ps.LT = "L2"; ps.RT = "R2";
        sets.Add(ps);

        // By position, as a Switch pad plays through Steam Input (Nintendo layout off) or in X-input mode: the
        // bottom button, which the game calls A, is the pad's B.
        Set sw = new Set();
        sw.Name = "switch";
        sw.A = new Face(Sym.Text, "B", dark, white, Body.Round);
        sw.B = new Face(Sym.Text, "A", dark, white, Body.Round);
        sw.X = new Face(Sym.Text, "Y", dark, white, Body.Round);
        sw.Y = new Face(Sym.Text, "X", dark, white, Body.Round);
        sw.Back = new Face(Sym.Minus, null, dark, white, Body.Round);
        sw.Start = new Face(Sym.Plus, null, dark, white, Body.Round);
        sw.LB = "L"; sw.RB = "R"; sw.LT = "ZL"; sw.RT = "ZR";
        sets.Add(sw);

        // By label (A is A): the big green A, the small red B, the two grey beans. Back and Start stay the game's.
        Set gc = new Set();
        gc.Name = "gamecube";
        gc.A = new Face(Sym.Text, "A", 0x1FA58B, white, Body.Round);
        gc.B = new Face(Sym.Text, "B", 0xD8414D, white, Body.Small);
        gc.X = new Face(Sym.Text, "X", 0xC9C9CE, 0x55555A, Body.Tall);
        gc.Y = new Face(Sym.Text, "Y", 0xC9C9CE, 0x55555A, Body.Flat);
        gc.LB = "ZL"; gc.RB = "Z"; gc.LT = "L"; gc.RT = "R";
        sets.Add(gc);

        // The keys src/kernel/imports_xam.cpp reads: Return A, Backspace B, Space X, Y Y, Tab Back, Escape Start,
        // Q / E the bumpers, S / W the triggers (brake / throttle), the arrow keys the d-pad.
        Set kb = new Set();
        kb.Name = "keyboard";
        kb.A = new Face(Sym.Text, "Enter", dark, white, Body.WideKey);
        kb.B = new Face(Sym.Text, "Bksp", dark, white, Body.WideKey);
        kb.X = new Face(Sym.Text, "Space", dark, white, Body.WideKey);
        kb.Y = new Face(Sym.Text, "Y", dark, white, Body.Key);
        kb.Back = new Face(Sym.Text, "Tab", dark, white, Body.WideKey);
        kb.Start = new Face(Sym.Text, "Esc", dark, white, Body.WideKey);
        kb.LB = "Q"; kb.RB = "E"; kb.LT = "S"; kb.RT = "W";
        kb.Keys = true;
        sets.Add(kb);
        return sets;
    }

    // ---- canvas -------------------------------------------------------------------------------------------

    sealed class Canvas : IDisposable
    {
        public readonly int W, H;
        public readonly Bitmap Bmp;
        public readonly Graphics G;
        readonly Color matte;

        public Canvas(int w, int h, Color background)
        {
            W = w; H = h; matte = background;
            Bmp = new Bitmap(w * S, h * S, PixelFormat.Format32bppArgb);
            G = Graphics.FromImage(Bmp);
            G.SmoothingMode = SmoothingMode.AntiAlias;
            G.PixelOffsetMode = PixelOffsetMode.Half;
            G.Clear(background);
            G.ScaleTransform(S, S);
        }

        public void Dispose() { G.Dispose(); Bmp.Dispose(); }

        // Averaged down to W x H: straight RGBA. Fully transparent texels keep the background's colour, so the
        // game's bilinear filter has something sensible to blend towards.
        public byte[] Resolve()
        {
            G.Flush();
            BitmapData d = Bmp.LockBits(new Rectangle(0, 0, W * S, H * S), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            int stride = d.Stride;
            byte[] src = new byte[stride * H * S];
            Marshal.Copy(d.Scan0, src, 0, src.Length);
            Bmp.UnlockBits(d);
            byte[] dst = new byte[W * H * 4];
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++)
                {
                    long a = 0, r = 0, g = 0, b = 0;
                    for (int sy = 0; sy < S; sy++)
                    {
                        int row = (y * S + sy) * stride + x * S * 4;
                        for (int sx = 0; sx < S; sx++)
                        {
                            int p = row + sx * 4, pa = src[p + 3];
                            a += pa; b += src[p] * pa; g += src[p + 1] * pa; r += src[p + 2] * pa;
                        }
                    }
                    int o = (y * W + x) * 4;
                    if (a == 0)
                    {
                        dst[o] = matte.R; dst[o + 1] = matte.G; dst[o + 2] = matte.B; dst[o + 3] = 0;
                    }
                    else
                    {
                        dst[o] = (byte)((r + a / 2) / a); dst[o + 1] = (byte)((g + a / 2) / a); dst[o + 2] = (byte)((b + a / 2) / a);
                        dst[o + 3] = (byte)((a + S * S / 2) / (S * S));
                    }
                }
            return dst;
        }
    }

    // ---- .xds: 52 bytes of header (the Xenos texture fetch constant at 0x1C), then k_8_8_8_8 texels in the
    // console's tiled order, each stored A R G B (endian 8-in-32) --------------------------------------------

    static int TiledOffset(int x, int y, int pitch)
    {
        int outer = (((y >> 5) * (pitch >> 5)) + (x >> 5)) << 6;
        int inner = (((y >> 1) & 7) << 3) | (x & 7);
        int b = (outer | inner) << 2;
        int bank = (y >> 4) & 1;
        int pipe = ((x >> 3) & 3) ^ (((y >> 3) & 1) << 1);
        return ((y & 1) << 4) | (pipe << 6) | (bank << 11) | (b & 0xF) | (((b >> 4) & 1) << 5) | (((b >> 5) & 7) << 8) | ((b >> 8) << 12);
    }

    static void Be32(byte[] f, int at, uint v)
    {
        f[at] = (byte)(v >> 24); f[at + 1] = (byte)(v >> 16); f[at + 2] = (byte)(v >> 8); f[at + 3] = (byte)v;
    }

    static byte[] Xds(byte[] rgba, int w, int h)
    {
        int pitch = Math.Max(32, (w + 31) / 32 * 32), rows = Math.Max(32, (h + 31) / 32 * 32);
        byte[] f = new byte[52 + pitch * rows * 4];
        Be32(f, 0x00, 3); Be32(f, 0x04, 1); Be32(f, 0x14, 0xFFFF0000u); Be32(f, 0x18, 0xFFFF0000u);
        Be32(f, 0x1C, 0x80000002u | ((uint)(pitch / 32) << 22)); // tiled, pitch in 32-texel units
        Be32(f, 0x20, 0x86);                                      // k_8_8_8_8, endian 8-in-32
        Be32(f, 0x24, (uint)((w - 1) | ((h - 1) << 13)));
        Be32(f, 0x28, 0x00000C14u); Be32(f, 0x30, 0x00000A00u);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int s = (y * w + x) * 4, o = 52 + TiledOffset(x, y, pitch);
                f[o] = rgba[s + 3]; f[o + 1] = rgba[s]; f[o + 2] = rgba[s + 1]; f[o + 3] = rgba[s + 2];
            }
        return f;
    }

    // ---- drawing helpers ----------------------------------------------------------------------------------

    static Color Rgb(int v) { return Color.FromArgb(255, (v >> 16) & 255, (v >> 8) & 255, v & 255); }
    static Color Alpha(int a, Color c) { return Color.FromArgb(a, c.R, c.G, c.B); }
    static Color Black(int a) { return Color.FromArgb(a, 0, 0, 0); }

    static Color Mix(Color a, Color b, float t)
    {
        return Color.FromArgb(255, (int)(a.R + (b.R - a.R) * t + 0.5f), (int)(a.G + (b.G - a.G) * t + 0.5f), (int)(a.B + (b.B - a.B) * t + 0.5f));
    }

    static GraphicsPath RoundRect(float x, float y, float w, float h, float tl, float tr, float br, float bl)
    {
        GraphicsPath p = new GraphicsPath();
        p.AddArc(x, y, Math.Max(0.01f, tl * 2), Math.Max(0.01f, tl * 2), 180, 90);
        p.AddArc(x + w - Math.Max(0.01f, tr * 2), y, Math.Max(0.01f, tr * 2), Math.Max(0.01f, tr * 2), 270, 90);
        p.AddArc(x + w - Math.Max(0.01f, br * 2), y + h - Math.Max(0.01f, br * 2), Math.Max(0.01f, br * 2), Math.Max(0.01f, br * 2), 0, 90);
        p.AddArc(x, y + h - Math.Max(0.01f, bl * 2), Math.Max(0.01f, bl * 2), Math.Max(0.01f, bl * 2), 90, 90);
        p.CloseFigure();
        return p;
    }

    static GraphicsPath RoundRect(float x, float y, float w, float h, float r) { return RoundRect(x, y, w, h, r, r, r, r); }

    // Text as an outline, a capital letter capHeight tall, centred on (cx, cy) by its capital height; narrowed
    // (down to 70%, then scaled down whole) when wider than maxWidth.
    static GraphicsPath TextPath(string text, string font, float capHeight, float cx, float cy, float maxWidth)
    {
        GraphicsPath p = new GraphicsPath(), cap = new GraphicsPath();
        using (FontFamily f = new FontFamily(font))
        {
            p.AddString(text, f, (int)FontStyle.Bold, 100f, new PointF(0, 0), StringFormat.GenericTypographic);
            cap.AddString("H", f, (int)FontStyle.Bold, 100f, new PointF(0, 0), StringFormat.GenericTypographic);
        }
        RectangleF b = p.GetBounds(), c = cap.GetBounds();
        cap.Dispose();
        float sy = capHeight / c.Height, sx = sy;
        if (b.Width * sx > maxWidth)
        {
            sx = Math.Max(sy * 0.7f, maxWidth / b.Width);
            if (b.Width * sx > maxWidth)
            {
                float k = maxWidth / (b.Width * sx);
                sx *= k; sy *= k;
            }
        }
        using (Matrix m = new Matrix())
        {
            m.Translate(cx - sx * (b.X + b.Width / 2), cy - sy * (c.Y + c.Height / 2));
            m.Scale(sx, sy);
            p.Transform(m);
        }
        return p;
    }

    static void Text(Graphics g, string text, string font, float capHeight, float cx, float cy, float maxWidth, Color ink)
    {
        using (GraphicsPath p = TextPath(text, font, capHeight, cx, cy, maxWidth))
        using (SolidBrush b = new SolidBrush(ink))
            g.FillPath(b, p);
    }

    // A symbol about `size` tall (a capital letter's height), centred on (cx, cy).
    static void Symbol(Graphics g, Face f, float cx, float cy, float size, float maxWidth, Color ink)
    {
        float h = size / 2;
        using (Pen pen = new Pen(ink, size * 0.17f))
        using (SolidBrush fill = new SolidBrush(ink))
        {
            pen.LineJoin = LineJoin.Miter;
            switch (f.Sym)
            {
            case Sym.Text:
                Text(g, f.Text, f.Text.Length > 2 ? WordFont : LabelFont, f.Text.Length > 2 ? size * 0.72f : size, cx, cy, maxWidth, ink);
                break;
            case Sym.Cross:
                g.DrawLine(pen, cx - h * 0.86f, cy - h * 0.86f, cx + h * 0.86f, cy + h * 0.86f);
                g.DrawLine(pen, cx - h * 0.86f, cy + h * 0.86f, cx + h * 0.86f, cy - h * 0.86f);
                break;
            case Sym.Circle:
                g.DrawEllipse(pen, cx - h * 0.95f, cy - h * 0.95f, h * 1.9f, h * 1.9f);
                break;
            case Sym.Square:
                g.DrawRectangle(pen, cx - h * 0.84f, cy - h * 0.84f, h * 1.68f, h * 1.68f);
                break;
            case Sym.Triangle:
                // equilateral, point up, its centroid a little above the middle as on the pad
                g.DrawPolygon(pen, new PointF[] { new PointF(cx, cy - h * 1.05f), new PointF(cx + h * 1.02f, cy + h * 0.72f), new PointF(cx - h * 1.02f, cy + h * 0.72f) });
                break;
            case Sym.Options: // three lines
                for (int i = -1; i <= 1; i++)
                    g.FillRectangle(fill, cx - h * 0.9f, cy + i * h * 0.62f - size * 0.085f, h * 1.8f, size * 0.17f);
                break;
            case Sym.Create: // the small bar-shaped button left of the touch pad
                using (GraphicsPath p = RoundRect(cx - h * 0.95f, cy - h * 0.52f, h * 1.9f, h * 1.04f, h * 0.3f))
                    g.DrawPath(pen, p);
                break;
            case Sym.Plus:
                g.FillRectangle(fill, cx - h * 0.9f, cy - size * 0.11f, h * 1.8f, size * 0.22f);
                g.FillRectangle(fill, cx - size * 0.11f, cy - h * 0.9f, size * 0.22f, h * 1.8f);
                break;
            case Sym.Minus:
                g.FillRectangle(fill, cx - h * 0.9f, cy - size * 0.11f, h * 1.8f, size * 0.22f);
                break;
            }
        }
    }

    static void GradientDisc(Graphics g, GraphicsPath shape, PointF light, Color centre, Color edge, float focus)
    {
        using (SolidBrush under = new SolidBrush(edge))
            g.FillPath(under, shape);
        using (PathGradientBrush b = new PathGradientBrush(shape))
        {
            b.CenterPoint = light;
            b.CenterColor = centre;
            b.SurroundColors = new Color[] { edge };
            b.FocusScales = new PointF(focus, focus);
            g.FillPath(b, shape);
        }
    }

    static GraphicsPath Disc(float cx, float cy, float rx, float ry, float angle)
    {
        GraphicsPath p = new GraphicsPath();
        if (rx == ry)
            p.AddEllipse(cx - rx, cy - ry, rx * 2, ry * 2);
        else
        {
            // a bean: a capsule, turned
            GraphicsPath c = RoundRect(cx - rx, cy - ry, rx * 2, ry * 2, Math.Min(rx, ry));
            using (Matrix m = new Matrix())
            {
                m.RotateAt(angle, new PointF(cx, cy));
                c.Transform(m);
            }
            p.AddPath(c, false);
            c.Dispose();
        }
        return p;
    }

    // ---- what each look is made of -------------------------------------------------------------------------

    static Color Background(Kind k, Color tint)
    {
        switch (k)
        {
        case Kind.F3: return Rgb(0xFFFFFF);
        case Kind.DF3: return Rgb(0x4D4D4F);
        case Kind.I: return Black(0);
        case Kind.Colored: return Alpha(0, tint);
        default: return Alpha(0, Rgb(0xFFFFFF));
        }
    }

    static Color InkOf(Kind k, Face f)
    {
        switch (k)
        {
        case Kind.F3: return Rgb(0x8E8E8E);
        case Kind.DF3: return Rgb(0xCFCFCF);
        case Kind.I: return Rgb(0xB8B8B8);
        case Kind.Colored: return f.Ink;
        default: return Rgb(0x8A8A8A);
        }
    }

    // A round (or bean-shaped) button whose face is centred on (cx, cy).
    static void Button(Graphics g, Kind k, Face f, float cx, float cy, float r)
    {
        float rx = r, ry = r, angle = 0;
        if (f.Body == Body.Small) { rx = ry = r * 0.78f; }
        else if (f.Body == Body.Tall) { rx = r * 0.72f; ry = r * 1.0f; angle = 18; }
        else if (f.Body == Body.Flat) { rx = r * 1.0f; ry = r * 0.72f; angle = -14; }
        PointF light = new PointF(cx - rx * 0.35f, cy - ry * 0.45f);
        using (GraphicsPath face = Disc(cx, cy, rx, ry, angle))
        {
            switch (k)
            {
            case Kind.F3:
                using (GraphicsPath socket = Disc(cx - 1.0f, cy - 0.6f, rx + 2.8f, ry + 2.8f, angle))
                using (LinearGradientBrush sb = new LinearGradientBrush(new PointF(cx - r - 3, cy - r - 3), new PointF(cx + r + 3, cy + r + 3), Rgb(0xFBFBFB), Rgb(0xCFCFCF)))
                    g.FillPath(sb, socket);
                GradientDisc(g, face, light, Rgb(0xFFFFFF), Rgb(0xDDDDDD), 0.35f);
                using (Pen rim = new Pen(Rgb(0xD6D6D6), 0.7f))
                    g.DrawPath(rim, face);
                break;
            case Kind.DF3:
                using (GraphicsPath socket = Disc(cx - 2.0f, cy - 1.0f, rx + 3.0f, ry + 3.0f, angle))
                using (SolidBrush sb = new SolidBrush(Rgb(0x454547)))
                    g.FillPath(sb, socket);
                GradientDisc(g, face, light, Rgb(0x868687), Rgb(0x606064), 0.2f);
                break;
            case Kind.I:
                // a glassy black ball: nearly clear where the light falls, dark towards the far edge
                using (PathGradientBrush b = new PathGradientBrush(face))
                {
                    b.CenterPoint = new PointF(cx - rx * 0.4f, cy - ry * 0.45f);
                    b.CenterColor = Black(0x06);
                    b.SurroundColors = new Color[] { Black(0xB0) };
                    b.FocusScales = new PointF(0.08f, 0.08f);
                    g.FillPath(b, face);
                }
                using (Pen rim = new Pen(Black(0x58), 1.1f))
                    g.DrawPath(rim, face);
                break;
            default:
                Color tint = k == Kind.Colored ? f.Tint : Rgb(0xF3F3F3);
                using (SolidBrush shadow = new SolidBrush(Black(0x30)))
                using (GraphicsPath sh = Disc(cx + 0.4f, cy + 0.9f, rx, ry, angle))
                    g.FillPath(shadow, sh);
                RectangleF fb = face.GetBounds();
                using (LinearGradientBrush b = new LinearGradientBrush(new PointF(0, fb.Top - 1), new PointF(0, fb.Bottom + 1), Mix(tint, Rgb(0xFFFFFF), 0.10f), Mix(tint, Rgb(0x000000), 0.24f)))
                    g.FillPath(b, face);
                using (Pen rim = new Pen(Alpha(0x70, Mix(tint, Rgb(0x000000), 0.45f)), 0.8f))
                    g.DrawPath(rim, face);
                break;
            }
        }
    }

    // A key cap in the rectangle (x, y, w, h).
    static void Key(Graphics g, Kind k, float x, float y, float w, float h, bool lit)
    {
        using (GraphicsPath cap = RoundRect(x, y, w, h, 2.6f))
        {
            switch (k)
            {
            case Kind.F3:
            case Kind.F32:
                using (GraphicsPath foot = RoundRect(x, y + 1.6f, w, h, 2.6f))
                using (SolidBrush fb = new SolidBrush(Rgb(0xB4B4B4)))
                    g.FillPath(fb, foot);
                using (LinearGradientBrush b = new LinearGradientBrush(new PointF(0, y - 1), new PointF(0, y + h + 1), Rgb(0xFFFFFF), Rgb(0xE4E4E4)))
                    g.FillPath(b, cap);
                using (Pen rim = new Pen(Rgb(0xBDBDBD), 0.8f))
                    g.DrawPath(rim, cap);
                break;
            case Kind.DF3:
                using (GraphicsPath foot = RoundRect(x, y + 1.6f, w, h, 2.6f))
                using (SolidBrush fb = new SolidBrush(Rgb(0x38383A)))
                    g.FillPath(fb, foot);
                using (LinearGradientBrush b = new LinearGradientBrush(new PointF(0, y - 1), new PointF(0, y + h + 1), Rgb(0x8A8A8C), Rgb(0x66666A)))
                    g.FillPath(b, cap);
                break;
            case Kind.I:
                using (GraphicsPath foot = RoundRect(x, y + 1.6f, w, h, 2.6f))
                using (SolidBrush fb = new SolidBrush(Black(0x70)))
                    g.FillPath(fb, foot);
                using (SolidBrush b = new SolidBrush(lit ? Alpha(0xE0, Rgb(0xD8D8D8)) : Black(0x9C)))
                    g.FillPath(b, cap);
                using (Pen rim = new Pen(Alpha(lit ? 0xFF : 0x70, Rgb(0xC8C8C8)), 0.8f))
                    g.DrawPath(rim, cap);
                break;
            default: // Colored
                using (GraphicsPath foot = RoundRect(x, y + 1.6f, w, h, 2.6f))
                using (SolidBrush fb = new SolidBrush(Rgb(0x1C1C20)))
                    g.FillPath(fb, foot);
                using (LinearGradientBrush b = new LinearGradientBrush(new PointF(0, y - 1), new PointF(0, y + h + 1), Rgb(0x4A4A52), Rgb(0x303036)))
                    g.FillPath(b, cap);
                break;
            }
        }
    }

    static Color KeyInk(Kind k, bool lit)
    {
        switch (k)
        {
        case Kind.F3: case Kind.F32: return Rgb(0x6C6C6C);
        case Kind.DF3: return Rgb(0xE2E2E2);
        case Kind.I: return lit ? Rgb(0x202020) : Rgb(0xC8C8C8);
        default: return Rgb(0xFFFFFF);
        }
    }

    // ---- the textures ---------------------------------------------------------------------------------------

    // A, B, X, Y, Back or Start in one of the looks.
    static byte[] FaceTex(Kind k, Face f, int w, int h)
    {
        using (Canvas c = new Canvas(w, h, Background(k, f.Tint)))
        {
            // where the game's own button and letter sit in each look
            float bx, by, r, tx, ty;
            switch (k)
            {
            case Kind.F3: bx = 21.0f; by = 15.0f; r = 10.2f; tx = 21.3f; ty = 15.3f; break;
            case Kind.DF3: bx = 22.5f; by = 15.5f; r = 10.0f; tx = 22.5f; ty = 15.8f; break;
            case Kind.I: bx = 21.5f; by = h - 14.5f; r = 12.6f; tx = 21.8f; ty = h - 14.0f; break;
            default: bx = 15.5f; by = 16.0f; r = 11.5f; tx = 15.7f; ty = 16.2f; break;
            }
            if (f.Body == Body.Key || f.Body == Body.WideKey)
            {
                float kw = f.Body == Body.Key ? 19 : Math.Min(w - 3, 35), kh = 18.5f;
                Key(c.G, k, bx - kw / 2, by - kh / 2 - 0.8f, kw, kh, false);
                Symbol(c.G, f, bx, by - 0.8f, f.Body == Body.Key ? 10.5f : 10.0f, kw - 7.0f, KeyInk(k, false));
            }
            else
            {
                Button(c.G, k, f, bx, by, r);
                float size = f.Body == Body.Round ? 10.6f : 8.6f;
                Symbol(c.G, f, tx, ty, size, r * 1.5f, InkOf(k, f));
            }
            return Xds(c.Resolve(), w, h);
        }
    }

    // A bumper (pill) or trigger (tab) with its label; `right` mirrors the trigger's shape.
    static byte[] ShoulderTex(Kind k, string label, bool trigger, bool right, bool keys, int w, int h)
    {
        using (Canvas c = new Canvas(w, h, Background(k, Rgb(0))))
        {
            Graphics g = c.G;
            float cx = k == Kind.F3 ? 21.0f : 22.0f, cy = h / 2.0f + (trigger ? 0.5f : 1.0f);
            if (keys)
            {
                Key(g, k, cx - 9.5f, cy - 10.0f, 19, 18.5f, false);
                Text(g, label, LabelFont, 10.5f, cx, cy - 0.8f, 14, KeyInk(k, false));
                return Xds(c.Resolve(), w, h);
            }
            GraphicsPath shape;
            if (trigger)
            {
                // a tab with one deep corner, as the game's trigger icons lean
                float x = cx - 13.5f, y = cy - 11.5f;
                shape = right ? RoundRect(x, y, 27, 23, 3, 3, 3, 10) : RoundRect(x, y, 27, 23, 3, 3, 10, 3);
            }
            else
                shape = RoundRect(cx - 16.0f, cy - 8.5f, 32, 17, 8.5f);
            using (shape)
            {
                RectangleF b = shape.GetBounds();
                switch (k)
                {
                case Kind.F3:
                    using (LinearGradientBrush br = new LinearGradientBrush(new PointF(b.Left - 1, b.Top - 1), new PointF(b.Right + 1, b.Bottom + 1), Rgb(0xFFFFFF), Rgb(0xD4D4D4)))
                        g.FillPath(br, shape);
                    using (Pen rim = new Pen(Rgb(0xCDCDCD), 0.8f))
                        g.DrawPath(rim, shape);
                    break;
                case Kind.DF3:
                    using (LinearGradientBrush br = new LinearGradientBrush(new PointF(b.Left - 1, b.Top - 1), new PointF(b.Right + 1, b.Bottom + 1), Rgb(0x868687), Rgb(0x5E5E62)))
                        g.FillPath(br, shape);
                    using (Pen rim = new Pen(Rgb(0x424244), 0.8f))
                        g.DrawPath(rim, shape);
                    break;
                default: // translucent black, as the in-race icons
                    using (LinearGradientBrush br = new LinearGradientBrush(new PointF(b.Left - 1, b.Top - 1), new PointF(b.Right + 1, b.Bottom + 1), Black(0x48), Black(0xB4)))
                        g.FillPath(br, shape);
                    using (Pen rim = new Pen(Black(0x60), 1.0f))
                        g.DrawPath(rim, shape);
                    break;
                }
            }
            Color ink = k == Kind.F3 ? Rgb(0x929292) : k == Kind.DF3 ? Rgb(0xCFCFCF) : Rgb(0xB8B8B8);
            Text(g, label, LabelFont, 10.0f, cx + (trigger ? (right ? -0.5f : 0.5f) : 0), cy, trigger ? 20 : 25, ink);
            return Xds(c.Resolve(), w, h);
        }
    }

    // A label with a letter that reaches below the line (the keyboard's Q): the 18-row tab hints draw it smaller and
    // higher, or the tail is cut off and it reads as an O.
    static bool Tail(string label) { return label.IndexOf('Q') >= 0; }

    // One chevron: a V of thickness t in the box (x, y, w, h), opening away from `dir` (0 up, 1 down, 2 left, 3 right).
    static void Chevron(GraphicsPath p, float x, float y, float w, float h, float t, int dir)
    {
        PointF[] v;
        if (dir == 0) v = new PointF[] { new PointF(x + w / 2, y), new PointF(x + w, y + h), new PointF(x + w - t, y + h), new PointF(x + w / 2, y + h * t / (w / 2)), new PointF(x + t, y + h), new PointF(x, y + h) };
        else if (dir == 1) v = new PointF[] { new PointF(x + w / 2, y + h), new PointF(x + w, y), new PointF(x + w - t, y), new PointF(x + w / 2, y + h - h * t / (w / 2)), new PointF(x + t, y), new PointF(x, y) };
        else if (dir == 2) v = new PointF[] { new PointF(x, y + h / 2), new PointF(x + w, y), new PointF(x + w, y + t), new PointF(x + w * t / (h / 2), y + h / 2), new PointF(x + w, y + h - t), new PointF(x + w, y + h) };
        else v = new PointF[] { new PointF(x + w, y + h / 2), new PointF(x, y), new PointF(x, y + t), new PointF(x + w - w * t / (h / 2), y + h / 2), new PointF(x, y + h - t), new PointF(x, y + h) };
        p.AddPolygon(v);
    }

    // Common\Tab_Button_LB / _RB (48 x 18): two chevrons (up for LB, down for RB), then the label.
    static byte[] TabTex(string label, bool down)
    {
        using (Canvas c = new Canvas(48, 18, Alpha(0, Rgb(0x808080))))
        {
            using (GraphicsPath p = new GraphicsPath(FillMode.Winding))
            using (SolidBrush b = new SolidBrush(Rgb(0x808080)))
            {
                Chevron(p, 0, down ? 9 : 0, 17, 9, 5, down ? 1 : 0);
                Chevron(p, 0, down ? 0 : 9, 17, 9, 5, down ? 1 : 0);
                c.G.FillPath(b, p);
            }
            Text(c.G, label, LabelFont, Tail(label) ? 9.4f : 11.0f, 33.5f, Tail(label) ? 9.8f : 11.5f, 23, Rgb(0xB3B3B3));
            return Xds(c.Resolve(), 48, 18);
        }
    }

    // Common\Tab_Button_LBH ("LB <<": 48 x 18) / _RBH (">> RB").
    static byte[] TabSideTex(string label, bool right)
    {
        using (Canvas c = new Canvas(48, 18, Alpha(0, Rgb(0x808080))))
        {
            using (GraphicsPath p = new GraphicsPath(FillMode.Winding))
            using (SolidBrush b = new SolidBrush(Alpha(0x7F, Rgb(0x999999))))
            {
                if (right) { Chevron(p, 0, 1, 9, 17, 5, 3); Chevron(p, 9, 1, 9, 17, 5, 3); }
                else { Chevron(p, 30, 1, 9, 17, 5, 2); Chevron(p, 39, 1, 9, 17, 5, 2); }
                c.G.FillPath(b, p);
            }
            Text(c.G, label, LabelFont, Tail(label) ? 9.4f : 11.0f, right ? 32.0f : 16.0f, Tail(label) ? 9.8f : 11.5f, 23, Rgb(0xB3B3B3));
            return Xds(c.Resolve(), 48, 18);
        }
    }

    // Common\Tab_Button_Arrow_LB (64 x 27): a white tab with a round outer end; the chevrons and the label are
    // cut out of it, as in the game's own.
    static byte[] TabArrowTex(string label, bool right)
    {
        using (Canvas c = new Canvas(64, 27, Alpha(0, Rgb(0xFFFFFF))))
        {
            Graphics g = c.G;
            using (GraphicsPath tab = right ? RoundRect(-1, 0, 64, 27, 0, 13.5f, 13.5f, 0) : RoundRect(1, 0, 64, 27, 13.5f, 0, 0, 13.5f))
            using (SolidBrush b = new SolidBrush(Rgb(0xFFFFFF)))
                g.FillPath(b, tab);
            using (GraphicsPath holes = new GraphicsPath(FillMode.Winding))
            {
                if (right) { Chevron(holes, 38, 5, 8, 17, 4.6f, 3); Chevron(holes, 47, 5, 8, 17, 4.6f, 3); }
                else { Chevron(holes, 9, 5, 8, 17, 4.6f, 2); Chevron(holes, 18, 5, 8, 17, 4.6f, 2); }
                using (GraphicsPath t = TextPath(label, LabelFont, 11.5f, right ? 20.0f : 44.0f, 13.3f, 24))
                    holes.AddPath(t, false);
                g.CompositingMode = CompositingMode.SourceCopy;
                g.SmoothingMode = SmoothingMode.None;
                using (SolidBrush clear = new SolidBrush(Alpha(0, Rgb(0xFFFFFF))))
                    g.FillPath(clear, holes);
            }
            return Xds(c.Resolve(), 64, 27);
        }
    }

    // The d-pad as the four arrow keys (keyboard set); the lit keys are the directions the hint is about.
    static byte[] ArrowKeysTex(Kind k, bool up, bool down, bool left, bool right, int w, int h)
    {
        using (Canvas c = new Canvas(w, h, Background(k, Rgb(0))))
        {
            Graphics g = c.G;
            float cx = k == Kind.F3 ? 20.5f : 17.5f, cy = h / 2.0f + (k == Kind.F3 ? 0.5f : 2.0f), kw = 9.6f, kh = 8.6f, gap = 0.9f;
            bool any = up || down || left || right;
            float[] xs = { cx - kw / 2, cx - kw / 2, cx - kw * 1.5f - gap, cx + kw / 2 + gap };
            float[] ys = { cy - kh - gap, cy, cy, cy };
            bool[] lit = { up, down, left, right };
            for (int i = 0; i < 4; i++)
            {
                bool on = any && lit[i];
                using (GraphicsPath cap = RoundRect(xs[i], ys[i], kw, kh, 1.8f))
                {
                    Color fill, ink;
                    if (k == Kind.F3) { fill = Rgb(0xF1F1F1); ink = Rgb(0x7A7A7A); }
                    else if (on) { fill = Rgb(0xE6E6E6); ink = Rgb(0x1E1E1E); }
                    else { fill = Black(any ? 0x70 : 0xA0); ink = Alpha(any ? 0x90 : 0xFF, Rgb(0xB8B8B8)); }
                    using (SolidBrush b = new SolidBrush(fill))
                        g.FillPath(b, cap);
                    if (k == Kind.F3)
                        using (Pen rim = new Pen(Rgb(0xB9B9B9), 0.8f))
                            g.DrawPath(rim, cap);
                    float ax = xs[i] + kw / 2, ay = ys[i] + kh / 2, a = 2.3f;
                    PointF[] tri;
                    if (i == 0) tri = new PointF[] { new PointF(ax, ay - a), new PointF(ax + a * 1.15f, ay + a * 0.8f), new PointF(ax - a * 1.15f, ay + a * 0.8f) };
                    else if (i == 1) tri = new PointF[] { new PointF(ax, ay + a), new PointF(ax + a * 1.15f, ay - a * 0.8f), new PointF(ax - a * 1.15f, ay - a * 0.8f) };
                    else if (i == 2) tri = new PointF[] { new PointF(ax - a, ay), new PointF(ax + a * 0.8f, ay - a * 1.15f), new PointF(ax + a * 0.8f, ay + a * 1.15f) };
                    else tri = new PointF[] { new PointF(ax + a, ay), new PointF(ax - a * 0.8f, ay - a * 1.15f), new PointF(ax - a * 0.8f, ay + a * 1.15f) };
                    using (SolidBrush b = new SolidBrush(ink))
                        g.FillPolygon(b, tri);
                }
            }
            return Xds(c.Resolve(), w, h);
        }
    }

    // ---- sets -> files --------------------------------------------------------------------------------------

    sealed class Tex
    {
        public string Name;
        public byte[] Data;
        public Tex(string name, byte[] data) { Name = name; Data = data; }
    }

    static List<Tex> Make(Set s)
    {
        List<Tex> t = new List<Tex>();
        string[] letters = { "A", "B", "X", "Y" };
        Face[] faces = { s.A, s.B, s.X, s.Y };
        for (int i = 0; i < 4; i++)
        {
            t.Add(new Tex("UI4/" + letters[i] + "_Button_F3.xds", FaceTex(Kind.F3, faces[i], 40, 30)));
            t.Add(new Tex("UI4/" + letters[i] + "_Button_D_F3.xds", FaceTex(Kind.DF3, faces[i], 40, 30)));
            t.Add(new Tex("UI4/" + letters[i] + "_Button_I.xds", FaceTex(Kind.I, faces[i], 40, 31)));
            t.Add(new Tex("UI4/" + letters[i] + "_Button_Colored.xds", FaceTex(Kind.Colored, faces[i], 32, 32)));
        }
        t.Add(new Tex("UI4/A_Button_F3_2.xds", FaceTex(Kind.F32, s.A, 32, 32)));
        if (s.Back != null)
        {
            t.Add(new Tex("UI4/Back_Button_F3.xds", FaceTex(Kind.F3, s.Back, 40, 30)));
            t.Add(new Tex("UI4/Back_Button_I.xds", FaceTex(Kind.I, s.Back, 40, 31)));
        }
        if (s.Start != null)
        {
            t.Add(new Tex("UI4/Start_Button_F3.xds", FaceTex(Kind.F3, s.Start, 40, 30)));
            t.Add(new Tex("UI4/Start_Button_D_F3.xds", FaceTex(Kind.DF3, s.Start, 40, 30)));
            t.Add(new Tex("UI4/Start_Button_I.xds", FaceTex(Kind.I, s.Start, 40, 30)));
        }
        t.Add(new Tex("UI4/LTrigger_F3.xds", ShoulderTex(Kind.F3, s.LT, true, false, s.Keys, 40, 30)));
        t.Add(new Tex("UI4/RTrigger_F3.xds", ShoulderTex(Kind.F3, s.RT, true, true, s.Keys, 40, 30)));
        t.Add(new Tex("UI4/RTrigger_D_F3.xds", ShoulderTex(Kind.DF3, s.RT, true, true, s.Keys, 40, 30)));
        t.Add(new Tex("UI4/LTrigger_I.xds", ShoulderTex(Kind.I, s.LT, true, false, s.Keys, 40, 30)));
        t.Add(new Tex("UI4/RBumper_F3.xds", ShoulderTex(Kind.I, s.RB, false, true, s.Keys, 40, 31)));
        t.Add(new Tex("UI4/LBumper_I.xds", ShoulderTex(Kind.I, s.LB, false, false, s.Keys, 40, 30)));
        t.Add(new Tex("UI4/RBumper_I.xds", ShoulderTex(Kind.I, s.RB, false, true, s.Keys, 40, 30)));
        t.Add(new Tex("UI4/Common/Tab_Button_LB.xds", TabTex(s.LB, false)));
        t.Add(new Tex("UI4/Common/Tab_Button_RB.xds", TabTex(s.RB, true)));
        t.Add(new Tex("UI4/Common/Tab_Button_LBH.xds", TabSideTex(s.LB, false)));
        t.Add(new Tex("UI4/Common/Tab_Button_RBH.xds", TabSideTex(s.RB, true)));
        t.Add(new Tex("UI4/Common/Tab_Button_Arrow_LB.xds", TabArrowTex(s.LB, false)));
        t.Add(new Tex("UI4/Common/Tab_Button_Arrow_RB.xds", TabArrowTex(s.RB, true)));
        if (s.Keys)
        {
            t.Add(new Tex("UI4/D_Pad_Button_F3.xds", ArrowKeysTex(Kind.F3, false, false, false, false, 40, 30)));
            t.Add(new Tex("UI4/D_Pad_I.xds", ArrowKeysTex(Kind.I, false, false, false, false, 40, 31)));
            t.Add(new Tex("UI4/D_Pad_I_Left.xds", ArrowKeysTex(Kind.I, false, false, true, false, 40, 31)));
            t.Add(new Tex("UI4/D_Pad_I_Right.xds", ArrowKeysTex(Kind.I, false, false, false, true, 40, 31)));
            t.Add(new Tex("UI4/D_Pad_I_Left_Right.xds", ArrowKeysTex(Kind.I, false, false, true, true, 40, 31)));
            t.Add(new Tex("UI4/D_Pad_I_UpDown.xds", ArrowKeysTex(Kind.I, true, true, false, false, 40, 31)));
        }
        return t;
    }

    // Reads a texture written by Xds back (for the preview sheet, and as a check of the encoder).
    static byte[] Decode(byte[] f, out int w, out int h)
    {
        uint d0 = (uint)(f[0x1C] << 24 | f[0x1D] << 16 | f[0x1E] << 8 | f[0x1F]);
        uint d2 = (uint)(f[0x24] << 24 | f[0x25] << 16 | f[0x26] << 8 | f[0x27]);
        w = (int)(d2 & 0x1FFF) + 1; h = (int)((d2 >> 13) & 0x1FFF) + 1;
        int pitch = (int)((d0 >> 22) & 0x1FF) * 32;
        byte[] rgba = new byte[w * h * 4];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int o = 52 + TiledOffset(x, y, pitch), s = (y * w + x) * 4;
                rgba[s] = f[o + 1]; rgba[s + 1] = f[o + 2]; rgba[s + 2] = f[o + 3]; rgba[s + 3] = f[o];
            }
        return rgba;
    }

    static void Sheet(List<Tex> texs, string path, int scale, int columns)
    {
        int cw = 64 * scale + 8, ch = 32 * scale + 8, rows = (texs.Count + columns - 1) / columns;
        using (Bitmap bmp = new Bitmap(cw * columns, ch * rows, PixelFormat.Format32bppArgb))
        {
            using (Graphics g = Graphics.FromImage(bmp))
                g.Clear(Color.FromArgb(255, 40, 40, 46));
            for (int i = 0; i < texs.Count; i++)
            {
                int w, h;
                byte[] px = Decode(texs[i].Data, out w, out h);
                int ox = (i % columns) * cw + 4, oy = (i / columns) * ch + 4;
                for (int y = 0; y < h * scale; y++)
                    for (int x = 0; x < w * scale; x++)
                    {
                        int s = ((y / scale) * w + x / scale) * 4, a = px[s + 3];
                        int bg = ((x / 8 + y / 8) & 1) != 0 ? 70 : 110;
                        bmp.SetPixel(ox + x, oy + y, Color.FromArgb(255, (px[s] * a + bg * (255 - a)) / 255, (px[s + 1] * a + bg * (255 - a)) / 255, (px[s + 2] * a + (bg + 10) * (255 - a)) / 255));
                    }
            }
            bmp.Save(path, ImageFormat.Png);
        }
    }

    // Writes the zip (and, with a preview folder, one sheet a set). Returns a summary line a set.
    public static string[] Build(string zipPath, string previewDir, int scale)
    {
        List<string> report = new List<string>();
        DateTimeOffset stamp = new DateTimeOffset(2026, 1, 1, 0, 0, 0, TimeSpan.Zero); // fixed: the same art gives the same zip
        using (FileStream fs = new FileStream(zipPath, FileMode.Create))
        using (ZipArchive zip = new ZipArchive(fs, ZipArchiveMode.Create))
            foreach (Set s in Sets())
            {
                List<Tex> texs = Make(s);
                long bytes = 0;
                foreach (Tex t in texs)
                {
                    ZipArchiveEntry e = zip.CreateEntry(s.Name + "/" + t.Name, CompressionLevel.Optimal);
                    e.LastWriteTime = stamp;
                    using (Stream o = e.Open())
                        o.Write(t.Data, 0, t.Data.Length);
                    bytes += t.Data.Length;
                }
                if (!string.IsNullOrEmpty(previewDir))
                    Sheet(texs, Path.Combine(previewDir, s.Name + ".png"), scale, 8);
                report.Add(s.Name + ": " + texs.Count + " textures, " + bytes + " bytes");
            }
        return report.ToArray();
    }
}
