#pragma once
#include "Automation.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace sk {
using Frame = int64_t;
struct Range {
    Frame begin = 0, end = 0;
    Frame size() const {
        return end - begin;
    }
    bool empty() const {
        return begin == end;
    }
};
struct Peak {
    float low = 0, high = 0;
    void add(Peak p) {
        low = std::min(low, p.low);
        high = std::max(high, p.high);
    }
};
struct Asset {
    int channels;
    std::vector<float> data;
    std::vector<Peak> peaks;
    Asset(int channels, std::vector<float> data);
    Frame frames() const {
        return data.size() / channels;
    }
    float sample(Frame f, int c) const {
        return data[size_t(f) * channels + c];
    }
    Peak peak(Range r, int c) const;
};
struct Piece {
    std::shared_ptr<const Asset> asset;
    Frame offset = 0, count = 0;
};
struct Marker {
    Frame frame;
    std::string name;
};
struct MusicalKey {
    int tonic = -1; // C=0 ... B=11; -1 means unknown, never assume C for silence.
    bool minor = false;
    bool known() const {
        return tonic >= 0 && tonic < 12;
    }
    bool operator==(const MusicalKey &k) const {
        return tonic == k.tonic && minor == k.minor;
    }
    bool operator!=(const MusicalKey &k) const {
        return !(*this == k);
    }
};
struct KeyParameters {
    double windowSeconds = 15, minimumSeconds = 15;
};
struct KeyTarget {
    int numberedTonic = -1; // >=0: target 1=; otherwise a relative semitone shift.
    double semitones = 0;
};
struct KeyRegion {
    Range range;
    MusicalKey key;
    double confidence = 0; // Heuristic separation of QM profiles, not a calibrated probability.
    bool confirmed = false;
    uint64_t id = 0;
    std::optional<KeyTarget> target;
    bool manualRange = false; // Keep a user's split across analysis without confirming a guessed key.
};
struct KeyMap {
    KeyParameters parameters;
    std::vector<KeyRegion> regions;
    bool analysed = false, stale = false;
    std::vector<Range> excluded; // Explicitly deleted recognition regions, never pitch processed.
};
struct Document {
    double rate = 48000;
    int channels = 2;
    std::vector<Piece> pieces;
    std::vector<Marker> markers;
    KeyMap keys;
    uint64_t revision;
    Document();
    static Document from(double rate, int channels, std::vector<float> samples);
    Frame frames() const;
    double seconds() const {
        return frames() / rate;
    }
    void check(Range r) const;
    std::vector<Piece> slice(Range r) const;
    std::vector<float> samples(Range r) const;
    Peak peak(Range r, int c) const;
    Document replace(Range r, std::vector<Piece> insert) const;
    Document crop(Range r) const;
};
Peak volumePeak(const Document &, Range, int channel, const AutomationCurve &, Frame origin = 0,
                double faderDB = 0);
enum class Effect { Gain, FadeIn, FadeOut, Normalize, Silence, Reverse, Invert };
float gainMultiplier(Frame frame, Range range, double db, double rate, double fadeMS = 15);
Document gain(const Document &, Range, double db, double fadeMS = 15);
Document effect(const Document &, Range, Effect, double parameter = 0);
struct Deletion {
    Document audio;
    Frame cursor;
    Frame overlap;
};
Deletion erase(const Document &, Range);
Document silence(double rate, int channels, Frame frames);
Document demo();
struct State {
    Document audio;
    Range selection;
    std::shared_ptr<const Document> volumeBase;
    AutomationCurve volume;
};
Document renderVolumeCurve(const State &, const AutomationCurve &);
struct Edit {
    State state;
    std::string name;
};
class Editor {
    std::vector<Edit> undo_, redo_;

  public:
    State state;
    Document clipboard;
    uint64_t saved = 0;
    double gainFadeMS = 15;
    double pendingDB = 0, viewStart = 0, viewLength = 1, scale = 1;
    bool hasClipboard = false;
    bool dirty() const {
        return state.audio.revision != saved || pendingDB != 0;
    }
    bool canUndo() const {
        return pendingDB != 0 || !undo_.empty();
    }
    bool canRedo() const {
        return !redo_.empty();
    }
    void load(Document);
    void select(Range);
    void commit(Document, Range, std::string);
    void undo();
    void redo();
    void flushGain();
    void adjustGain(double);
    void setVolumeCurve(AutomationCurve);
    void commitVolumeCurve(Document, AutomationCurve);
    void copy();
    void cut();
    void remove();
    void paste();
    void crop();
    void apply(Effect, double = 0);
    void addSilence(double);
    void fit();
    void clampView();
    void zoom(double factor, double anchor);
    void pan(double frames);
    Range effective() const {
        return state.selection.empty() ? Range{0, state.audio.frames()} : state.selection;
    }
};
std::string timeText(double seconds);
Frame parseTime(const std::string &, double rate, bool samples = false);
class Notes {
  public:
    std::filesystem::path path;
    std::string version, body;
    Notes(std::filesystem::path path, std::string version);
    void save(const std::string &);
    void importFile(const std::filesystem::path &);
    static std::string extract(const std::string &);
};
} // namespace sk
