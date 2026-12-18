using System.Buffers.Binary;
using System.Diagnostics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using BCnEncoder.Decoder;
using BCnEncoder.Encoder;
using BCnEncoder.Shared;
using SoulsFormats;

// Shrinks oversized textures inside every TPF of a binder (parts, chr texbnd, ...).
// A texture whose longer edge exceeds maxEdge is Lanczos3-resized to fit, re-encoded in
// its own BC format with a full mip chain, and written back in place; everything else
// stays byte-identical. Identical source textures are encoded once (cacheDir), so the
// four slot files of one outfit share the work.
public static class DownscaleCommand
{
    static string Hash(byte[] b) => Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
    static void Need(bool ok, string message) { if (!ok) throw new InvalidDataException(message); }

    sealed record Dds(int Width, int Height, int Mips, int DataOffset, CompressionFormat Format, int BlockBytes, string Label);

    static Dds ReadDds(byte[] d)
    {
        Need(d.Length >= 128 && Encoding.ASCII.GetString(d, 0, 4) == "DDS " && BinaryPrimitives.ReadInt32LittleEndian(d.AsSpan(4)) == 124, "Invalid DDS header");
        int h = BinaryPrimitives.ReadInt32LittleEndian(d.AsSpan(12)), w = BinaryPrimitives.ReadInt32LittleEndian(d.AsSpan(16));
        int mips = Math.Max(1, BinaryPrimitives.ReadInt32LittleEndian(d.AsSpan(28)));
        string four = Encoding.ASCII.GetString(d, 84, 4);
        if (four == "DX10")
        {
            Need(d.Length >= 148, "Truncated DX10 header");
            int dxgi = BinaryPrimitives.ReadInt32LittleEndian(d.AsSpan(128));
            return dxgi switch
            {
                71 or 72 => new Dds(w, h, mips, 148, CompressionFormat.Bc1, 8, "BC1:" + dxgi),
                77 or 78 => new Dds(w, h, mips, 148, CompressionFormat.Bc3, 16, "BC3:" + dxgi),
                80 or 81 => new Dds(w, h, mips, 148, CompressionFormat.Bc4, 8, "BC4:" + dxgi),
                83 or 84 => new Dds(w, h, mips, 148, CompressionFormat.Bc5, 16, "BC5:" + dxgi),
                98 or 99 => new Dds(w, h, mips, 148, CompressionFormat.Bc7, 16, "BC7:" + dxgi),
                _ => throw new InvalidDataException("Unsupported DXGI format " + dxgi)
            };
        }
        return four switch
        {
            "DXT1" => new Dds(w, h, mips, 128, CompressionFormat.Bc1, 8, four),
            "DXT5" => new Dds(w, h, mips, 128, CompressionFormat.Bc3, 16, four),
            "ATI1" or "BC4U" => new Dds(w, h, mips, 128, CompressionFormat.Bc4, 8, four),
            "ATI2" or "BC5U" => new Dds(w, h, mips, 128, CompressionFormat.Bc5, 16, four),
            _ => throw new InvalidDataException("Unsupported DDS fourCC " + four)
        };
    }

    static int Blocks(int n) => Math.Max(1, (n + 3) / 4);

    // Fits the longer edge to maxEdge; both edges stay multiples of 4 (whole BC blocks).
    static (int W, int H) Fit(int w, int h, int maxEdge)
    {
        double s = (double)maxEdge / Math.Max(w, h);
        int nw = Math.Max(4, (int)Math.Round(w * s / 4) * 4), nh = Math.Max(4, (int)Math.Round(h * s / 4) * 4);
        return (nw, nh);
    }

    static byte[] Encode(byte[] source, Dds dds, int maxEdge, string? previewDir, string previewKey, out (int W, int H, int Mips) result)
    {
        var top = source.AsMemory(dds.DataOffset, Blocks(dds.Width) * Blocks(dds.Height) * dds.BlockBytes).ToArray();
        var pixels = new BcDecoder().DecodeRaw(top, dds.Width, dds.Height, dds.Format);
        var (nw, nh) = Fit(dds.Width, dds.Height, maxEdge);
        byte[] resized = Lanczos.Resize(pixels, dds.Width, dds.Height, nw, nh);
        if (previewDir != null) Preview.SaveCrop(previewDir, previewKey, "before", i => pixels[i], dds.Width, dds.Height);
        pixels = null!;
        var encoder = new BcEncoder(dds.Format);
        encoder.OutputOptions.GenerateMipMaps = true;
        encoder.OutputOptions.Quality = CompressionQuality.Balanced;
        encoder.Options.IsParallel = true;
        byte[][] mips = encoder.EncodeToRawBytes(resized, nw, nh, PixelFormat.Rgba32);
        Need(mips[0].Length == Blocks(nw) * Blocks(nh) * dds.BlockBytes, "Unexpected top mip size");
        var output = new byte[dds.DataOffset + mips.Sum(m => (long)m.Length)];
        Buffer.BlockCopy(source, 0, output, 0, dds.DataOffset);
        uint flags = BinaryPrimitives.ReadUInt32LittleEndian(output.AsSpan(8)) | 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000;
        if (mips.Length > 1) flags |= 0x20000;
        flags &= ~0x8u; // pitch is replaced by linear size
        BinaryPrimitives.WriteUInt32LittleEndian(output.AsSpan(8), flags);
        BinaryPrimitives.WriteInt32LittleEndian(output.AsSpan(12), nh);
        BinaryPrimitives.WriteInt32LittleEndian(output.AsSpan(16), nw);
        BinaryPrimitives.WriteInt32LittleEndian(output.AsSpan(20), mips[0].Length);
        BinaryPrimitives.WriteInt32LittleEndian(output.AsSpan(28), mips.Length);
        uint caps = 0x1000u | (mips.Length > 1 ? 0x400008u : 0u);
        BinaryPrimitives.WriteUInt32LittleEndian(output.AsSpan(108), caps);
        long at = dds.DataOffset;
        foreach (var m in mips) { Buffer.BlockCopy(m, 0, output, (int)at, m.Length); at += m.Length; }
        if (previewDir != null)
        {
            var back = new BcDecoder().DecodeRaw(mips[0], nw, nh, dds.Format);
            Preview.SaveCrop(previewDir, previewKey, "after", i => back[i], nw, nh);
        }
        result = (nw, nh, mips.Length);
        return output;
    }

    public static int Run(string input, string output, string maxEdgeText, string cacheDir, string reportPath, string? previewDir, string? onlyPath)
    {
        int maxEdge = int.Parse(maxEdgeText);
        // Optional allow-list of TPF texture names (one per line); others are left untouched.
        HashSet<string>? only = onlyPath == null ? null : File.ReadAllLines(onlyPath).Select(l => l.Trim()).Where(l => l.Length > 0)
            .ToHashSet(StringComparer.OrdinalIgnoreCase);
        Need(only == null || only.Count > 0, "--only list is empty");
        var onlySeen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        Need(maxEdge >= 256 && maxEdge % 4 == 0, "maxEdge must be a multiple of 4 and >= 256");
        Need(!string.Equals(Path.GetFullPath(input), Path.GetFullPath(output), StringComparison.OrdinalIgnoreCase), "Output must differ from input");
        Directory.CreateDirectory(cacheDir);
        if (previewDir != null) Directory.CreateDirectory(previewDir);
        byte[] inputBytes = File.ReadAllBytes(input);
        var bnd = BND4.Read(inputBytes);
        var before = bnd.Files.Select(f => (f.ID, f.Name, f.Flags, Sha: Hash(f.Bytes))).ToList();
        var rows = new List<object>();
        int changedTextures = 0;
        foreach (var file in bnd.Files.Where(f => f.Name.EndsWith(".tpf", StringComparison.OrdinalIgnoreCase)))
        {
            var tpf = TPF.Read(file.Bytes);
            bool changed = false;
            foreach (var tex in tpf.Textures)
            {
                if (only != null && !only.Contains(tex.Name)) continue;
                onlySeen.Add(tex.Name);
                byte[] src = tex.Bytes;
                var dds = ReadDds(src);
                if (Math.Max(dds.Width, dds.Height) <= maxEdge) continue;
                string sha = Hash(src), key = sha[..32] + "-" + maxEdge + "-mips";
                string cached = Path.Combine(cacheDir, key + ".dds");
                var sw = Stopwatch.StartNew();
                bool reused = File.Exists(cached);
                byte[] dst;
                if (reused) dst = File.ReadAllBytes(cached);
                else
                {
                    dst = Encode(src, dds, maxEdge, previewDir, key, out _);
                    File.WriteAllBytes(cached + ".tmp", dst);
                    File.Move(cached + ".tmp", cached, true);
                }
                var check = ReadDds(dst);
                Need(check.Format == dds.Format && Math.Max(check.Width, check.Height) <= maxEdge && check.Mips > 1, tex.Name + ": bad output header");
                tex.Bytes = dst;
                tex.Mipmaps = (byte)check.Mips;
                changed = true; ++changedTextures;
                rows.Add(new { Member = file.Name, tex.Name, Format = dds.Label, Before = $"{dds.Width}x{dds.Height} mips={dds.Mips}", After = $"{check.Width}x{check.Height} mips={check.Mips}",
                    BeforeBytes = src.Length, AfterBytes = dst.Length, Sha256 = sha, NewSha256 = Hash(dst), Reused = reused, Seconds = Math.Round(sw.Elapsed.TotalSeconds, 1) });
                Console.WriteLine($"{Path.GetFileName(input)} {tex.Name}: {dds.Width}x{dds.Height} -> {check.Width}x{check.Height} mips={check.Mips}{(reused ? " (cached)" : "")} {sw.Elapsed.TotalSeconds:F1}s");
            }
            if (changed) file.Bytes = tpf.Write();
        }
        if (only != null)
        {
            var missing = only.Where(n => !onlySeen.Contains(n)).ToList();
            Need(missing.Count == 0, "--only names not found in any TPF: " + string.Join(", ", missing.Take(10)));
        }
        Need(changedTextures > 0, "No texture exceeds maxEdge; nothing to write");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        bnd.Write(output + ".tmp");
        // Readback: same members in the same order; only resized textures differ.
        var reread = BND4.Read(output + ".tmp");
        Need(reread.Files.Count == before.Count, "Member count changed");
        for (int i = 0; i < before.Count; ++i)
        {
            var f = reread.Files[i]; var b = before[i];
            Need(f.ID == b.ID && f.Name == b.Name && f.Flags == b.Flags, "Member identity changed: " + b.Name);
            if (!b.Name.EndsWith(".tpf", StringComparison.OrdinalIgnoreCase)) { Need(Hash(f.Bytes) == b.Sha, "Non-texture member changed: " + b.Name); continue; }
            var oldTpf = TPF.Read(bnd.Files[i].Bytes); var newTpf = TPF.Read(f.Bytes);
            Need(oldTpf.Textures.Count == newTpf.Textures.Count, "Texture count changed: " + b.Name);
            for (int t = 0; t < newTpf.Textures.Count; ++t)
                Need(newTpf.Textures[t].Name == oldTpf.Textures[t].Name && Hash(newTpf.Textures[t].Bytes) == Hash(oldTpf.Textures[t].Bytes), "Texture readback mismatch: " + newTpf.Textures[t].Name);
        }
        File.Move(output + ".tmp", output, true);
        var report = new
        {
            Input = input, InputSha256 = Hash(inputBytes), InputLength = inputBytes.Length, Compression = bnd.Compression.GetType().Name,
            Output = output, OutputSha256 = Hash(File.ReadAllBytes(output)), OutputLength = new FileInfo(output).Length,
            MaxEdge = maxEdge, OnlyList = onlyPath, OnlyCount = only?.Count, Encoder = "BCnEncoder.Net 2.3.0 Balanced, Lanczos3 top level, full mip chain, same BC format",
            ChangedTextures = changedTextures, Textures = rows
        };
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping }));
        Console.WriteLine($"OK {output} {inputBytes.Length / 1048576.0:F1}MiB -> {new FileInfo(output).Length / 1048576.0:F1}MiB ({changedTextures} textures)");
        return 0;
    }

    // Same UV window from the source and from the decoded result, raw RGBA, for side-by-side review images.
    static class Preview
    {
        public static void SaveCrop(string dir, string key, string name, Func<long, ColorRgba32> at, int w, int h)
        {
            const double u0 = 0.40, v0 = 0.30, span = 0.15;
            int cw = (int)(w * span), ch = (int)(h * span), x0 = (int)(w * u0), y0 = (int)(h * v0);
            var buf = new byte[(long)cw * ch * 4];
            for (int y = 0; y < ch; ++y)
                for (int x = 0; x < cw; ++x)
                {
                    var c = at((long)(y0 + y) * w + x0 + x); long o = ((long)y * cw + x) * 4;
                    buf[o] = c.r; buf[o + 1] = c.g; buf[o + 2] = c.b; buf[o + 3] = c.a;
                }
            File.WriteAllBytes(Path.Combine(dir, $"{key}-{name}-{cw}x{ch}.rgba"), buf);
        }
    }

    static class Lanczos
    {
        const int A = 3;
        static double Kernel(double x)
        {
            x = Math.Abs(x);
            if (x < 1e-8) return 1;
            if (x >= A) return 0;
            double px = Math.PI * x;
            return A * Math.Sin(px) * Math.Sin(px / A) / (px * px);
        }
        static (int[] Start, float[][] Weights) Plan(int src, int dst)
        {
            double scale = (double)src / dst, support = A * Math.Max(1, scale);
            var start = new int[dst]; var weights = new float[dst][];
            for (int i = 0; i < dst; ++i)
            {
                double center = (i + 0.5) * scale;
                int lo = Math.Max(0, (int)Math.Floor(center - support)), hi = Math.Min(src - 1, (int)Math.Ceiling(center + support));
                var w = new double[hi - lo + 1]; double sum = 0;
                for (int j = lo; j <= hi; ++j) { w[j - lo] = Kernel((j + 0.5 - center) / Math.Max(1, scale)); sum += w[j - lo]; }
                start[i] = lo; weights[i] = w.Select(v => (float)(v / sum)).ToArray();
            }
            return (start, weights);
        }
        static byte Clamp(float v) => v <= 0 ? (byte)0 : v >= 255 ? (byte)255 : (byte)(v + 0.5f);
        public static byte[] Resize(ColorRgba32[] src, int sw, int sh, int dw, int dh)
        {
            var (hs, hw) = Plan(sw, dw);
            var tmp = new byte[(long)dw * sh * 4];
            Parallel.For(0, sh, y =>
            {
                long row = (long)y * sw;
                for (int x = 0; x < dw; ++x)
                {
                    float r = 0, g = 0, b = 0, a = 0; var w = hw[x]; int s = hs[x];
                    for (int k = 0; k < w.Length; ++k) { var c = src[row + s + k]; float f = w[k]; r += c.r * f; g += c.g * f; b += c.b * f; a += c.a * f; }
                    long o = ((long)y * dw + x) * 4; tmp[o] = Clamp(r); tmp[o + 1] = Clamp(g); tmp[o + 2] = Clamp(b); tmp[o + 3] = Clamp(a);
                }
            });
            var (vs, vw) = Plan(sh, dh);
            var dst = new byte[(long)dw * dh * 4];
            Parallel.For(0, dh, y =>
            {
                var w = vw[y]; int s = vs[y];
                var acc = new float[dw * 4];
                for (int k = 0; k < w.Length; ++k)
                {
                    float f = w[k]; long row = (long)(s + k) * dw * 4;
                    for (int i = 0; i < dw * 4; ++i) acc[i] += tmp[row + i] * f;
                }
                long o = (long)y * dw * 4;
                for (int i = 0; i < dw * 4; ++i) dst[o + i] = Clamp(acc[i]);
            });
            return dst;
        }
    }
}
