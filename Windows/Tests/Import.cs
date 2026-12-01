using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Security.Cryptography;
using System.Threading;
using D = System.Collections.Generic.Dictionary<string, object>;
namespace Shengke
{
static class ImportedFixtures
{
    static byte[] Ncm(byte[] audio)
    {
        byte[] seed = Encoding.ASCII.GetBytes("Shengke-Test"),
               plain = Encoding.ASCII.GetBytes("neteasecloudmusic").Concat(seed).ToArray(), encrypted;
        using (var aes = Aes.Create())
        {
            aes.Key = Encoding.ASCII.GetBytes("hzHRAmso5kInbaxW");
            aes.Mode = CipherMode.ECB;
            aes.Padding = PaddingMode.PKCS7;
            using (var cipher = aes.CreateEncryptor()) encrypted =
                cipher.TransformFinalBlock(plain, 0, plain.Length);
        }
        byte[] box = Enumerable.Range(0, 256).Select(i => (byte)i).ToArray(), mask = new byte[256];
        int j = 0;
        for (int i = 0; i < 256; i++)
        {
            j = (j + box[i] + seed[i % seed.Length]) & 255;
            byte t = box[i];
            box[i] = box[j];
            box[j] = t;
        }
        for (int i = 0; i < 256; i++)
        {
            int a = (i + 1) & 255;
            mask[i] = box[(box[a] + box[(a + box[a]) & 255]) & 255];
        }
        using (var m = new MemoryStream()) using (var w = new BinaryWriter(m))
        {
            w.Write(Encoding.ASCII.GetBytes("CTENFDAM"));
            w.Write((ushort)0);
            w.Write(encrypted.Length);
            w.Write(encrypted.Select(b => (byte)(b ^ 0x64)).ToArray());
            w.Write(new byte[17]);
            w.Write(audio.Select((b, i) => (byte)(b ^ mask[i & 255])).ToArray());
            return m.ToArray();
        }
    }
    public static void Run(string dir)
    {
        var token = CancellationToken.None;
        using (var tmp = new Scratch())
        {
            string flac = Path.Combine(dir, "保存-4.flac");
            var bytes = File.ReadAllBytes(flac);
            string sample = tmp.File("测试.ncm");
            File.WriteAllBytes(sample, Ncm(bytes));
            Func<string, D> decode = p =>
                (D)Runtime.Worker(J.Obj("cmd", "decode", "path", p, "dir", tmp.Dir), tmp, token);
            var result = decode(sample);
            if (result.S("wrapper") != "NCM" || !File.ReadAllBytes(result.S("path")).SequenceEqual(bytes))
                throw new Exception("NCM");
            Console.WriteLine("PASS complete synthetic NCM, byte-identical FLAC");
            var kwm = new byte[1024 + bytes.Length];
            Encoding.ASCII.GetBytes("yeelion-kuwo-tme").CopyTo(kwm, 0);
            kwm[24] = 0x39;
            kwm[25] = 0x30;
            for (int i = 0; i < bytes.Length; i++)
                kwm[i + 1024] =
                    (byte)(bytes[i] ^ "12345"[(i % 32) % 5] ^ "MoOtOiTvINGwd2E6n0E1i7L5t2IoOoNk"[i % 32]);
            string k = tmp.File("测试.kwm");
            File.WriteAllBytes(k, kwm);
            if (!File.ReadAllBytes(decode(k).S("path")).SequenceEqual(bytes))
                throw new Exception("KWM");
            Console.WriteLine("PASS complete KWM");
            string ogg = tmp.File("测试.ogg");
            Runtime.FF(token, "-i", flac, "-c:a", "libvorbis", ogg);
            result = decode(ogg);
            if (new FileInfo(result.S("raw")).Length != 96000L * 2 * 4)
                throw new Exception("Ogg frames");
            Console.WriteLine("PASS Ogg Vorbis integrity / exact frame count");
            var corrupt = File.ReadAllBytes(ogg);
            corrupt[corrupt.Length - 2] ^= 0x11;
            File.WriteAllBytes(ogg, corrupt);
            bool rejected = false;
            try
            {
                decode(ogg);
            }
            catch (InvalidOperationException)
            {
                rejected = true;
            }
            if (!rejected)
                throw new Exception("Ogg corruption");
            Console.WriteLine("PASS corrupt Ogg rejected");
            string fixtures = Path.Combine(dir, "fixtures");
            if (!Directory.Exists(fixtures))
                return;
            foreach (string variant in new[] { "qmc0_static", "mflac_map", "mflac_rc4", "mflac0_rc4",
                                               "mgg_map" })
            {
                var input = File.ReadAllBytes(Path.Combine(fixtures, variant + "_raw.bin"))
                                .Concat(File.ReadAllBytes(Path.Combine(fixtures, variant + "_suffix.bin")))
                                .ToArray();
                var expected = File.ReadAllBytes(Path.Combine(fixtures, variant + "_target.bin"));
                string file = tmp.File(variant + "." + variant.Split('_')[0]);
                File.WriteAllBytes(file, input);
                if (variant == "mgg_map")
                {
                    try
                    {
                        decode(file);
                    }
                    catch (InvalidOperationException)
                    {
                    } /* Upstream only distributes the first 64 KiB of this Ogg stream. */
                }
                else
                    decode(file);
                var ext = variant == "mgg_map" ? "ogg" : variant == "qmc0_static" ? "mp3" : "flac";
                var payload = File.ReadAllBytes(tmp.File("payload." + ext));
                if (!expected.SequenceEqual(payload))
                    throw new Exception(variant);
                Console.WriteLine("PASS upstream 64 KiB " + variant);
            }
        }
    }
}
}
