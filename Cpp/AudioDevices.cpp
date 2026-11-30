#include "AudioDevices.hpp"

namespace sk {
void audioCheck(OSStatus s, const char *op) {
    if (s)
        throw std::runtime_error(std::string(op) + "（Core Audio " + std::to_string(s) + "）");
}
static AudioObjectPropertyAddress
address(AudioObjectPropertySelector sel,
        AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    return {sel, scope, kAudioObjectPropertyElementMain};
}
static std::string deviceString(AudioDeviceID id, AudioObjectPropertySelector sel) {
    auto a = address(sel);
    CFStringRef value = nullptr;
    UInt32 size = sizeof(value);
    audioCheck(AudioObjectGetPropertyData(id, &a, 0, nullptr, &size, &value), "读取声卡信息失败");
    if (!value)
        return {};
    std::vector<char> bytes(
        CFStringGetMaximumSizeForEncoding(CFStringGetLength(value), kCFStringEncodingUTF8) + 1);
    bool ok = CFStringGetCString(value, bytes.data(), bytes.size(), kCFStringEncodingUTF8);
    CFRelease(value);
    return ok ? bytes.data() : "";
}
static int channelCount(AudioDeviceID id, bool input) {
    auto a = address(kAudioDevicePropertyStreamConfiguration,
                     input ? kAudioDevicePropertyScopeInput : kAudioDevicePropertyScopeOutput);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(id, &a, 0, nullptr, &size) || size < sizeof(UInt32))
        return 0;
    std::vector<uint64_t> storage((size + 7) / 8);
    auto *list = reinterpret_cast<AudioBufferList *>(storage.data());
    if (AudioObjectGetPropertyData(id, &a, 0, nullptr, &size, list))
        return 0;
    int count = 0;
    for (UInt32 i = 0; i < list->mNumberBuffers; ++i)
        count += list->mBuffers[i].mNumberChannels;
    return count;
}
bool deviceAvailable(AudioDeviceID id) {
    UInt32 alive = 0, size = sizeof(alive);
    auto a = address(kAudioDevicePropertyDeviceIsAlive);
    return id && !AudioObjectGetPropertyData(id, &a, 0, nullptr, &size, &alive) && alive;
}
std::vector<AudioDevice> audioDevices() {
    auto a = address(kAudioHardwarePropertyDevices);
    UInt32 size = 0;
    audioCheck(AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &size),
               "读取声卡列表失败");
    std::vector<AudioDeviceID> ids(size / sizeof(AudioDeviceID));
    audioCheck(
        AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &size, ids.data()),
        "读取声卡列表失败");
    std::vector<AudioDevice> devices;
    for (auto id : ids) {
        if (!deviceAvailable(id))
            continue;
        try {
            devices.push_back({id, deviceString(id, kAudioDevicePropertyDeviceUID),
                               deviceString(id, kAudioObjectPropertyName), channelCount(id, true),
                               channelCount(id, false)});
        } catch (...) { /* A device can disappear while enumerating. */
        }
    }
    return devices;
}
AudioDeviceID defaultDevice(bool input) {
    auto a = address(input ? kAudioHardwarePropertyDefaultInputDevice
                           : kAudioHardwarePropertyDefaultOutputDevice);
    AudioDeviceID id = 0;
    UInt32 size = sizeof(id);
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &size, &id);
    return id;
}
ResolvedRoute resolveRoute(const AudioRoute &r, bool input, const std::vector<AudioDevice> &devices,
                           AudioDeviceID def) {
    auto it = std::find_if(devices.begin(), devices.end(), [&](const auto &d) {
        return r.uid.empty() ? d.id == def : d.uid == r.uid;
    });
    if (it == devices.end())
        throw std::runtime_error(input ? "录音声卡未连接，请到设置选择输入设备。"
                                       : "播放声卡未连接，请到设置选择输出设备。");
    int physical = input ? it->inputs : it->outputs;
    int ch = r.channels == 0 ? std::min(2, physical) : r.channels;
    if (physical < 1 || ch < 1 || ch > 2 || r.left < 0 || r.left >= physical ||
        (ch == 2 && (r.right < 0 || r.right >= physical || r.left == r.right)))
        throw std::runtime_error(input ? "录音输入通道无效，请重新选择。"
                                       : "播放输出通道无效，请重新选择。");
    std::vector<SInt32> map;
    if (input) {
        map.push_back(r.left);
        if (ch == 2)
            map.push_back(r.right);
    } else {
        map.assign(physical, -1);
        map[r.left] = 0;
        if (ch == 2)
            map[r.right] = 1;
    }
    return {*it, ch, std::move(map)};
}
ResolvedRoute resolveRoute(const AudioRoute &r, bool input) {
    return resolveRoute(r, input, audioDevices(), defaultDevice(input));
}
void setOutputDevice(AudioUnit unit, const ResolvedRoute &r) {
    if (!unit)
        throw std::runtime_error("播放设备不可用。");
    auto id = r.device.id;
    audioCheck(AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice,
                                    kAudioUnitScope_Global, 0, &id, sizeof(id)),
               "无法选择播放声卡");
}
void setOutputChannels(AudioUnit unit, const ResolvedRoute &r) {
    audioCheck(AudioUnitSetProperty(unit, kAudioOutputUnitProperty_ChannelMap,
                                    kAudioUnitScope_Output, 0, r.map.data(),
                                    UInt32(r.map.size() * sizeof(SInt32))),
               "无法选择播放输出通道");
}
Document matchRecordingChannels(const Document &d, int channels) {
    if (channels < 1 || channels > 2)
        throw std::runtime_error("录音声道数无效。");
    if (d.channels == channels)
        return d;
    auto in = d.samples({0, d.frames()});
    std::vector<float> out(size_t(d.frames()) * channels);
    for (Frame f = 0; f < d.frames(); ++f) {
        if (channels == 1)
            out[f] = (in[f * 2] + in[f * 2 + 1]) * .5f;
        else
            out[f * 2] = out[f * 2 + 1] = in[f];
    }
    return Document::from(d.rate, channels, std::move(out));
}
InputRecorder::InputRecorder(const std::filesystem::path &path, double rate, const ResolvedRoute &r)
    : rate_(rate), channels_(r.channels), device_(r.device.id) {
    try {
        AudioStreamBasicDescription format{};
        format.mSampleRate = rate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
        format.mBytesPerPacket = format.mBytesPerFrame = channels_ * sizeof(float);
        format.mFramesPerPacket = 1;
        format.mChannelsPerFrame = channels_;
        format.mBitsPerChannel = 32;
        auto name = path.string();
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(
            nullptr, reinterpret_cast<const UInt8 *>(name.data()), name.size(), false);
        auto status =
            ExtAudioFileCreateWithURL(url, kAudioFileWAVEType, &format, nullptr, 0, &file_);
        CFRelease(url);
        audioCheck(status, "无法创建录音文件");
        audioCheck(ExtAudioFileSetProperty(file_, kExtAudioFileProperty_ClientDataFormat,
                                           sizeof(format), &format),
                   "无法设置录音文件格式");
        audioCheck(ExtAudioFileWriteAsync(file_, 0, nullptr), "无法准备录音写入");
        audioCheck(AudioQueueNewInput(&format, receive, this, nullptr, nullptr, 0, &queue_),
                   "无法创建录音输入");
        uid_ = CFStringCreateWithCString(nullptr, r.device.uid.c_str(), kCFStringEncodingUTF8);
        audioCheck(
            AudioQueueSetProperty(queue_, kAudioQueueProperty_CurrentDevice, &uid_, sizeof(uid_)),
            "无法选择录音声卡");
        std::vector<AudioQueueChannelAssignment> assignments;
        for (auto ch : r.map)
            assignments.push_back({uid_, UInt32(ch + 1)});
        audioCheck(AudioQueueSetProperty(
                       queue_, kAudioQueueProperty_ChannelAssignments, assignments.data(),
                       UInt32(assignments.size() * sizeof(AudioQueueChannelAssignment))),
                   "无法选择录音输入通道");
        for (int i = 0; i < 3; ++i) {
            AudioQueueBufferRef buffer = nullptr;
            audioCheck(AudioQueueAllocateBuffer(queue_, 1024 * format.mBytesPerFrame, &buffer),
                       "无法分配录音缓冲");
            audioCheck(AudioQueueEnqueueBuffer(queue_, buffer, 0, nullptr), "无法准备录音缓冲");
        }
    } catch (...) {
        close();
        throw;
    }
}
void InputRecorder::receive(void *context, AudioQueueRef q, AudioQueueBufferRef buffer,
                            const AudioTimeStamp *, UInt32, const AudioStreamPacketDescription *) {
    auto &self = *static_cast<InputRecorder *>(context);
    UInt32 n = buffer->mAudioDataByteSize / (self.channels_ * sizeof(float));
    if (n && !self.error_) {
        AudioBufferList list{
            1, {{UInt32(self.channels_), buffer->mAudioDataByteSize, buffer->mAudioData}}};
        auto s = ExtAudioFileWriteAsync(self.file_, n, &list);
        if (s)
            self.error_ = s;
        else
            self.frames_.fetch_add(n);
        auto *v = static_cast<float *>(buffer->mAudioData);
        for (int c = 0; c < self.channels_; ++c) {
            float peak = 0;
            for (UInt32 f = 0; f < n; ++f)
                peak = std::max(peak, std::abs(v[f * self.channels_ + c]));
            float old = self.peaks_[c].load();
            while (peak > old && !self.peaks_[c].compare_exchange_weak(old, peak)) {
            }
        }
    }
    if (!self.stopping_ && !self.error_) {
        auto s = AudioQueueEnqueueBuffer(q, buffer, 0, nullptr);
        if (s)
            self.error_ = s;
    }
}
void InputRecorder::start() {
    audioCheck(AudioQueueStart(queue_, nullptr), "无法开始录音，请检查麦克风权限");
}
void InputRecorder::close() noexcept {
    stopping_ = true;
    if (queue_) {
        // Synchronous stop invokes pending input callbacks before disposal. Keep file alive.
        auto s = AudioQueueStop(queue_, true);
        if (s && !error_)
            error_ = s;
        AudioQueueDispose(queue_, true);
        queue_ = nullptr;
    }
    if (file_) {
        auto s = ExtAudioFileDispose(file_); // Flush all asynchronous writes.
        if (s && !error_)
            error_ = s;
        file_ = nullptr;
    }
    if (uid_) {
        CFRelease(uid_);
        uid_ = nullptr;
    }
}
void InputRecorder::finish() {
    close();
    audioCheck(error_, "录音中断，已录制部分保留在临时文件");
}
InputRecorder::~InputRecorder() {
    close();
}
} // namespace sk
