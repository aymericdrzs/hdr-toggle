// Outil de build uniquement : dessine les icônes (PNG par état/taille + .ico de l'exe).
// Il n'est pas embarqué dans HDRToggle.exe, qui n'utilise donc pas GDI+ à l'exécution.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.IO;

static class IconMaker
{
    public static readonly int[] TraySizes = { 16, 20, 24, 32, 40, 48, 64 };

    static void Main(string[] args)
    {
        string dir = args[0];
        Directory.CreateDirectory(dir);
        string[] names = { "na", "off", "on" };
        for (int state = -1; state <= 1; state++)
            foreach (int s in TraySizes)
                using (var bmp = DrawBadge(s, state))
                    bmp.Save(Path.Combine(dir, names[state + 1] + s + ".png"), ImageFormat.Png);
        MakeIco(Path.Combine(dir, "HDRToggle.ico"));
    }

    static Bitmap DrawBadge(int size, int state)
    {
        var bmp = new Bitmap(size, size, PixelFormat.Format32bppArgb);
        using (var g = Graphics.FromImage(bmp))
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
            g.Clear(Color.Transparent);

            float pad = size * 0.03f;
            var rect = new RectangleF(pad, size * 0.18f, size - 2 * pad, size * 0.64f);
            using (var path = RoundRect(rect, size * 0.16f))
            {
                if (state == 1)
                    using (var br = new LinearGradientBrush(rect, Color.FromArgb(255, 200, 40), Color.FromArgb(255, 110, 20), LinearGradientMode.Vertical))
                        g.FillPath(br, path);
                else
                    using (var br = new SolidBrush(Color.FromArgb(state == -1 ? 70 : 110, 110, 110)))
                        g.FillPath(br, path);
            }

            Color textColor = state == 1 ? Color.FromArgb(40, 20, 0) : Color.FromArgb(235, 235, 235);
            using (var f = new Font("Segoe UI", size * 0.34f, FontStyle.Bold, GraphicsUnit.Pixel))
            using (var br = new SolidBrush(textColor))
            using (var sf = new StringFormat())
            {
                sf.Alignment = StringAlignment.Center;
                sf.LineAlignment = StringAlignment.Center;
                g.DrawString("HDR", f, br, new RectangleF(rect.X - size * 0.1f, rect.Y, rect.Width + size * 0.2f, rect.Height), sf);
            }

            if (state == -1)
                using (var pen = new Pen(Color.FromArgb(230, 60, 60), size * 0.08f))
                    g.DrawLine(pen, size * 0.15f, size * 0.85f, size * 0.85f, size * 0.15f);
        }
        return bmp;
    }

    static GraphicsPath RoundRect(RectangleF r, float rad)
    {
        var p = new GraphicsPath();
        float d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
        p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    static void MakeIco(string path)
    {
        int[] sizes = { 16, 24, 32, 48, 64, 256 };
        var pngs = new List<byte[]>();
        foreach (int s in sizes)
            using (var bmp = DrawBadge(s, 1))
            using (var ms = new MemoryStream())
            {
                bmp.Save(ms, ImageFormat.Png);
                pngs.Add(ms.ToArray());
            }
        using (var w = new BinaryWriter(File.Create(path)))
        {
            w.Write((short)0); w.Write((short)1); w.Write((short)sizes.Length);
            int offset = 6 + 16 * sizes.Length;
            for (int i = 0; i < sizes.Length; i++)
            {
                byte b = (byte)(sizes[i] >= 256 ? 0 : sizes[i]);
                w.Write(b); w.Write(b); w.Write((byte)0); w.Write((byte)0);
                w.Write((short)1); w.Write((short)32);
                w.Write(pngs[i].Length); w.Write(offset);
                offset += pngs[i].Length;
            }
            foreach (var b in pngs) w.Write(b);
        }
    }
}
