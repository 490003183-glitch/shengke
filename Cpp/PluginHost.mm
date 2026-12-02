#include "PluginHost.hpp"
#include "BranchJSON.hpp"
#include "PluginEditorLink.hpp"
#import <AppKit/AppKit.h>
#import <AudioToolbox/AUCocoaUIView.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudioKit/AUGenericView.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#define INIT_CLASS_IID
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"

namespace sk {
namespace {
std::string encodeState(NSData *data) {
    if (!data || data.length > 64 * 1024 * 1024)
        throw std::runtime_error("插件状态无效或过大。");
    return branchText([data base64EncodedStringWithOptions:0]);
}
NSData *decodeState(const std::string &state) {
    NSData *data = [[NSData alloc] initWithBase64EncodedString:branchString(state) options:0];
    if (!data || data.length > 64 * 1024 * 1024)
        throw std::runtime_error("插件预制状态已损坏。");
    return data;
}
class NativeProcessor : public HostedProcessor {
  public:
    virtual NSView *openEditor(NSWindow *) = 0;
    virtual void closeEditor() {}
    virtual void flushEditor() {}
    virtual void setEditorValue(uint32_t id,double value) = 0;
    virtual void readEditorValues(std::vector<EffectParameter> &) = 0;
};
void auOK(OSStatus s, const char *what) {
    if (s)
        throw std::runtime_error(std::string(what) + " (" + std::to_string(s) + ")");
}
OSType code(NSString *s) {
    if (s.length != 4)
        throw std::runtime_error("AU 标识无效。");
    const char *p = [s cStringUsingEncoding:NSMacOSRomanStringEncoding];
    return uint32_t((uint8_t)p[0]) << 24 | uint32_t((uint8_t)p[1]) << 16 |
           uint32_t((uint8_t)p[2]) << 8 | (uint8_t)p[3];
}
class AUProcessor final : public NativeProcessor {
    AudioUnit unit = nullptr;
    int channels;
    double rate;
    const float *current = nullptr;
    bool firstProcess = true;
    static OSStatus pull(void *ctx, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32,
                         UInt32 n, AudioBufferList *list) {
        auto &self = *static_cast<AUProcessor *>(ctx);
        for (UInt32 c = 0; c < list->mNumberBuffers; ++c) {
            auto *out = static_cast<float *>(list->mBuffers[c].mData);
            if (!out)
                return kAudioUnitErr_InvalidPropertyValue;
            for (UInt32 f = 0; f < n; ++f)
                out[f] = self.current[f * self.channels + std::min<int>(c, self.channels - 1)];
            list->mBuffers[c].mDataByteSize = n * sizeof(float);
        }
        return noErr;
    }

  public:
    AUProcessor(const HostedEffect &e, double sr, int ch) : channels(ch), rate(sr) {
        NSArray *parts = [branchString(e.identifier) componentsSeparatedByString:@"/"];
        if (parts.count != 3)
            throw std::runtime_error("AU 标识无效。");
        AudioComponentDescription d{code(parts[0]), code(parts[1]), code(parts[2]), 0, 0};
        if (d.componentType != kAudioUnitType_Effect &&
            d.componentType != kAudioUnitType_MusicEffect)
            throw std::runtime_error("这里只能插入音频效果器。");
        auto component = AudioComponentFindNext(nullptr, &d);
        if (!component)
            throw std::runtime_error("找不到该 Audio Unit。");
        auOK(AudioComponentInstanceNew(component, &unit), "AU 加载失败");
        try {
            AudioStreamBasicDescription f{};
            f.mSampleRate = sr;
            f.mFormatID = kAudioFormatLinearPCM;
            f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
            f.mBytesPerPacket = f.mBytesPerFrame = 4;
            f.mFramesPerPacket = 1;
            f.mChannelsPerFrame = ch;
            f.mBitsPerChannel = 32;
            auOK(AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input,
                                      0, &f, sizeof f),
                 "AU 输入声道不支持");
            auOK(AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output,
                                      0, &f, sizeof f),
                 "AU 输出声道不支持");
            UInt32 block = 128, offline = 1;
            auOK(AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice,
                                      kAudioUnitScope_Global, 0, &block, sizeof block),
                 "AU 缓冲设置失败");
            AudioUnitSetProperty(unit, kAudioUnitProperty_OfflineRender, kAudioUnitScope_Global, 0,
                                 &offline, sizeof offline);
            AURenderCallbackStruct callback{pull, this};
            auOK(AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback,
                                      kAudioUnitScope_Input, 0, &callback, sizeof callback),
                 "AU 输入连接失败");
            auOK(AudioUnitInitialize(unit), "AU 初始化失败");
            if (!e.state.empty()) {
                id plist = [NSPropertyListSerialization propertyListWithData:decodeState(e.state)
                                                                     options:NSPropertyListImmutable
                                                                      format:nil
                                                                       error:nil];
                if (![plist isKindOfClass:NSDictionary.class])
                    throw std::runtime_error("AU 预制状态损坏。");
                CFPropertyListRef value = (__bridge CFPropertyListRef)plist;
                auOK(AudioUnitSetProperty(unit, kAudioUnitProperty_ClassInfo,
                                          kAudioUnitScope_Global, 0, &value, sizeof(value)),
                     "AU 状态恢复失败");
            }
            for (auto &p : e.parameters) {
                double v = std::clamp(p.curve.at(0), p.minimum, p.maximum);
                if (p.discrete)
                    v = std::round(v);
                auOK(AudioUnitSetParameter(unit, p.id, kAudioUnitScope_Global, 0, float(v), 0),
                     "AU 初始参数设置失败");
            }
        } catch (...) {
            AudioComponentInstanceDispose(unit);
            unit = nullptr;
            throw;
        }
    }
    ~AUProcessor() {
        if (unit) {
            AudioUnitUninitialize(unit);
            AudioComponentInstanceDispose(unit);
        }
    }
    int latency() const override {
        Float64 seconds = 0;
        UInt32 n = sizeof seconds;
        AudioUnitGetProperty(unit, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &seconds,
                             &n);
        return int(std::llround(seconds * rate));
    }
    void saveState(HostedEffect &e) override {
        CFPropertyListRef value = nullptr;
        UInt32 bytes = sizeof(value);
        auOK(AudioUnitGetProperty(unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0,
                                  &value, &bytes),
             "AU 状态读取失败");
        id plist = CFBridgingRelease(value);
        e.state = encodeState([NSPropertyListSerialization
            dataWithPropertyList:plist
                          format:NSPropertyListBinaryFormat_v1_0
                         options:0
                           error:nil]);
    }
    NSView *openEditor(NSWindow *) override {
        UInt32 bytes = 0;
        Boolean writable = false;
        NSView *view = nil;
        if (!AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0,
                                      &bytes, &writable) &&
            bytes >= sizeof(AudioUnitCocoaViewInfo)) {
            std::vector<char> data(bytes);
            auOK(AudioUnitGetProperty(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0,
                                      data.data(), &bytes),
                 "AU 界面读取失败");
            auto *info = reinterpret_cast<AudioUnitCocoaViewInfo *>(data.data());
            NSBundle *bundle =
                [NSBundle bundleWithURL:(__bridge NSURL *)info->mCocoaAUViewBundleLocation];
            [bundle load];
            unsigned count =
                (bytes - offsetof(AudioUnitCocoaViewInfo, mCocoaAUViewClass)) / sizeof(CFStringRef);
            for (unsigned i = 0; i < count; ++i) {
                Class cls = [bundle classNamed:(__bridge NSString *)info->mCocoaAUViewClass[i]];
                id factory = [[cls alloc] init];
                if (!view && [factory respondsToSelector:@selector(uiViewForAudioUnit:withSize:)])
                    view = [(id<AUCocoaUIBase>)factory uiViewForAudioUnit:unit
                                                                 withSize:NSMakeSize(900, 550)];
                if (info->mCocoaAUViewClass[i])
                    CFRelease(info->mCocoaAUViewClass[i]);
            }
            if (info->mCocoaAUViewBundleLocation)
                CFRelease(info->mCocoaAUViewBundleLocation);
        }
        return view ?: [[AUGenericView alloc] initWithAudioUnit:unit];
    }
    std::vector<EffectParameter> parameters() override {
        UInt32 bytes = 0;
        Boolean writable = false;
        auOK(AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_ParameterList,
                                      kAudioUnitScope_Global, 0, &bytes, &writable),
             "AU 参数读取失败");
        std::vector<AudioUnitParameterID> ids(bytes / sizeof(AudioUnitParameterID));
        if (bytes)
            auOK(AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterList,
                                      kAudioUnitScope_Global, 0, ids.data(), &bytes),
                 "AU 参数读取失败");
        std::vector<EffectParameter> result;
        for (auto id : ids) {
            AudioUnitParameterInfo info{};
            bytes = sizeof info;
            if (AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global,
                                     id, &info, &bytes))
                continue;
            if (!(info.flags & kAudioUnitParameterFlag_IsWritable))
                continue;
            EffectParameter p;
            p.id = id;
            p.minimum = info.minValue;
            p.maximum = info.maxValue;
            p.name = (info.flags & kAudioUnitParameterFlag_HasCFNameString) && info.cfNameString
                         ? branchText((__bridge NSString *)info.cfNameString)
                         : std::string(info.name);
            if (info.flags & kAudioUnitParameterFlag_CFNameRelease)
                if (info.cfNameString)
                    CFRelease(info.cfNameString);
            p.discrete = info.unit == kAudioUnitParameterUnit_Indexed ||
                         info.unit == kAudioUnitParameterUnit_Boolean;
            p.automatable = !(info.flags & kAudioUnitParameterFlag_NonRealTime);
            if (info.unit == kAudioUnitParameterUnit_Decibels)
                p.unit = "dB";
            else if (info.unit == kAudioUnitParameterUnit_Hertz)
                p.unit = "Hz";
            else if (info.unit == kAudioUnitParameterUnit_Percent)
                p.unit = "%";
            else if (info.unit == kAudioUnitParameterUnit_Milliseconds)
                p.unit = "ms";
            else if (info.unit == kAudioUnitParameterUnit_Seconds)
                p.unit = "s";
            AudioUnitParameterValue v = info.defaultValue;
            AudioUnitGetParameter(unit, id, kAudioUnitScope_Global, 0, &v);
            p.curve.value = v;
            if (std::isfinite(p.minimum) && std::isfinite(p.maximum) && p.maximum > p.minimum)
                result.push_back(p);
        }
        return result;
    }
    void setEditorValue(uint32_t id,double value) override {
        auOK(AudioUnitSetParameter(unit,id,kAudioUnitScope_Global,0,float(value),0),"AU 参数设置失败");
    }
    void parameterChanged(const EffectParameter &p) override { setEditorValue(p.id,p.curve.value); }
    void readEditorValues(std::vector<EffectParameter> &params) override {
        for (auto &p : params) {
            AudioUnitParameterValue value;
            if (AudioUnitGetParameter(unit,p.id,kAudioUnitScope_Global,0,&value)==noErr)
                p.curve.value=value;
        }
    }
    void process(const float *input, float *output, int frames, int64_t position,
                 const std::vector<EffectParameter> &params) override {
        // Fixed 16-sample automation quantum also supports AUs that reject ramp events.
        int quantum = std::any_of(params.begin(), params.end(), [](const auto &p) { return !p.curve.points.empty(); }) ? 16 : 128;
        for (int offset = 0; offset < frames; offset += quantum) {
            int n = std::min(quantum, frames - offset);
            current = input + offset * channels;
            for (auto &p : params)
                if ((firstProcess && offset == 0) || !p.curve.points.empty()) {
                    double v = std::clamp(p.curve.at(position + offset), p.minimum, p.maximum);
                    if (p.discrete)
                        v = std::round(v);
                    auOK(AudioUnitSetParameter(unit, p.id, kAudioUnitScope_Global, 0, float(v), 0),
                         "AU 参数设置失败");
                }
            struct {
                UInt32 count;
                AudioBuffer buffers[2];
            } raw{};
            raw.count = channels;
            float data[2][128]{};
            for (int c = 0; c < channels; ++c)
                raw.buffers[c] = {1, UInt32(n * 4), data[c]};
            AudioTimeStamp ts{};
            ts.mFlags = kAudioTimeStampSampleTimeValid;
            ts.mSampleTime = position + offset;
            AudioUnitRenderActionFlags flags = 0;
            auOK(
                AudioUnitRender(unit, &flags, &ts, 0, n, reinterpret_cast<AudioBufferList *>(&raw)),
                "AU 音频处理失败");
            for (int f = 0; f < n; ++f)
                for (int c = 0; c < channels; ++c)
                    output[(offset + f) * channels + c] = data[c][f];
        }
        firstProcess = false;
    }
};
using namespace Steinberg;
using namespace Steinberg::Vst;
bool iidEqual(const TUID a, const FUID &b) {
    return FUnknownPrivate::iidEqual(a, b);
}
#define STACK_REFS                                                                                 \
    uint32 PLUGIN_API addRef() override {                                                          \
        return 1;                                                                                  \
    }                                                                                              \
    uint32 PLUGIN_API release() override {                                                         \
        return 1;                                                                                  \
    }
struct ParamQueue : IParamValueQueue {
    ParamID id = 0;
    std::vector<std::pair<int32, ParamValue>> points;
    STACK_REFS
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IParamValueQueue::iid) || iidEqual(i, FUnknown::iid))
            *o = static_cast<IParamValueQueue *>(this);
        return *o ? kResultOk : kNoInterface;
    }
    ParamID PLUGIN_API getParameterId() override {
        return id;
    }
    int32 PLUGIN_API getPointCount() override {
        return int32(points.size());
    }
    tresult PLUGIN_API getPoint(int32 i, int32 &s, ParamValue &v) override {
        if (i < 0 || i >= int(points.size()))
            return kInvalidArgument;
        s = points[i].first;
        v = points[i].second;
        return kResultOk;
    }
    tresult PLUGIN_API addPoint(int32 s, ParamValue v, int32 &i) override {
        i = int32(points.size());
        points.push_back({s, v});
        return kResultOk;
    }
};
struct ParamChanges : IParameterChanges {
    std::vector<std::unique_ptr<ParamQueue>> queues;
    STACK_REFS
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IParameterChanges::iid) || iidEqual(i, FUnknown::iid))
            *o = static_cast<IParameterChanges *>(this);
        return *o ? kResultOk : kNoInterface;
    }
    int32 PLUGIN_API getParameterCount() override {
        return int32(queues.size());
    }
    IParamValueQueue *PLUGIN_API getParameterData(int32 i) override {
        return i >= 0 && i < int(queues.size()) ? queues[i].get() : nullptr;
    }
    IParamValueQueue *PLUGIN_API addParameterData(const ParamID &id, int32 &index) override {
        for (size_t i = 0; i < queues.size(); ++i)
            if (queues[i]->id == id) {
                index = int32(i);
                return queues[i].get();
            }
        auto q = std::make_unique<ParamQueue>();
        q->id = id;
        index = int32(queues.size());
        queues.push_back(std::move(q));
        return queues.back().get();
    }
};
struct EmptyEvents : IEventList {
    STACK_REFS
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IEventList::iid) || iidEqual(i, FUnknown::iid))
            *o = static_cast<IEventList *>(this);
        return *o ? kResultOk : kNoInterface;
    }
    int32 PLUGIN_API getEventCount() override {
        return 0;
    }
    tresult PLUGIN_API getEvent(int32, Event &) override {
        return kResultFalse;
    }
    tresult PLUGIN_API addEvent(Event &) override {
        return kResultOk;
    }
};
struct MemoryStream : IBStream {
    std::vector<char> data;
    int64 at = 0;
    STACK_REFS
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IBStream::iid) || iidEqual(i, FUnknown::iid))
            *o = static_cast<IBStream *>(this);
        return *o ? kResultOk : kNoInterface;
    }
    tresult PLUGIN_API read(void *b, int32 n, int32 *done) override {
        n = std::max<int32>(0, std::min<int64>(n, int64(data.size()) - at));
        if (n)
            std::memcpy(b, data.data() + at, n);
        at += n;
        if (done)
            *done = n;
        return kResultOk;
    }
    tresult PLUGIN_API write(void *b, int32 n, int32 *done) override {
        if (n < 0 || at + n > 64 * 1024 * 1024)
            return kInvalidArgument;
        if (at + n > int64(data.size()))
            data.resize(at + n);
        std::memcpy(data.data() + at, b, n);
        at += n;
        if (done)
            *done = n;
        return kResultOk;
    }
    tresult PLUGIN_API seek(int64 p, int32 mode, int64 *result) override {
        int64 next = mode == kIBSeekSet ? p : mode == kIBSeekCur ? at + p : int64(data.size()) + p;
        if (next < 0 || next > 64 * 1024 * 1024)
            return kInvalidArgument;
        at = next;
        if (result)
            *result = at;
        return kResultOk;
    }
    tresult PLUGIN_API tell(int64 *p) override {
        if (p)
            *p = at;
        return kResultOk;
    }
};
// Host messages are retained by plug-ins; unlike per-process queues these are reference counted.
struct Attributes : IAttributeList {
    uint32 refs = 1;
    std::map<std::string, int64> integers;
    std::map<std::string, double> floats;
    std::map<std::string, std::u16string> strings;
    std::map<std::string, std::vector<char>> binary;
    uint32 PLUGIN_API addRef() override {
        return ++refs;
    }
    uint32 PLUGIN_API release() override {
        auto n = --refs;
        if (!n)
            delete this;
        return n;
    }
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IAttributeList::iid) || iidEqual(i, FUnknown::iid)) {
            *o = static_cast<IAttributeList *>(this);
            addRef();
        }
        return *o ? kResultOk : kNoInterface;
    }
    tresult PLUGIN_API setInt(AttrID i, int64 v) override {
        integers[i] = v;
        return kResultOk;
    }
    tresult PLUGIN_API getInt(AttrID i, int64 &v) override {
        auto it = integers.find(i);
        if (it == integers.end())
            return kResultFalse;
        v = it->second;
        return kResultOk;
    }
    tresult PLUGIN_API setFloat(AttrID i, double v) override {
        floats[i] = v;
        return kResultOk;
    }
    tresult PLUGIN_API getFloat(AttrID i, double &v) override {
        auto it = floats.find(i);
        if (it == floats.end())
            return kResultFalse;
        v = it->second;
        return kResultOk;
    }
    tresult PLUGIN_API setString(AttrID i, const TChar *v) override {
        strings[i] = reinterpret_cast<const char16_t *>(v);
        return kResultOk;
    }
    tresult PLUGIN_API getString(AttrID i, TChar *v, uint32 bytes) override {
        auto it = strings.find(i);
        if (it == strings.end() || bytes < 2)
            return kResultFalse;
        size_t n = std::min<size_t>(it->second.size(), bytes / 2 - 1);
        std::memcpy(v, it->second.data(), n * 2);
        v[n] = 0;
        return kResultOk;
    }
    tresult PLUGIN_API setBinary(AttrID i, const void *v, uint32 n) override {
        binary[i] =
            std::vector<char>(static_cast<const char *>(v), static_cast<const char *>(v) + n);
        return kResultOk;
    }
    tresult PLUGIN_API getBinary(AttrID i, const void *&v, uint32 &n) override {
        auto it = binary.find(i);
        if (it == binary.end())
            return kResultFalse;
        v = it->second.data();
        n = uint32(it->second.size());
        return kResultOk;
    }
};
struct Message : IMessage {
    uint32 refs = 1;
    std::string id;
    Attributes *attrs = new Attributes;
    ~Message() {
        attrs->release();
    }
    uint32 PLUGIN_API addRef() override {
        return ++refs;
    }
    uint32 PLUGIN_API release() override {
        auto n = --refs;
        if (!n)
            delete this;
        return n;
    }
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IMessage::iid) || iidEqual(i, FUnknown::iid)) {
            *o = static_cast<IMessage *>(this);
            addRef();
        }
        return *o ? kResultOk : kNoInterface;
    }
    FIDString PLUGIN_API getMessageID() override {
        return id.c_str();
    }
    void PLUGIN_API setMessageID(FIDString s) override {
        id = s ? s : "";
    }
    IAttributeList *PLUGIN_API getAttributes() override {
        return attrs;
    }
};
struct Host : IHostApplication, IComponentHandler {
    std::function<void(ParamID, ParamValue)> edited;
    STACK_REFS
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IHostApplication::iid) || iidEqual(i, FUnknown::iid))
            *o = static_cast<IHostApplication *>(this);
        else if (iidEqual(i, IComponentHandler::iid))
            *o = static_cast<IComponentHandler *>(this);
        return *o ? kResultOk : kNoInterface;
    }
    tresult PLUGIN_API getName(String128 name) override {
        const char *s = "Shengke";
        int n = 0;
        for (; s[n]; ++n)
            name[n] = s[n];
        name[n] = 0;
        return kResultOk;
    }
    tresult PLUGIN_API createInstance(TUID cid, TUID iid, void **o) override {
        *o = nullptr;
        if (iidEqual(cid, IMessage::iid)) {
            auto p = new Message;
            auto r = p->queryInterface(iid, o);
            p->release();
            return r;
        }
        if (iidEqual(cid, IAttributeList::iid)) {
            auto p = new Attributes;
            auto r = p->queryInterface(iid, o);
            p->release();
            return r;
        }
        return kNoInterface;
    }
    tresult PLUGIN_API beginEdit(ParamID) override {
        return kResultOk;
    }
    tresult PLUGIN_API performEdit(ParamID id, ParamValue value) override {
        if (edited)
            edited(id, value);
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID) override {
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32) override {
        return kResultOk;
    }
};
struct VSTModule {
    CFBundleRef bundle = nullptr;
    IPluginFactory *factory = nullptr;
    bool entered = false;
    explicit VSTModule(const std::string &path) {
        NSURL *url = [NSURL fileURLWithPath:branchString(path)];
        bundle = CFBundleCreate(nullptr, (__bridge CFURLRef)url);
        if (!bundle || !CFBundleLoadExecutable(bundle)) {
            if (bundle)
                CFRelease(bundle);
            bundle = nullptr;
            throw std::runtime_error("VST3 无法加载，可能与当前处理器架构不兼容。");
        }
        using Entry = bool (*)(CFBundleRef);
        auto entry = reinterpret_cast<Entry>(
            CFBundleGetFunctionPointerForName(bundle, CFSTR("bundleEntry")));
        entered = !entry || entry(bundle);
        using Get = IPluginFactory *(*)();
        auto get = reinterpret_cast<Get>(
            CFBundleGetFunctionPointerForName(bundle, CFSTR("GetPluginFactory")));
        if (entered && get)
            factory = get();
        if (!factory) {
            CFRelease(bundle);
            bundle = nullptr;
            throw std::runtime_error("VST3 没有可用插件工厂。");
        }
    }
    ~VSTModule() {
        if (factory)
            factory->release();
        if (bundle) {
            // Cocoa views/timers can leave autoreleased objects until the worker's final pool
            // drains. Unloading their code here makes objc_release jump into unmapped memory.
            // This isolated worker exits after its one job; keep the module mapped until exit.
            CFRelease(bundle);
        }
    }
    std::vector<HostedEffect> effects(const HostedEffect &base) {
        std::vector<HostedEffect> result;
        for (int32 i = 0; i < factory->countClasses(); ++i) {
            PClassInfo c{};
            if (factory->getClassInfo(i, &c) != kResultOk ||
                std::strcmp(c.category, kVstAudioEffectClass))
                continue;
            HostedEffect e = base;
            e.name = c.name;
            FUID uid(c.cid);
            char text[33]{};
            uid.toString(text);
            e.identifier = text;
            result.push_back(e);
        }
        return result;
    }
};
void vstOK(tresult r, const char *what) {
    if (r != kResultOk)
        throw std::runtime_error(std::string(what) + " (" + std::to_string(r) + ")");
}
std::string utf16(const TChar *s) {
    return branchText([[NSString alloc]
        initWithCharacters:reinterpret_cast<const unichar *>(s)
                    length:std::char_traits<char16_t>::length(
                               reinterpret_cast<const char16_t *>(s))]);
}
struct EditorFrame : IPlugFrame {
    NSWindow *window = nil;
    STACK_REFS
    tresult PLUGIN_API queryInterface(const TUID i, void **o) override {
        *o = nullptr;
        if (iidEqual(i, IPlugFrame::iid) || iidEqual(i, FUnknown::iid))
            *o = static_cast<IPlugFrame *>(this);
        return *o ? kResultOk : kNoInterface;
    }
    tresult PLUGIN_API resizeView(IPlugView *view, ViewRect *rect) override {
        if (!window || !view || !rect || rect->getWidth() < 1 || rect->getHeight() < 1 ||
            rect->getWidth() > 8192 || rect->getHeight() > 8192)
            return kInvalidArgument;
        [window setContentSize:NSMakeSize(rect->getWidth(), rect->getHeight())];
        return view->onSize(rect);
    }
};
class VSTProcessor final : public NativeProcessor {
    VSTModule module;
    Host host;
    EditorFrame editorFrame;
    IPlugView *editorView = nullptr;
    bool editorAttached = false;
    std::map<ParamID, ParamValue> edits;
    IComponent *component = nullptr;
    IAudioProcessor *processor = nullptr;
    IEditController *controller = nullptr;
    IConnectionPoint *componentLink = nullptr, *controllerLink = nullptr;
    bool separate = false, componentReady = false, controllerReady = false, active = false,
         processing = false;
    int channels;
    double rate;
    std::vector<AudioBusBuffers> inBuses, outBuses;
    std::vector<std::vector<std::vector<float>>> inData, outData;
    std::vector<std::vector<float *>> inPointers, outPointers;
    void release() {
        closeEditor();
        if (processor && processing)
            processor->setProcessing(false);
        if (component && active)
            component->setActive(false);
        if (componentLink && controllerLink) {
            componentLink->disconnect(controllerLink);
            controllerLink->disconnect(componentLink);
        }
        if (componentLink)
            componentLink->release();
        if (controllerLink)
            controllerLink->release();
        if (controller) {
            controller->setComponentHandler(nullptr);
            if (separate && controllerReady)
                controller->terminate();
            controller->release();
        }
        if (processor)
            processor->release();
        if (component) {
            if (componentReady)
                component->terminate();
            component->release();
        }
    }
    void buses(BusDirection dir, std::vector<AudioBusBuffers> &buses,
               std::vector<std::vector<std::vector<float>>> &data,
               std::vector<std::vector<float *>> &ptr) {
        int count = component->getBusCount(kAudio, dir);
        if (count < 1 || count > 32)
            throw std::runtime_error("VST3 无音频输入/输出。");
        buses.resize(count);
        data.resize(count);
        ptr.resize(count);
        for (int i = 0; i < count; ++i) {
            BusInfo info{};
            vstOK(component->getBusInfo(kAudio, dir, i, info), "VST3 总线读取失败");
            if (info.channelCount < 0 || info.channelCount > 64)
                throw std::runtime_error("VST3 声道数量无效。");
            if (i == 0 && info.channelCount != channels)
                throw std::runtime_error("VST3 不支持当前声道布局。");
            data[i].assign(info.channelCount, std::vector<float>(128));
            for (auto &v : data[i])
                ptr[i].push_back(v.data());
            buses[i].numChannels = info.channelCount;
            buses[i].channelBuffers32 = ptr[i].data();
            component->activateBus(kAudio, dir, i, i == 0);
        }
    }

  public:
    VSTProcessor(const HostedEffect &e, double sr, int ch)
        : module(e.path), channels(ch), rate(sr) {
        try {
            FUID id;
            if (!id.fromString(e.identifier.c_str()))
                throw std::runtime_error("VST3 类标识无效。");
            vstOK(module.factory->createInstance(id, IComponent::iid,
                                                 reinterpret_cast<void **>(&component)),
                  "VST3 创建失败");
            vstOK(component->initialize(static_cast<IHostApplication *>(&host)), "VST3 初始化失败");
            componentReady = true;
            vstOK(component->queryInterface(IAudioProcessor::iid,
                                            reinterpret_cast<void **>(&processor)),
                  "VST3 无处理接口");
            if (component->queryInterface(IEditController::iid,
                                          reinterpret_cast<void **>(&controller)) != kResultOk) {
                TUID cid{};
                if (component->getControllerClassId(cid) == kResultOk &&
                    module.factory->createInstance(cid, IEditController::iid,
                                                   reinterpret_cast<void **>(&controller)) ==
                        kResultOk) {
                    separate = true;
                    vstOK(controller->initialize(static_cast<IHostApplication *>(&host)),
                          "VST3 控制器初始化失败");
                    controllerReady = true;
                }
            }
            if (!controller)
                throw std::runtime_error("VST3 未提供可编辑参数控制器。");
            controller->setComponentHandler(&host);
            component->queryInterface(IConnectionPoint::iid,
                                      reinterpret_cast<void **>(&componentLink));
            controller->queryInterface(IConnectionPoint::iid,
                                       reinterpret_cast<void **>(&controllerLink));
            if (componentLink && controllerLink) {
                componentLink->connect(controllerLink);
                controllerLink->connect(componentLink);
            }
            MemoryStream state;
            if (!e.state.empty()) {
                NSData *data = decodeState(e.state);
                state.data.assign(static_cast<const char *>(data.bytes),
                                  static_cast<const char *>(data.bytes) + data.length);
                vstOK(component->setState(&state), "VST3 状态恢复失败");
                state.at = 0;
            }
            state.data.clear();
            state.at = 0;
            if (component->getState(&state) == kResultOk) {
                state.at = 0;
                controller->setComponentState(&state);
            }
            if (!e.controllerState.empty()) {
                NSData *data = decodeState(e.controllerState);
                MemoryStream control;
                control.data.assign(static_cast<const char *>(data.bytes),
                                    static_cast<const char *>(data.bytes) + data.length);
                vstOK(controller->setState(&control), "VST3 界面状态恢复失败");
            }
            host.edited = [this](ParamID id, ParamValue value) {
                edits[id] = value;
                controller->setParamNormalized(id, value);
            };
            SpeakerArrangement arrangement = ch == 1 ? SpeakerArr::kMono : SpeakerArr::kStereo;
            int ni = component->getBusCount(kAudio, kInput),
                no = component->getBusCount(kAudio, kOutput);
            if (ni < 1 || no < 1 || ni > 32 || no > 32)
                throw std::runtime_error("VST3 需要音频输入和输出。");
            std::vector<SpeakerArrangement> inputs(ni, 0), outputs(no, 0);
            inputs[0] = outputs[0] = arrangement;
            processor->setBusArrangements(inputs.data(), ni, outputs.data(), no);
            buses(kInput, inBuses, inData, inPointers);
            buses(kOutput, outBuses, outData, outPointers);
            for (auto dir : {kInput, kOutput})
                for (int i = 0; i < component->getBusCount(kEvent, dir); ++i)
                    component->activateBus(kEvent, dir, i, false);
            vstOK(processor->canProcessSampleSize(kSample32), "VST3 不支持32位浮点");
            ProcessSetup setup{kOffline, kSample32, 128, sr};
            vstOK(processor->setupProcessing(setup), "VST3 处理设置失败");
            vstOK(component->setActive(true), "VST3 激活失败");
            active = true;
            vstOK(processor->setProcessing(true), "VST3 启动失败");
            processing = true;
            if (!e.parameters.empty()) {
                float dummy[2]{};
                process(dummy, dummy, 0, 0, e.parameters);
                vstOK(processor->setProcessing(false), "VST3 参数准备失败");
                processing = false;
                vstOK(component->setActive(false), "VST3 参数准备失败");
                active = false;
                vstOK(component->setActive(true), "VST3 参数更新失败");
                active = true;
                vstOK(processor->setProcessing(true), "VST3 参数更新失败");
                processing = true;
            }
        } catch (...) {
            release();
            throw;
        }
    }
    ~VSTProcessor() {
        release();
    }
    int latency() const override {
        return int(processor->getLatencySamples());
    }
    void flushEditor() override {
        if (edits.empty())
            return;
        std::vector<EffectParameter> pending;
        for (auto &entry : edits) {
            EffectParameter p;
            p.id = entry.first;
            p.minimum = controller->normalizedParamToPlain(p.id, 0);
            p.maximum = controller->normalizedParamToPlain(p.id, 1);
            p.curve.value = controller->normalizedParamToPlain(p.id, entry.second);
            pending.push_back(p);
        }
        edits.clear();
        float dummy[2]{};
        process(dummy, dummy, 0, 0, pending);
    }
    void saveState(HostedEffect &e) override {
        flushEditor();
        MemoryStream state, control;
        vstOK(component->getState(&state), "VST3 状态读取失败");
        e.state = encodeState([NSData dataWithBytes:state.data.data() length:state.data.size()]);
        if (controller->getState(&control) == kResultOk)
            e.controllerState = encodeState([NSData dataWithBytes:control.data.data()
                                                           length:control.data.size()]);
    }
    NSView *openEditor(NSWindow *window) override {
        editorView = controller->createView(ViewType::kEditor);
        if (!editorView || editorView->isPlatformTypeSupported(kPlatformTypeNSView) != kResultOk)
            throw std::runtime_error("此 VST3 没有可用的 macOS 编辑界面；可使用轨道参数列表编辑。");
        ViewRect rect;
        vstOK(editorView->getSize(&rect), "VST3 界面尺寸读取失败");
        if (rect.getWidth() < 1 || rect.getHeight() < 1 || rect.getWidth() > 8192 ||
            rect.getHeight() > 8192)
            throw std::runtime_error("VST3 界面尺寸无效。");
        editorFrame.window = window;
        [window setContentSize:NSMakeSize(rect.getWidth(), rect.getHeight())];
        NSView *view =
            [[NSView alloc] initWithFrame:NSMakeRect(0, 0, rect.getWidth(), rect.getHeight())];
        window.contentView = view;
        editorView->setFrame(&editorFrame);
        vstOK(editorView->attached((__bridge void *)view, kPlatformTypeNSView),
              "VST3 编辑界面打开失败");
        editorAttached = true;
        editorView->onSize(&rect);
        editorView->onFocus(true);
        return view;
    }
    void closeEditor() override {
        if (editorView) {
            if (editorAttached) {
                editorView->onFocus(false);
                editorView->removed();
            }
            editorView->setFrame(nullptr);
            editorView->release();
            editorView = nullptr;
            editorAttached = false;
        }
        editorFrame.window = nil;
    }
    std::vector<EffectParameter> parameters() override {
        std::vector<EffectParameter> result;
        int count = controller->getParameterCount();
        if (count < 0 || count > 100000)
            throw std::runtime_error("VST3 参数数量无效。");
        for (int i = 0; i < count; ++i) {
            ParameterInfo info{};
            if (controller->getParameterInfo(i, info) != kResultOk ||
                (info.flags & ParameterInfo::kIsReadOnly))
                continue;
            EffectParameter p;
            p.id = info.id;
            p.name = utf16(info.title);
            p.unit = utf16(info.units);
            p.minimum = controller->normalizedParamToPlain(info.id, 0);
            p.maximum = controller->normalizedParamToPlain(info.id, 1);
            p.discrete = info.stepCount > 0;
            p.automatable = info.flags & ParameterInfo::kCanAutomate;
            p.curve.value = controller->normalizedParamToPlain(
                info.id, controller->getParamNormalized(info.id));
            if (std::isfinite(p.minimum) && std::isfinite(p.maximum) && p.maximum > p.minimum)
                result.push_back(p);
        }
        return result;
    }
    void setEditorValue(uint32_t id,double value) override {
        double normalized=std::clamp(controller->plainParamToNormalized(id,value),0.,1.);
        controller->setParamNormalized(id,normalized);
        edits[id]=normalized;
    }
    std::vector<uint32_t> changedParameters;
    void parameterChanged(const EffectParameter &p) override { changedParameters.push_back(p.id); }
    void readEditorValues(std::vector<EffectParameter> &params) override {
        for (auto &p : params)
            p.curve.value=controller->normalizedParamToPlain(p.id,controller->getParamNormalized(p.id));
    }
    bool firstProcess = true;
    void process(const float *in, float *out, int n, int64_t at,
                 const std::vector<EffectParameter> &parameters) override {
        for (auto &bus : inData)
            for (auto &c : bus)
                std::fill(c.begin(), c.end(), 0);
        for (auto &bus : outData)
            for (auto &c : bus)
                std::fill(c.begin(), c.end(), 0);
        for (int c = 0; c < channels; ++c)
            for (int f = 0; f < n; ++f)
                inData[0][c][f] = in[f * channels + c];
        for (auto &b : inBuses)
            b.silenceFlags = 0;
        for (auto &b : outBuses)
            b.silenceFlags = 0;
        ParamChanges changes, returned;
        EmptyEvents events;
        for (auto &p : parameters)
            if (firstProcess || at == 0 || !p.curve.points.empty() ||
                std::find(changedParameters.begin(),changedParameters.end(),p.id)!=changedParameters.end()) {
                int32 index = 0;
                auto *q = changes.addParameterData(p.id, index);
                for (int offset = 0; offset < n; offset += 16) {
                    double v = std::clamp(p.curve.at(at + offset), p.minimum, p.maximum);
                    double normalized =
                        std::clamp(controller->plainParamToNormalized(p.id, v), 0., 1.);
                    q->addPoint(offset, normalized, index);
                }
                double last = controller->plainParamToNormalized(
                    p.id, std::clamp(p.curve.at(at + std::max(0, n - 1)), p.minimum, p.maximum));
                q->addPoint(std::max(0, n - 1), std::clamp(last, 0., 1.), index);
                controller->setParamNormalized(p.id, std::clamp(last, 0., 1.));
            }
        changedParameters.clear();
        if (n > 0) firstProcess = false;
        ProcessContext context{};
        context.sampleRate = rate;
        context.projectTimeSamples = at;
        context.continousTimeSamples = at;
        context.state = ProcessContext::kPlaying | ProcessContext::kContTimeValid;
        ProcessData d{};
        d.processMode = kOffline;
        d.symbolicSampleSize = kSample32;
        d.numSamples = n;
        d.numInputs = int32(inBuses.size());
        d.numOutputs = int32(outBuses.size());
        d.inputs = inBuses.data();
        d.outputs = outBuses.data();
        d.inputParameterChanges = &changes;
        d.outputParameterChanges = &returned;
        d.inputEvents = d.outputEvents = &events;
        d.processContext = &context;
        vstOK(processor->process(d), "VST3 音频处理失败");
        for (int f = 0; f < n; ++f)
            for (int c = 0; c < channels; ++c)
                out[f * channels + c] = outData[0][c][f];
    }
};
#undef STACK_REFS
} // namespace
std::unique_ptr<HostedProcessor> createHostedProcessor(const HostedEffect &e, double rate,
                                                       int channels) {
    if (e.format == "AU")
        return std::make_unique<AUProcessor>(e, rate, channels);
    if (e.format == "VST3")
        return std::make_unique<VSTProcessor>(e, rate, channels);
    throw std::runtime_error("此分路支持 AU 和 VST3 音频效果器；VST2 尚不支持加载。");
}
std::vector<HostedEffect> inspectHostedEffects(const HostedEffect &e, double rate, int channels) {
    if (e.format == "VST3" && e.identifier.empty()) {
        VSTModule module(e.path);
        return module.effects(e);
    }
    auto fx = e;
    auto p = createHostedProcessor(fx, rate, channels);
    fx.parameters = p->parameters();
    p->saveState(fx);
    return {fx};
}
HostedEffect editHostedEffect(const HostedEffect &effect, double rate, int channels, double closeAfterSeconds,
                              const std::string &screenshot, const std::string &editorDirectory, NSDictionary *placement) {
    auto processor = createHostedProcessor(effect, rate, channels);
    auto *native = dynamic_cast<NativeProcessor *>(processor.get());
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    [NSApp finishLaunching];
    NSWindow *window =
        [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 900, 550)
                                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    window.releasedWhenClosed = NO;
    window.title = branchString(effect.name);
    NSMenu *mainMenu = [NSMenu new];
    NSMenuItem *fileMenu = [NSMenuItem new];
    fileMenu.submenu = [[NSMenu alloc] initWithTitle:@"效果器"];
    NSMenuItem *closeItem = [[NSMenuItem alloc] initWithTitle:@"关闭并保留设置"
                                                       action:@selector(performClose:)
                                                keyEquivalent:@"w"];
    closeItem.target = window;
    [fileMenu.submenu addItem:closeItem];
    [mainMenu addItem:fileMenu];
    NSApp.mainMenu = mainMenu;
    std::unique_ptr<PluginEditorLink> link;
    if (!editorDirectory.empty())
        link = std::make_unique<PluginEditorLink>(editorDirectory);
    auto params = effect.parameters.empty() ? processor->parameters() : effect.parameters;
    native->readEditorValues(params);
    std::vector<double> last;
    for (const auto &p : params)
        last.push_back(p.curve.value);
    auto capture = [&] {
        native->flushEditor();
        native->readEditorValues(params);
        if (link)
            link->publish(params, last);
        HostedEffect result = effect;
        processor->saveState(result);
        result.parameters = params;
        return result;
    };
    auto writeSnapshot = [&](NSString *file, const HostedEffect &state) {
        NSData *data = [NSJSONSerialization dataWithJSONObject:effectJSON(state) options:0 error:nil];
        NSString *path = [branchString(editorDirectory) stringByAppendingPathComponent:file];
        if (!data || ![data writeToFile:path options:NSDataWritingAtomic error:nil])
            throw std::runtime_error("插件完整状态未能同步。");
    };
    NSTimer *syncTimer = nil;
    id monitor = nil;
    @try {
        try {
            NSView *view = native->openEditor(window);
            if (!view)
                throw std::runtime_error("效果器未提供编辑界面。");
            window.contentView = view;
            window.styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable;
            window.titleVisibility = NSWindowTitleVisible;
            window.titlebarAppearsTransparent = NO;
            [window setContentSize:view.frame.size];
            [window center];
            NSInteger displayedSlot = -1;
            bool hiddenForRender = false;
            auto syncWindow = [&] {
                if (!link || !placement)
                    return;
                auto &cmd = link->commands();
                bool hide = cmd.hiddenForRender.load();
                if (hide != hiddenForRender) {
                    hiddenForRender = hide;
                    if (hide)
                        [window orderOut:nil];
                    else
                        [window orderFront:nil];
                }
                NSInteger slot = cmd.slot.load();
                if (displayedSlot != slot) {
                    window.title = [NSString stringWithFormat:@"%@ · 插入 %ld · %@", placement[@"bus"],
                                                              long(slot + 1), branchString(effect.name)];
                    displayedSlot = slot;
                }
                auto r = window.frame;
                cmd.x.store(r.origin.x);
                cmd.y.store(r.origin.y);
                cmd.width.store(r.size.width);
                cmd.height.store(r.size.height);
            };
            if (placement) {
                NSRect screen = NSRectFromString(placement[@"screen"]);
                NSRect frame = window.frame;
                double left = NSMinX(screen), right = std::max(left, NSMaxX(screen) - NSWidth(frame));
                double top = NSMaxY(screen) - NSHeight(frame), bottom = std::min(top, NSMinY(screen));
                NSArray *others = placement[@"others"];
                NSPoint best = NSMakePoint(left, top);
                double bestScore = INFINITY;
                for (auto point : {NSMakePoint(left, top), NSMakePoint(right, top), NSMakePoint(left, bottom),
                                   NSMakePoint(right, bottom),
                                   NSMakePoint(std::min(right, left + 34 * others.count),
                                               std::max(bottom, top - 34 * others.count))}) {
                    NSRect candidate = {point, frame.size};
                    double score = 0;
                    for (NSString *other in others) {
                        NSRect prior = NSRectFromString(other),
                               overlap = NSIntersectionRect(candidate, prior);
                        score += NSWidth(overlap) * NSHeight(overlap);
                        if (std::abs(NSMaxY(candidate) - NSMaxY(prior)) < 20 &&
                            std::abs(NSMinX(candidate) - NSMinX(prior)) < 45)
                            score += 2 * NSWidth(frame) * NSHeight(frame);
                    }
                    if (score < bestScore) {
                        best = point;
                        bestScore = score;
                    }
                }
                [window setFrameOrigin:best];
                window.hidesOnDeactivate = NO;
                window.level = NSFloatingWindowLevel;
            }
            syncWindow();
            if (!hiddenForRender) {
                [window makeKeyAndOrderFront:nil];
                [NSApp activateIgnoringOtherApps:YES];
            }
            uint64_t raised = 0, lastGestureRevision = 0, tapCursor = 0;
            double nextTick = 0;
            if (link)
                link->commands().editorPID.store(getpid());
            std::string lastState = effect.state, lastController = effect.controllerState, syncError;
            double checkGestureAt = 0;
            double *gestureTime = &checkGestureAt;
            if (link) {
                auto *channel = link.get();
                monitor = [NSEvent
                    addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskLeftMouseUp |
                                                         NSEventMaskKeyUp | NSEventMaskScrollWheel
                                                 handler:^NSEvent *(NSEvent *event) {
                                                     if (event.window != window)
                                                         return event;
                                                     if (event.type == NSEventTypeKeyDown &&
                                                         !(event.modifierFlags &
                                                           (NSEventModifierFlagCommand |
                                                            NSEventModifierFlagControl |
                                                            NSEventModifierFlagOption)) &&
                                                         ![window.firstResponder
                                                             isKindOfClass:NSTextView.class] &&
                                                         (event.keyCode == 49 || event.keyCode == 43)) {
                                                         if (!event.isARepeat) {
                                                             if (event.keyCode == 49)
                                                                 ++channel->commands().space;
                                                             else
                                                                 ++channel->commands().pause;
                                                         }
                                                         return nil;
                                                     }
                                                     if (event.type != NSEventTypeKeyDown)
                                                         *gestureTime =
                                                             NSProcessInfo.processInfo.systemUptime + .18;
                                                     return event;
                                                 }];
            }
            auto tick = [&] {
                double now = NSProcessInfo.processInfo.systemUptime;
                if (!link || now < nextTick)
                    return;
                nextTick = now + .015;
                try {
                    syncWindow();
                    auto &cmd = link->commands();
                    if (hiddenForRender && cmd.snapshot.load()==cmd.completed.load()) return;
                    link->receiveFromHost(
                        last, [&](uint32_t id, double value) { native->setEditorValue(id, value); });
                    native->flushEditor();
                    link->consumeTap(tapCursor, channels, [&](float *input, int count, int64_t at) {
                        float output[256];
                        native->process(input, output, count, at, {});
                    });
                    native->readEditorValues(params);
                    link->publish(params, last);
                    if (!hiddenForRender && cmd.raise.load() != raised) {
                        raised = cmd.raise.load();
                        [window makeKeyAndOrderFront:nil];
                        [NSApp activateIgnoringOtherApps:YES];
                    }
                    uint64_t wanted = cmd.snapshot.load();
                    bool gesture = checkGestureAt && NSProcessInfo.processInfo.systemUptime >= checkGestureAt;
                    if (wanted != cmd.completed.load() || gesture) {
                        auto state = capture();
                        if (wanted != cmd.completed.load()) {
                            writeSnapshot(@"snapshot.json", state);
                            cmd.completed.store(wanted);
                        }
                        if (gesture) {
                            checkGestureAt = 0;
                            // Private-only controls (e.g. an IR selector) have no parameter event.
                            if (cmd.revision.load() == lastGestureRevision &&
                                (state.state != lastState || state.controllerState != lastController)) {
                                writeSnapshot(@"private.json", state);
                                ++cmd.opaque;
                            }
                            lastGestureRevision = cmd.revision.load();
                            lastState = std::move(state.state);
                            lastController = std::move(state.controllerState);
                        }
                    }
                } catch (const std::exception &e) {
                    syncError = e.what();
                    [window close];
                }
            };
            if (link) {
                // Common modes keep knob drags live even inside a Cocoa tracking loop.
                syncTimer = [NSTimer timerWithTimeInterval:1. / 40
                                                   repeats:YES
                                                     block:^(NSTimer *) {
                                                         tick();
                                                     }];
                [NSRunLoop.mainRunLoop addTimer:syncTimer forMode:NSRunLoopCommonModes];
            }
            auto started = std::chrono::steady_clock::now();
            while ((window.visible || hiddenForRender) && syncError.empty()) {
                NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                    untilDate:[NSDate dateWithTimeIntervalSinceNow:.02]
                                                       inMode:NSDefaultRunLoopMode
                                                      dequeue:YES];
                if (event)
                    [NSApp sendEvent:event];
                [NSApp updateWindows];
                if (link)
                    tick();
                else
                    native->flushEditor();
                if (closeAfterSeconds > 0 &&
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() >=
                        closeAfterSeconds) {
                    if (!screenshot.empty()) {
                        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
                        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
                        [[rep representationUsingType:NSBitmapImageFileTypePNG
                                           properties:@{}] writeToFile:branchString(screenshot)
                                                            atomically:YES];
                    }
                    [window close];
                }
            }
            [syncTimer invalidate];
            if (monitor) {
                [NSEvent removeMonitor:monitor];
                monitor = nil;
            }
            if (!syncError.empty())
                throw std::runtime_error(syncError);
            auto result = capture();
            native->closeEditor();
            window.contentView = nil;
            return result;
        } catch (...) {
            native->closeEditor();
            window.contentView = nil;
            [window close];
            throw;
        }
    } @catch (NSException *e) {
        [window close];
        throw std::runtime_error(branchText(e.reason));
    } @finally {
        [syncTimer invalidate];

        if (monitor)
            [NSEvent removeMonitor:monitor];
    }
}
} // namespace sk
