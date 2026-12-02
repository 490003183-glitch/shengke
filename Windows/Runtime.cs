using System;
using System.IO;
using System.Text;
using System.Linq;
using System.Collections.Generic;
using System.Diagnostics;
using System.Threading;
using System.Threading.Tasks;
using System.Runtime.InteropServices;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using D = System.Collections.Generic.Dictionary<string, object>;

namespace Shengke
{
static class J
{
    public static D Obj(params object[] fields)
    {
        var d = new D();
        for (int i = 0; i < fields.Length; i += 2)
            d.Add((string)fields[i], fields[i + 1]);
        return d;
    }
    public static double N(this D d, string k)
    {
        return Convert.ToDouble(d[k], System.Globalization.CultureInfo.InvariantCulture);
    }
    public static long L(this D d, string k)
    {
        return Convert.ToInt64(d[k]);
    }
    public static int I(this D d, string k)
    {
        return Convert.ToInt32(d[k]);
    }
    public static string S(this D d, string k)
    {
        return Convert.ToString(d[k]);
    }
    public static bool B(this D d, string k)
    {
        return Convert.ToBoolean(d[k]);
    }
    public static D[] Rows(this D d, string k)
    {
        return ((System.Collections.IEnumerable)d[k]).Cast<D>().ToArray();
    }
    public static JavaScriptSerializer Serializer
    {
        get {
            return new JavaScriptSerializer { MaxJsonLength = 64000000 };
        }
    }
    public static string Json(object o)
    {
        return Serializer.Serialize(o);
    }
    public static object Parse(string s)
    {
        return Serializer.DeserializeObject(s);
    }
}
static class Native
{
    [DllImport("ShengkeEngine.dll", CallingConvention = CallingConvention.Cdecl)]
    static extern IntPtr sk_command(byte[] json);
    [DllImport("ShengkeEngine.dll")]
    public static extern void sk_peaks(double start, double span, int width, [Out] float[] peaks);
    [DllImport("ShengkeEngine.dll")]
    public static extern int sk_stream(long start, int frames, [Out] float[] samples);
    [DllImport("ShengkeEngine.dll")]
    public static extern void sk_cancel(int flag);
    [DllImport("ShengkeEngine.dll")]
    public static extern int sk_progress();
    [DllImport("ShengkeEngine.dll")]
    public static extern void sk_branch_peaks(int track, long origin, double start, double span, int width, [Out] float[] peaks);
    [DllImport("ShengkeEngine.dll")]
    public static extern int sk_branch_stream(long start, int frames, [Out] float[] samples, [Out] float[] peaks);
    [DllImport("ShengkeEngine.dll")]
    public static extern IntPtr sk_meter_new(int rate, int channels);
    [DllImport("ShengkeEngine.dll")]
    public static extern void sk_meter_free(IntPtr meter);
    [DllImport("ShengkeEngine.dll")]
    public static extern void sk_meter_feed(IntPtr meter, float[] samples, int frames, [Out] double[] values);
    [DllImport("ShengkeEngine.dll")]
    public static extern void sk_meter_reset(IntPtr meter);
    public static object Call(string cmd, params object[] fields)
    {
        var d = J.Obj(fields);
        d["cmd"] = cmd;
        return Call(d);
    }
    public static object Call(D request)
    {
        var p = sk_command(Encoding.UTF8.GetBytes(J.Json(request) + "\0"));
        int n = 0;
        while (Marshal.ReadByte(p, n) != 0)
            n++;
        var bytes = new byte[n];
        Marshal.Copy(p, bytes, 0, n);
        var result = (D)J.Parse(Encoding.UTF8.GetString(bytes));
        if (result.ContainsKey("error"))
            throw new InvalidOperationException(result.S("error"));
        return result["ok"];
    }
}
sealed class Scratch : IDisposable
{
    public readonly string Dir;
    public Scratch()
    {
        Dir = Path.Combine(Runtime.Data, "temp", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Dir);
    }
    public string File(string name)
    {
        return Path.Combine(Dir, name);
    }
    public void Dispose()
    {
        try
        {
            Directory.Delete(Dir, true);
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }
}
static class Runtime
{
    public static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    public static readonly string Data = Path.Combine(Root, "用户数据");
    public static readonly string[] Formats = { "WAV 24-bit",
                                                "WAV 16-bit",
                                                "WAV 32-bit float",
                                                "AIFF 24-bit",
                                                "FLAC",
                                                "ALAC",
                                                "AAC（M4A）",
                                                "MP3",
                                                "AAC（ADTS）",
                                                "WAV 32-bit PCM",
                                                "WAV 8-bit PCM",
                                                "AIFF 16-bit",
                                                "AIFF 32-bit",
                                                "WAV 64-bit float",
                                                "AIFF 32-bit float",
                                                "AIFF 64-bit float" };
    public static readonly string[] Ext = { "wav", "wav", "wav", "aiff", "flac", "m4a", "m4a",  "mp3",
                                            "aac", "wav", "wav", "aiff", "aiff", "wav", "aiff", "aiff" };
    static readonly string[] Codec = { "pcm_s24le", "pcm_s16le", "pcm_f32le", "pcm_s24be",
                                       "flac",      "alac",      "aac",       "libmp3lame",
                                       "aac",       "pcm_s32le", "pcm_u8",    "pcm_s16be",
                                       "pcm_s32be", "pcm_f64le", "pcm_f32be", "pcm_f64be" };
    public static string Quote(string value)
    {
        var s = new StringBuilder("\"");
        int slashes = 0;
        foreach (char c in value)
        {
            if (c == '\\')
            {
                slashes++;
                continue;
            }
            if (c == '"')
            {
                s.Append('\\', 2 * slashes + 1);
                s.Append(c);
            }
            else
            {
                s.Append('\\', slashes);
                s.Append(c);
            }
            slashes = 0;
        }
        return s.Append('\\', 2 * slashes).Append('"').ToString();
    }
    public static string Run(string exe, IEnumerable<string> args, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        var info = new ProcessStartInfo(
            exe, string.Join(" ", args.Select(Quote))) { UseShellExecute = false,
                                                         CreateNoWindow = true,
                                                         RedirectStandardOutput = true,
                                                         RedirectStandardError = true,
                                                         StandardOutputEncoding = Encoding.UTF8,
                                                         StandardErrorEncoding = Encoding.UTF8 };
        using (var p = Process.Start(info))
        {
            var stdout = p.StandardOutput.ReadToEndAsync();
            var stderr = p.StandardError.ReadToEndAsync();
            while (!p.WaitForExit(75))
                if (token.IsCancellationRequested)
                {
                    try
                    {
                        p.Kill();
                    }
                    catch (InvalidOperationException)
                    {
                    }
                    p.WaitForExit();
                    token.ThrowIfCancellationRequested();
                }
            token.ThrowIfCancellationRequested();
            if (p.ExitCode != 0)
                throw new InvalidOperationException(string.IsNullOrWhiteSpace(stderr.Result)
                                                        ? "音频工作进程提前退出。"
                                                        : stderr.Result.Trim());
            return stdout.Result;
        }
    }
    public static object Worker(D req, Scratch dir, CancellationToken token)
    {
        string name = Guid.NewGuid().ToString("N"), input = dir.File(name + ".json"),
               output = dir.File(name + ".result");
        File.WriteAllText(input, J.Json(req));
        Run(Application.ExecutablePath, new[] { "--worker", input, output }, token);
        var d = (D)J.Parse(File.ReadAllText(output));
        if (d.ContainsKey("error"))
            throw new InvalidOperationException(d.S("error"));
        return d["ok"];
    }
    public static void FF(CancellationToken token, params string[] args)
    {
        Run(Path.Combine(Root, "media", "ffmpeg.exe"), new[] { "-nostdin", "-v", "error", "-y" }.Concat(args),
            token);
    }
    public static D Probe(string file, CancellationToken token)
    {
        var result = (D)J.Parse(Run(
            Path.Combine(Root, "media", "ffprobe.exe"),
            new[] { "-v", "error", "-select_streams", "a:0", "-show_entries",
                    "stream=codec_name,sample_rate,channels,bits_per_raw_sample,bit_rate,duration,nb_frames",
                    "-of", "json", file },
            token));
        var streams = result.Rows("streams");
        if (streams.Length == 0)
            throw new InvalidDataException("文件没有音频流。");
        return streams[0];
    }
    public static int Format(D probe, string file)
    {
        string codec = probe.S("codec_name");
        if (codec == "aac")
            return Path.GetExtension(file).Equals(".aac", StringComparison.OrdinalIgnoreCase) ? 8 : 6;
        if (codec == "mp3")
            return 7;
        return Array.IndexOf(Codec, codec);
    }
    public static void Encode(string pcm, string dest, int rate, int ch, int format, int bitrate,
                              CancellationToken token, params string[] filters)
    {
        var args =
            new List<string> { "-f", "f32le", "-ar", rate.ToString(), "-ac", ch.ToString(), "-i", pcm };
        args.AddRange(filters);
        args.AddRange(new[] { "-c:a", Codec[format] });
        if (format == 6 || format == 7 || format == 8)
            args.AddRange(
                new[] { "-b:a",
                        Math.Max(16000, Math.Min(format == 7 ? 320000 : 512000, bitrate)).ToString() });
        args.Add(dest);
        FF(token, args.ToArray());
    }
    public static D DefaultSettings()
    {
        return J.Obj("input", "", "output", "", "inMode", 0, "outMode", 0, "inL", 0, "inR", 1, "outL", 0,
                     "outR", 1, "fade", 15, "target", "1=C", "quick", "识别 Key,移调,分路", "volume", 80);
    }
    public static D Settings()
    {
        return LoadSettings(Path.Combine(Data, "设置.json"));
    }
    internal static D LoadSettings(string path)
    {
        var settings = DefaultSettings();
        ReadSettings(path + ".bak", settings);
        ReadSettings(path, settings);
        return settings;
    }
    static void ReadSettings(string path, D settings)
    {
        D stored;
        try {
            if (!File.Exists(path)) return;
            stored = J.Parse(File.ReadAllText(path)) as D;
        } catch (ArgumentException) { return; }
          catch (InvalidOperationException) { return; }
          catch (FormatException) { return; }
          catch (OverflowException) { return; }
          catch (IOException) { return; }
          catch (UnauthorizedAccessException) { return; }
        if (stored == null) return;
        foreach (var entry in stored) {
            string key = entry.Key;
            if (key == "input" || key == "output" || key == "target" || key == "quick") {
                if (entry.Value is string) settings[key] = entry.Value;
                continue;
            }
            int maximum;
            switch (key) {
            case "volume": maximum = 100; break;
            case "fade": maximum = 5000; break;
            case "inMode": case "outMode": maximum = 2; break;
            case "inL": case "inR": case "outL": case "outR": maximum = int.MaxValue; break;
            default: settings[key] = entry.Value; continue;
            }
            decimal number;
            var culture = System.Globalization.CultureInfo.InvariantCulture;
            if (!decimal.TryParse(Convert.ToString(entry.Value,culture),System.Globalization.NumberStyles.Float,culture,out number))
                continue;
            if (number >= 0 && number <= maximum && (key == "fade" || decimal.Truncate(number) == number))
                settings[key] = number;
        }
    }
    public static void SaveSettings(D settings)
    {
        string path = Path.Combine(Data, "设置.json");
        string json = J.Json(settings);
        Write(path, json);
        Write(path + ".bak", json);
    }
    public static void Write(string path, string body)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        string tmp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            File.WriteAllText(tmp, body, new UTF8Encoding(false));
            if (File.Exists(path))
                File.Replace(tmp, path, null);
            else
                File.Move(tmp, path);
        }
        finally
        {
            if (File.Exists(tmp))
                File.Delete(tmp);
        }
    }
}
static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        if (args.Length == 3 && args[0] == "--worker")
        {
            D result;
            try
            {
                result = J.Obj("ok", Native.Call((D)J.Parse(File.ReadAllText(args[1]))));
            }
            catch (Exception ex)
            {
                result = J.Obj("error", ex.Message);
            }
            File.WriteAllText(args[2], J.Json(result));
            return 0;
        }
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        Application.ThreadException += (s, e) =>
            MessageBox.Show(e.Exception.Message, "声刻", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        try
        {
            Directory.CreateDirectory(Runtime.Data);
            Application.Run(new EditorForm(args));
            return 0;
        }
        catch (Exception ex)
        {
            MessageBox.Show(ex.ToString(), "声刻");
            return 1;
        }
    }
}
}
