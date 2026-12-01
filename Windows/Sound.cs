using System;
using System.IO;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using NAudio.CoreAudioApi;
using NAudio.Wave;
using NAudio.Wave.SampleProviders;
using D = System.Collections.Generic.Dictionary<string, object>;

namespace Shengke
{
sealed class SourceSamples : ISampleProvider
{
    public WaveFormat WaveFormat { get; private set; }
    public long Position;
    readonly long first, last;
    readonly bool loop, boundaryFade;
    readonly FileStream raw;
    public float Left, Right;
    public readonly float[] TrackPeaks = new float[3];
    readonly bool branch;
    readonly object meterLock = new object();
    IntPtr meter;
    readonly double[] loudness = new double[4];
    public double[] Loudness { get { lock(meterLock) return (double[])loudness.Clone(); } }
    public void ResetLoudness() { lock(meterLock) { Native.sk_meter_reset(meter); Array.Clear(loudness,0,4); } }
    float[] block = new float[0];
    public SourceSamples(int rate, int channels, long start, long end, bool repeat, string path, bool fade, bool branchMix = false)
    {
        WaveFormat = WaveFormat.CreateIeeeFloatWaveFormat(rate, channels);
        first = start;
        Position = start;
        last = end;
        loop = repeat;
        boundaryFade = fade;
        branch = branchMix;
        if (path != null)
            raw = File.OpenRead(path);
        meter = Native.sk_meter_new(rate,channels);
    }
    public void Close()
    {
        lock(meterLock) { Native.sk_meter_free(meter); meter=IntPtr.Zero; }
        if (raw != null)
            raw.Close();
    }
    public int Read(float[] buffer, int offset, int count)
    {
        int ch = WaveFormat.Channels, done = 0;
        float l = 0, r = 0;
        while (done + ch <= count)
        {
            if (Position >= last)
            {
                if (!loop || first >= last)
                    break;
                Position = first;
            }
            int frames = (int)Math.Min(Math.Min(512, (count - done) / ch), last - Position), n = frames * ch;
            if (block.Length < n)
                block = new float[n];
            if (raw != null)
            {
                var bytes = new byte[n * 4];
                raw.Position = Position * ch * 4;
                int read = 0;
                while (read < bytes.Length)
                {
                    int k = raw.Read(bytes, read, bytes.Length - read);
                    if (k <= 0)
                        throw new EndOfStreamException();
                    read += k;
                }
                Buffer.BlockCopy(bytes, 0, block, 0, bytes.Length);
            }
            else if ((branch ? Native.sk_branch_stream(Position, frames, block, TrackPeaks) : Native.sk_stream(Position, frames, block)) != frames)
                throw new InvalidOperationException("音频试听渲染失败。");
            for (int i = 0; i < frames; i++)
            {
                float g = boundaryFade
                              ? (float)Math.Min(1, (last - Position - i) / (WaveFormat.SampleRate * .1))
                              : 1;
                for (int c = 0; c < ch; c++)
                    buffer[offset + done + i * ch + c] = (block[i * ch + c] *= g);
                l = Math.Max(l, Math.Abs(block[i * ch]));
                r = Math.Max(r, Math.Abs(block[i * ch + ch - 1]));
            }
            lock(meterLock) Native.sk_meter_feed(meter,block,frames,loudness);
            Position += frames;
            done += n;
        }
        Left = l;
        Right = r;
        return done;
    }
}
sealed class ToneSource : ISampleProvider
{
    public WaveFormat WaveFormat { get; private set; }
    public volatile int Note;
    double phase, level;
    public ToneSource(int rate, int note)
    {
        WaveFormat = WaveFormat.CreateIeeeFloatWaveFormat(rate, 1);
        Note = note;
    }
    public int Read(float[] b, int at, int count)
    {
        for (int i = 0; i < count; i++)
        {
            int n = Note;
            level = n < 0 ? Math.Max(0, level - 1.0 / (.012 * WaveFormat.SampleRate))
                          : Math.Min(1, level + 1.0 / (.005 * WaveFormat.SampleRate));
            if (n < 0 && level == 0)
                return i;
            if (n >= 0)
                step = 2 * Math.PI * 440 * Math.Pow(2, (n - 69) / 12.0) / WaveFormat.SampleRate;
            b[at + i] = (float)(Math.Sin(phase) * .18 * level);
            phase = (phase + step) % (2 * Math.PI);
        }
        return count;
    }
    double step;
}
sealed class Route : ISampleProvider
{
    readonly ISampleProvider input;
    readonly int left, right;
    readonly bool stereo;
    readonly Func<float> gain;
    float[] temp = new float[0];
    public WaveFormat WaveFormat { get; private set; }
    public Route(ISampleProvider source, WaveFormat device, D settings, Func<float> volume)
    {
        input = source.WaveFormat.SampleRate == device.SampleRate
                    ? source
                    : new WdlResamplingSampleProvider(source, device.SampleRate);
        WaveFormat = WaveFormat.CreateIeeeFloatWaveFormat(device.SampleRate, device.Channels);
        gain = volume;
        stereo = settings.I("outMode") == 2 || (settings.I("outMode") == 0 && device.Channels >= 2);
        left = settings.I("outL");
        right = settings.I("outR");
        Validate(device.Channels, left, right, stereo);
    }
    public static void Validate(int channels, int left, int right, bool stereo)
    {
        if (left < 0 || left >= channels || (stereo && (right < 0 || right >= channels || left == right)))
            throw new InvalidOperationException("所选硬件通道不可用，请检查音频设备设置。");
    }
    public int Read(float[] b, int at, int count)
    {
        int channels = WaveFormat.Channels, sourceCh = input.WaveFormat.Channels,
            samples = count / channels * sourceCh;
        if (temp.Length < samples)
            temp = new float[samples];
        int frames = input.Read(temp, 0, samples) / sourceCh;
        Array.Clear(b, at, frames * channels);
        float g = gain();
        for (int n = 0; n < frames; n++)
        {
            float a = temp[n * sourceCh], z = temp[n * sourceCh + sourceCh - 1];
            b[at + n * channels + left] = (stereo ? a : (a + z) * .5f) * g;
            if (stereo)
                b[at + n * channels + right] = z * g;
        }
        return frames * channels;
    }
}
sealed class Output : IDisposable
{
    WasapiOut output;
    MMDevice device;
    public string DeviceID
    {
        get {
            return device.ID;
        }
    }
    public Output(ISampleProvider source, D settings, Func<float> volume, Action<Exception> stopped)
    {
        try
        {
            device = Device(DataFlow.Render, settings.S("output"));
            output = new WasapiOut(device, AudioClientShareMode.Shared, true, 80);
            output.Init(new Route(source, device.AudioClient.MixFormat, settings, volume).ToWaveProvider());
            output.PlaybackStopped += (s, e) => stopped(e.Exception);
            output.Play();
        }
        catch
        {
            Dispose();
            throw;
        }
    }
    public static MMDevice Device(DataFlow flow, string id)
    {
        using (var enumerator = new MMDeviceEnumerator())
        {
            var device = id.Length == 0 ? enumerator.GetDefaultAudioEndpoint(flow, Role.Multimedia)
                                        : enumerator.GetDevice(id);
            if (device.State != DeviceState.Active)
            {
                device.Dispose();
                throw new InvalidOperationException("声卡已断开，请重新选择。");
            }
            return device;
        }
    }
    public bool IsPaused
    {
        get {
            return output != null && output.PlaybackState == PlaybackState.Paused;
        }
    }
    public void Pause()
    {
        if (output.PlaybackState == PlaybackState.Paused)
            output.Play();
        else
            output.Pause();
    }
    public void Dispose()
    {
        if (output != null)
        {
            output.Stop();
            output.Dispose();
            output = null;
        }
        if (device != null)
        {
            device.Dispose();
            device = null;
        }
    }
}
sealed class Recording : IDisposable
{
    WasapiCapture capture;
    WaveFileWriter writer;
    MMDevice device;
    public readonly string Path;
    public readonly int Channels;
    public string DeviceID
    {
        get {
            return device.ID;
        }
    }
    public Recording(string path, D settings, Action<Exception> done)
    {
        Path = path;
        try
        {
            device = Output.Device(DataFlow.Capture, settings.S("input"));
            capture = new WasapiCapture(device, true, 50);
            Channels = capture.WaveFormat.Channels;
            bool stereo = settings.I("inMode") == 2 || (settings.I("inMode") == 0 && Channels >= 2);
            Route.Validate(Channels, settings.I("inL"), settings.I("inR"), stereo);
            writer = new WaveFileWriter(path, capture.WaveFormat);
            capture.DataAvailable += (s, e) =>
            {
                lock (this)
                {
                    if (writer != null)
                        writer.Write(e.Buffer, 0, e.BytesRecorded);
                }
            };
            capture.RecordingStopped += (s, e) =>
            {
                lock (this)
                {
                    if (writer != null)
                    {
                        writer.Dispose();
                        writer = null;
                    }
                }
                done(e.Exception);
            };
            capture.StartRecording();
        }
        catch
        {
            Dispose();
            throw;
        }
    }
    public void Stop()
    {
        capture.StopRecording();
    }
    public void Dispose()
    {
        if (capture != null)
        {
            capture.Dispose();
            capture = null;
        }
        lock (this)
        {
            if (writer != null)
            {
                writer.Dispose();
                writer = null;
            }
        }
        if (device != null)
        {
            device.Dispose();
            device = null;
        }
    }
}
}
