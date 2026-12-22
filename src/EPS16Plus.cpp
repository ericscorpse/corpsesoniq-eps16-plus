// EPS16 Plus for Akai MPC standalone - Corpsesoniq.
//
// This file wires dudumil's Ensoniq EPS-16 Plus emulator to Akai's MPC plugin host.
// The emulator is GNU GPL v3, so this file and the plugin as a whole are GPL v3 too.
// See NOTICE.md for what is whose.
//
// EPS16Plus.cpp - an Ensoniq EPS-16 Plus inside an Akai MPC.
//
// SPDX-License-Identifier: GPL-3.0-only
//
// Not a sample player that sounds like one: the whole machine. A 68000 running the real Ensoniq
// operating system out of the real boot ROM, the ES5505 OTIS playing its voices, the ES5510 ESP
// doing the effects, the DUART, the floppy controller and the SCSI port. The emulator core is
// dudumil/Ensoniq-EPS-16-Plus-Emulator, unchanged; this file is the front panel and the wiring
// to the MPC.
//
// Measured on an MPC One: the 68000 at its real 10 MHz costs about 7% of one core.
//
// What you have to supply, in the plug-in's own Content folder - these are Ensoniq's and are not
// ours to ship:
//
//   Content/ROMs/eps16plus-u27.bin     the boot EPROMs (odd and even bytes)
//   Content/ROMs/eps16plus-u28.bin
//   Content/ROMs/os130.img             an OS floppy image (any .img in the folder will do)
//   Content/Disks/*.img                your own disks, picked with the DISK list
//
// Threading: the machine runs inside the audio callback, which is where it belongs - it has to
// produce samples in step with everything else. Anything that touches a file (booting, changing
// a disk) happens on a worker thread behind a mutex that the audio thread only ever try_locks,
// so a slow card can cost a block of silence but can never stall the audio.

#include "mpc_plugin.h"
#include "mpc_resources.h"
#include "dsp/math.h"
#include "dsp/smoother.h"

#include "eps16.h"
#include "efe_disk.h"
#include "boot_poly.h"
#include "panel.h"

#include <atomic>
#include <cstdarg>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

using namespace mpc::dsp;

namespace {

// ---------------------------------------------------------------------------------------------
// The front panel, as button codes the panel micro understands. The codes and the layout are
// read off the rack: see rack_ui.cpp in the emulator tree.
// ---------------------------------------------------------------------------------------------
struct Button { int code; const char* name; const char* caption; };

const Button kButtons[] = {
    // mode row
    {26, "load",   "LOAD"},    {6,  "cmd",    "CMD"},     {5,  "edit",   "EDIT"},
    {15, "inst",   "INST"},    {21, "seq",    "SEQ"},     {27, "system", "SYSTEM"},
    {9,  "fx",     "EFFECTS"},
    // cursor and answer
    {10, "up",     "UP"},      {11, "down",   "DOWN"},    {16, "left",   "LEFT"},
    {17, "right",  "RIGHT"},   {33, "no",     "NO"},      {35, "yes",    "YES"},
    // the twelve parameter buttons
    {13, "env1",   "ENV 1"},   {18, "env2",   "ENV 2"},   {19, "env3",   "ENV 3"},
    {24, "pitch",  "PITCH"},   {25, "filter", "FILTER"},  {30, "amp",    "AMP"},
    {31, "lfo",    "LFO"},     {36, "wave",   "WAVE"},    {37, "layer",  "LAYER"},
    {32, "sample", "SAMPLE"},  {12, "track",  "TRACK"},   {7,  "effect", "EFFECT"},
    // instruments / tracks
    {2,  "i1",     "1"},       {8,  "i2",     "2"},       {14, "i3",     "3"},
    {20, "i4",     "4"},       {4,  "i5",     "5"},       {34, "i6",     "6"},
    {28, "i7",     "7"},       {22, "i8",     "8"},
    // sequencer
    {3,  "rec",    "REC"},     {23, "stop",   "STOP"},    {29, "play",   "PLAY"},
};
constexpr int kNumButtons = (int)(sizeof(kButtons) / sizeof(kButtons[0]));

// RECORD is the one button that is not momentary. On the machine you hold it and press PLAY,
// the way you would on a tape deck, so a touch has to latch it down and leave it there until
// it is tapped again or STOP ends the take. Found by name rather than by counting the table.
inline int buttonIndex(const char* id)
{
    for (int i = 0; i < kNumButtons; ++i)
        if (std::strcmp(kButtons[i].name, id) == 0) return i;
    return -1;
}
constexpr int kCols = Panel::COLS;          // 22 characters
constexpr int kMaxDisks = 32;

bool endsWith(const std::string& s, const char* ext)
{
    const size_t n = std::strlen(ext);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (std::tolower((unsigned char)s[s.size() - n + i]) != (unsigned char)ext[i]) return false;
    return true;
}

// Every disk image in a folder, in name order, so the DISK number always means the same disk.
std::vector<std::string> listDisks(const std::string& dir)
{
    std::vector<std::string> out;
    DIR* d = ::opendir(dir.c_str());
    if (d == nullptr) return out;
    while (struct dirent* e = ::readdir(d))
    {
        const std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;
        if (endsWith(n, ".img") || endsWith(n, ".eda") || endsWith(n, ".ede") || endsWith(n, ".efe")
            || endsWith(n, ".hfe") || endsWith(n, ".efa") || endsWith(n, ".efs") || endsWith(n, ".efq")) out.push_back(n);
    }
    ::closedir(d);
    std::sort(out.begin(), out.end());
    if ((int)out.size() > kMaxDisks) out.resize(kMaxDisks);
    return out;
}

} // namespace

// ---------------------------------------------------------------------------------------------
class EPS16Plus : public mpc::Plugin
{
public:
    enum Params
    {
        kVolume = 0, kPower, kWaveMB, kScsi,
        kData, kPatch, kDisk, kInsert, kEject, kReset,
        kFirstButton,
        kFirstCell = kFirstButton + kNumButtons,        // the 22-character display
        kFirstAnn = kFirstCell + kCols,                 // the annunciator line under it
        kStatus = kFirstAnn + kCols,                    // one line of plain text
        kDiskName,                                      // the selected image's name, as text
        kMidiCh,                                        // force incoming MIDI onto one EPS channel
        kFirstLed,                                      // the eight instrument lamps
        kNumParams = kFirstLed + 8
    };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "EPS16 Plus";
        i.vendor = "Corpsesoniq";
        i.uniqueId = MPC_FOURCC('C', 'h', 'F', 'N');
        i.version = 1501;
        i.isInstrument = true;
        i.numInputs = 2;            // the EPS samples: its inputs are the MPC's
        i.numOutputs = 2;
        i.tailSamples = 0;
        return i;
    }

    EPS16Plus() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        for (int i = 0; i < kDirtyWords; ++i) dirty_[i].store(0, std::memory_order_relaxed);
        for (int i = 0; i < kNumParams; ++i) lastPut_[i] = -1.0e30f;   // so the first write always goes
        addParam(floatParam ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
        addParam(boolParam  ("power",  "Power", true));
        addParam(choiceParam("wavemb", "Wave RAM", {"1 MB", "2 MB", "4 MB"}, 1));
        addParam(boolParam  ("scsi",   "SCSI", true));

        addParam(floatParam ("data",   "Data", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(choiceParam("patch",  "Patch", {"Left", "Off", "Right"}, 1));
        addParam(intParam   ("disk",   "Disk", 0, kMaxDisks - 1, 0, ""));
        addParam(boolParam  ("insert", "Insert", false));
        addParam(boolParam  ("eject",  "Eject", false));
        addParam(boolParam  ("reset",  "Reset", false));

        for (int i = 0; i < kNumButtons; ++i)
            addParam(boolParam(kButtons[i].name, kButtons[i].caption, false));

        // The display. Each cell holds a character code (0 = space) and is drawn by the skin as
        // one fifteen-segment glyph, which is what the real display is made of.
        char id[16], nm[16];
        for (int i = 0; i < kCols; ++i)
        {
            std::snprintf(id, sizeof id, "c%d", i);
            std::snprintf(nm, sizeof nm, "Char %d", i);
            addParam(intParam(id, nm, 0, 63, 0, ""));
        }
        for (int i = 0; i < kCols; ++i)
        {
            std::snprintf(id, sizeof id, "a%d", i);
            std::snprintf(nm, sizeof nm, "Ann %d", i);
            addParam(intParam(id, nm, 0, 63, 0, ""));
        }
        addParam(intParam("status", "Status", 0, 99, 0, ""));
        addParam(intParam("diskname", "Image", 0, 99, 0, ""));
        // The EPS boots in MULTI, where instruments 1-8 answer on MIDI channels 9-16, so pads sent
        // on channel 1 reach nothing. The boot script (boot_poly.h) therefore sets POLY, where
        // channel 1 plays the selected instrument. Forcing a channel from 2 to 16 here only makes
        // sense in MULTI, so then the script leaves the machine as it booted.
        addParam(choiceParam("midich", "MIDI Ch",
            {"As Sent", "1", "2", "3", "4", "5", "6", "7", "8",
             "9", "10", "11", "12", "13", "14", "15", "16"}, 0));

        // The instrument lamps, last so that nothing already saved shifts. Each holds both of
        // one instrument's lamps: bit 0 the yellow "selected", bit 1 the red "loaded".
        for (int i = 0; i < 8; ++i)
        {
            char id[16], nm[20];
            std::snprintf(id, sizeof id, "led%d", i);
            std::snprintf(nm, sizeof nm, "LED %d", i + 1);
            addParam(intParam(id, nm, 0, 3, 0, ""));
        }

        if (numParams() != kNumParams) mpc::log("EPS16 Plus: parameter count mismatch");
        addProgram("EPS-16 Plus", {});
    }

    // ---- telling the host ------------------------------------------------------------------
    // set() only moves the plugin's own copy of a parameter. The MPC keeps its own, and a
    // FilmStrip widget draws the frame its copy points at - so a display cell written by the
    // plugin alone never redraws, which is why leaving the plugin and coming back was the only
    // way to see the machine advance: that forces the MPC to re-read every parameter.
    // audioMasterAutomate is the call that moves the host's copy, and Epsprobe already proved on
    // this hardware that it makes the screen follow. It is a host callback, so it goes out from
    // the worker thread rather than from process(): the audio thread marks a bit, the worker
    // makes the call a few milliseconds later.
    void put(int i, float plain)
    {
        if (i < 0 || i >= kNumParams) return;
        if (lastPut_[i] == plain) return;                 // cells change rarely; most ticks are a no-op
        lastPut_[i] = plain;
        selfWrite_.store(true, std::memory_order_relaxed);
        set(i, plain);
        selfWrite_.store(false, std::memory_order_relaxed);
        dirty_[i >> 5].fetch_or(1u << (i & 31), std::memory_order_release);
    }

    // A momentary button the plugin has to let go of itself. The MPC draws the lit frame from
    // its own copy of the parameter, so clearing ours with a bare set() leaves the button drawn
    // down for ever - and because the widget is a group that *sets* 1, a host copy already at 1
    // means later taps change nothing and never reach us at all. put()'s no-op guard is no help
    // here either: lastPut_ may already read 0 from the previous release, so go round it.
    void release(int i)
    {
        if (i < 0 || i >= kNumParams) return;
        lastPut_[i] = 0.0f;
        selfWrite_.store(true, std::memory_order_relaxed);
        set(i, 0.0f);
        selfWrite_.store(false, std::memory_order_relaxed);
        dirty_[i >> 5].fetch_or(1u << (i & 31), std::memory_order_release);
    }

    void flushDirty()
    {
        for (int w = 0; w < kDirtyWords; ++w)
        {
            uint32_t bits = dirty_[w].exchange(0, std::memory_order_acquire);
            while (bits != 0)
            {
                const int b = __builtin_ctz(bits);
                bits &= bits - 1;
                notifyHostParameterChanged((w << 5) + b);
                notified_.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    // ---- the log -----------------------------------------------------------------------
    // Formatted on whatever thread is calling and written out by the worker, so the audio
    // thread never touches a file. Content/Log/eps16-log.txt.
    void logf(const char* fmt, ...)
    {
        Line l;
        l.t = (float)std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count();
        va_list ap; va_start(ap, fmt); vsnprintf(l.text, sizeof l.text, fmt, ap); va_end(ap);
        const int w = lw_.load(std::memory_order_relaxed), nx = (w + 1) % kRing;
        if (nx == lr_.load(std::memory_order_acquire)) { dropped_.fetch_add(1); return; }
        line_[(size_t)w] = l;
        lw_.store(nx, std::memory_order_release);
    }

    void drainLog()
    {
        int r = lr_.load(std::memory_order_relaxed);
        const int w = lw_.load(std::memory_order_acquire);
        if (r == w) return;
        FILE* f = std::fopen(logPath_.c_str(), "a");
        if (f == nullptr) { lr_.store(w, std::memory_order_release); return; }
        while (r != w) { std::fprintf(f, "%9.3f  %s\n", line_[(size_t)r].t, line_[(size_t)r].text); r = (r + 1) % kRing; }
        const int lost = dropped_.exchange(0);
        if (lost > 0) std::fprintf(f, "           ... %d lines dropped\n", lost);
        std::fclose(f);
        lr_.store(w, std::memory_order_release);
    }

    ~EPS16Plus() override
    {
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
        drainLog();
    }

    // The two text readouts are not values, they are words: the host asks for them about twenty
    // times a second while the page is open, which is what makes them live.
    bool formatValue(int index, float plainValue, std::string& out) override
    {
        if (index == kStatus) { std::lock_guard<std::mutex> g(textMx_); out = status_; return true; }
        if (index == kDiskName) { std::lock_guard<std::mutex> g(textMx_); out = diskName_; return true; }
        if (index >= kFirstCell && index < kFirstCell + 2 * kCols)
        {
            const int c = (int)std::lround(plainValue) & 63;
            out = std::string(1, (char)(0x20 + c));
            return true;
        }
        return false;
    }

    // -----------------------------------------------------------------------------------------
    void prepare(double sampleRate, int maxBlockSize) override
    {
        sr_ = (float)sampleRate;
        scratch_[0].assign((size_t)std::max(maxBlockSize, 1024), 0.0f);
        scratch_[1].assign((size_t)std::max(maxBlockSize, 1024), 0.0f);
        vol_.setTime(20.0f, sampleRate);
        vol_.snap(dbToGain(get(kVolume)));
        if (!worker_.joinable()) worker_ = std::thread(&EPS16Plus::workerLoop, this);
        want_.store(cmBoot, std::memory_order_release);
    }

    void reset() override {}

    // Buttons and the sliders arrive on the UI thread. Nothing here touches the machine; it goes
    // into a queue that the audio thread drains, which is the only place the 68000 is ever run.
    // The eight instrument lamps. The machine drives these itself over the panel link: the
    // protocol has an indicator bank where 0-7 are the red "loaded" lamps and 8-15 the yellow
    // "selected" ones, each off, on or blinking. So this is not invented state - it is the
    // same bytes the real panel micro acts on. Each parameter carries both lamps of one
    // instrument as 0..3, and a blinking lamp is simply dropped on alternate refreshes.
    void pushLeds()
    {
        const bool phase = ((blink_++ / 6) & 1) != 0;
        for (int i = 0; i < 8; ++i)
        {
            int v = 0;
            if (m_)
            {
                const uint8_t red = m_->panel.ind[i];
                const uint8_t yel = m_->panel.ind[i + 8];
                if (red == 1 || (red == 2 && !phase)) v |= 2;
                if (yel == 1 || (yel == 2 && !phase)) v |= 1;
            }
            put(kFirstLed + i, (float)v);
        }
    }

    void parameterChanged(int index, float plainValue) override
    {
        if (selfWrite_.load(std::memory_order_relaxed)) return;
        if (index >= kFirstButton && index < kFirstButton + kNumButtons)
        {
            const int b = index - kFirstButton;
            logf("PARAM  %-8s = %.3f   (button, code %d)", kButtons[b].caption, plainValue, kButtons[b].code);
            lastPut_[index] = plainValue;
            const int rec = buttonIndex("rec");
            if (b == rec)
            {
                // Latched: down on the way up, up on the way down, and no auto-release in
                // between, so REC is still held when PLAY arrives.
                latch_.store(plainValue >= 0.5f, std::memory_order_release);
                return;
            }
            if (plainValue >= 0.5f)
            {
                push((uint8_t)b);
                // Ending a take releases REC, as it does on the machine.
                if (b == buttonIndex("stop") && latch_.load(std::memory_order_acquire))
                {
                    latch_.store(false, std::memory_order_release);
                    release(kFirstButton + rec);
                }
            }
            return;
        }
        logf("PARAM  %-8s = %.3f", param(index).name.c_str(), plainValue);
        switch (index)
        {
            case kInsert: if (plainValue >= 0.5f) want_.store(cmInsert, std::memory_order_release); break;
            case kEject:  if (plainValue >= 0.5f) want_.store(cmEject, std::memory_order_release); break;
            case kReset:  if (plainValue >= 0.5f) want_.store(cmReset, std::memory_order_release); break;
            case kDisk:   want_.store(cmName, std::memory_order_release); break;
            default: break;
        }
    }

    // -----------------------------------------------------------------------------------------
    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;

        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];

        // The worker may be holding the machine while it reads a disk. Rather than wait on the
        // audio thread, this block is silent and the next one carries on.
        // Always, whatever the machine is doing.
        pumpButtons(n);

        std::unique_lock<std::mutex> lk(machineMx_, std::try_to_lock);
        if (!lk.owns_lock() || !m_ || !booted_.load(std::memory_order_acquire) || !getBool(kPower))
        {
            std::memset(outL, 0, sizeof(float) * (size_t)n);
            if (outR != outL) std::memset(outR, 0, sizeof(float) * (size_t)n);
            tick(n, nullptr);
            return;
        }

        // ---- MIDI straight into the DUART, which is where a real EPS gets it ------------------
        for (int e = 0; e < ctx.numMidiEvents; ++e)
        {
            const mpc::MidiEvent& ev = ctx.midi[e];
            const int len = ev.isPitchBend() || ev.isNoteOn() || ev.isNoteOff() || ev.isController()
                          || (ev.data[0] & 0xf0) == 0xa0 ? 3 : ((ev.data[0] & 0xf0) == 0xc0 || (ev.data[0] & 0xf0) == 0xd0 ? 2 : 3);
            const int force = getInt(kMidiCh);                  // 0 = leave the channel alone
            const uint8_t st = ev.data[0];
            for (int b = 0; b < len; ++b)
            {
                uint8_t by = ev.data[b];
                if (b == 0 && force > 0 && st >= 0x80 && st < 0xf0)
                    by = (uint8_t)((st & 0xf0) | (uint8_t)(force - 1));
                m_->midi_in(by);
            }
        }

        // ---- the panel buttons queued since the last block ------------------------------------
        // While the boot script is pressing buttons the player's own wait; pumpButtons() drops
        // any that have waited too long.
        stepBootScript(n);
        if (!poly_.running()) dispatchButtons();

        // ---- the sliders -----------------------------------------------------------------------
        // The DATA pot is not a full-range control: on the rack it reads 280 at the bottom of
        // its travel and 985 at the top, and the OS calibrates against that.
        m_->analog[Eps16::AN_DATA] = (uint16_t)clamp(280.0f + get(kData) * 7.05f, 0.0f, 1023.0f);
        m_->analog[Eps16::AN_VOLUME] = 1023;
        const int patch = getInt(kPatch);
        m_->analog[Eps16::AN_MOD] = 0;
        m_->analog[1] = patch == 0 ? 0 : (patch == 2 ? 1023 : 512);     // AN1: the patch resistor network

        // ---- run the machine until it has made this block --------------------------------------
        float* L = scratch_[0].data();
        float* R = scratch_[1].data();
        // Hard ceiling on how much machine time one audio block may buy. Without it a block that
        // lands mid floppy-read keeps asking for more until it has its samples, and on the MPC
        // that is a dropout rather than a slow block. Capped, the machine falls a little behind
        // under load and catches up in the quiet blocks after, which is what the ear wants.
        const double budget = 3.0 * (double)n * m_->cpu_clock / (double)sr_;
        double spent = 0.0;
        int have = (int)(m_->audio.size() / 2);
        for (int guard = 0; have < n && guard < 8 && spent < budget; ++guard)
        {
            const double clocks = (double)(n - have) * m_->cpu_clock / (double)sr_;
            m_->run((int64_t)clocks + 64);
            spent += clocks + 64.0;
            have = (int)(m_->audio.size() / 2);
        }
        ran_ += 1;
        if (got_ < 0) got_ = 0;
        const int got = std::min(have, n);
        for (int i = 0; i < got; ++i) { L[i] = m_->audio[(size_t)(2 * i)]; R[i] = m_->audio[(size_t)(2 * i + 1)]; }
        for (int i = got; i < n; ++i) { L[i] = 0.0f; R[i] = 0.0f; }
        if (got > 0) m_->audio.erase(m_->audio.begin(), m_->audio.begin() + (size_t)got * 2);

        vol_.setTarget(dbToGain(get(kVolume)));
        for (int i = 0; i < n; ++i)
        {
            const float g = vol_.process();
            outL[i] = L[i] * g;
            outR[i] = R[i] * g;
        }

        if (got < n) short_ += n - got;
        emulated_ += n;
        rate_ += n;
        if (rate_ >= (int)sr_)
        {
            rate_ = 0;
            const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count();
            logf("RATE   %.1f s in %.1f s wall (%.0f%%)  short %d  notify %d  [%s]",
                 (double)emulated_ / (double)sr_, wall, 100.0 * ((double)emulated_ / (double)sr_) / (wall > 0.01 ? wall : 1.0),
                 short_, notified_.exchange(0, std::memory_order_relaxed),
                 m_->panel.text().c_str());
            short_ = 0;
        }
        tick(n, &m_->panel);
    }

private:
    enum Command { cmNone = 0, cmBoot, cmInsert, cmEject, cmReset, cmName };

    // ---- the display -------------------------------------------------------------------------
    // Copied into the parameters about twenty times a second: the MPC re-reads what is on the
    // open page at roughly that rate, so there is nothing to gain by going faster.
    void tick(int frames, const Panel* p)
    {
        acc_ += frames;
        if (acc_ < (int)(sr_ / 20.0f)) return;
        acc_ = 0;
        char line[kCols + 1] = {0};
        char ann[kCols + 1];
        std::memset(ann, ' ', kCols); ann[kCols] = 0;
        if (p != nullptr)
        {
            std::memcpy(line, p->disp, kCols);
            const std::string a = p->annunciators();
            for (int i = 0; i < kCols && i < (int)a.size(); ++i) ann[i] = a[(size_t)i];
        }
        // Points at the HELP tab rather than the README: someone reading this is looking at the
        // device, where the tab is one touch away and the README is a web search.
        else std::snprintf(line, sizeof line, "%-22.22s", booted_.load(std::memory_order_acquire) ? "POWER OFF" : "NO ROM - SEE HELP TAB");

        if (std::memcmp(line, lastLine_, kCols) != 0)
        {
            std::memcpy(lastLine_, line, kCols);
            logf("DISP   [%.22s]  %s", line, ann);
        }
        for (int i = 0; i < kCols; ++i)
        {
            const int c = (unsigned char)line[i];
            put(kFirstCell + i, (float)((c >= 0x20 && c < 0x60) ? c - 0x20 : 0));
            const int d = (unsigned char)ann[i];
            put(kFirstAnn + i, (float)((d >= 0x20 && d < 0x60) ? d - 0x20 : 0));
        }
        pushLeds();
    }

    // ---- buttons ---------------------------------------------------------------------------
    // A touch sets the parameter to 1. The press goes to the machine now, the release eighty
    // milliseconds later, and the parameter is put back to 0 so the button pops out again.
    void push(uint8_t which)
    {
        const int w = write_.load(std::memory_order_relaxed);
        const int next = (w + 1) % kQueue;
        if (next == read_.load(std::memory_order_acquire)) return;
        queue_[(size_t)w] = which;
        write_.store(next, std::memory_order_release);
    }

    // ---- the button path -------------------------------------------------------------------
    // Split in two on purpose. pumpButtons() runs on every block whatever the machine is doing:
    // it takes presses off the queue, counts the 80 ms hold down, and — the important part —
    // writes the parameter back to zero itself. The host's own copy of a button's value only
    // moves when something writes it, so if the plugin skips that write (because the worker was
    // holding the machine for a disk read, say) the button stays stuck at 1 and every later tap
    // is a no-change the host may not even send. dispatchButtons() is the half that needs the
    // machine, and it is the only half allowed to be skipped.
    void pumpButtons(int frames)
    {
        int r = read_.load(std::memory_order_relaxed);
        const int w = write_.load(std::memory_order_acquire);
        while (r != w)
        {
            const int i = queue_[(size_t)r];
            r = (r + 1) % kQueue;
            if (i < 0 || i >= kNumButtons) continue;
            wantDown_[i] = true;
            holdFor_[i]  = (int)(sr_ * 0.08f);
            stale_[i]    = (int)(sr_ * 0.75f);      // if the machine is busy this long, forget it
        }
        read_.store(w, std::memory_order_release);

        // The latched button is driven by its parameter, not by the hold counter.
        {
            const int rec = buttonIndex("rec");
            const bool want = latch_.load(std::memory_order_acquire);
            if (rec >= 0 && want != recDown_)
            {
                recDown_ = want;
                if (want) { wantDown_[rec] = true; stale_[rec] = 0; }
                else      { wantUp_[rec] = true; }
            }
        }

        for (int i = 0; i < kNumButtons; ++i)
        {
            if (holdFor_[i] <= 0) continue;
            holdFor_[i] -= frames;
            if (holdFor_[i] > 0) continue;
            holdFor_[i] = 0;
            wantUp_[i]  = true;
            put(kFirstButton + i, 0.0f);
        }

        // A press that never reached the panel because the machine was busy is dropped rather
        // than fired late — a queue emptied all at once after a long disk read would hand the
        // OS thirty-six simultaneous buttons.
        for (int i = 0; i < kNumButtons; ++i)
        {
            if (!wantDown_[i] || stale_[i] <= 0) continue;
            stale_[i] -= frames;
            if (stale_[i] > 0) continue;
            stale_[i] = 0; wantDown_[i] = false; wantUp_[i] = false;
            logf("PANEL  dropped %-8s code %d (machine busy)", kButtons[i].caption, kButtons[i].code);
        }
    }

    void dispatchButtons()
    {
        for (int i = 0; i < kNumButtons; ++i)
        {
            if (wantDown_[i])
            {
                wantDown_[i] = false; stale_[i] = 0; down_[i] = true;
                m_->panel.button(kButtons[i].code, true);
                logf("PANEL  press   %-8s code %d", kButtons[i].caption, kButtons[i].code);
            }
            if (wantUp_[i])
            {
                wantUp_[i] = false;
                if (!down_[i]) continue;
                down_[i] = false;
                m_->panel.button(kButtons[i].code, false);
                logf("PANEL  release %-8s code %d", kButtons[i].caption, kButtons[i].code);
            }
        }
    }

    // ---- the boot script: MIDI IN MODE to POLY -----------------------------------------------
    void stepBootScript(int frames)
    {
        // Read when the script could start, not at boot, so a project's saved setting has landed.
        bool held = false;
        for (int i = 0; i < kNumButtons; ++i) held = held || down_[i] || wantDown_[i];
        const bool was = poly_.running();
        const bool done = poly_.step(m_->panel, (double)frames / (double)sr_, !held, getInt(kMidiCh) > 1);
        if (!was && poly_.running()) logf("POLY   setting MIDI IN MODE");
        if (done) logf("POLY   %s", poly_.ok() ? "set" : "page not found, left as it was");
    }

    // ---- the worker: everything that touches a file ------------------------------------------
    void workerLoop()
    {
        ::mkdir(mpc::contentPath("").c_str(), 0777);
        ::mkdir(mpc::contentPath("Log").c_str(), 0777);
        logPath_ = mpc::contentPath("Log") + "/eps16-log.txt";
        logf("--- EPS16 Plus starting, sample rate %.0f ---", sr_);
        while (!quit_.load(std::memory_order_relaxed))
        {
            const int cmd = want_.exchange(cmNone, std::memory_order_acquire);
            switch (cmd)
            {
                case cmBoot:   doBoot(); break;
                case cmInsert: doInsert(); break;
                case cmEject:  { std::lock_guard<std::mutex> g(machineMx_); if (m_) m_->eject_disk(); setStatus("EJECTED"); break; }
                case cmReset:  { std::lock_guard<std::mutex> g(machineMx_); if (m_) { m_->reset(); poly_.arm(); } setStatus("RESET"); break; }
                case cmName:   nameSelected(); bumpName(); break;
                default: break;
            }
            if (cmd == cmInsert || cmd == cmEject || cmd == cmReset)
            {
                release(kInsert); release(kEject); release(kReset);
            }
            flushDirty();
            drainLog();
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }

    void doBoot()
    {
        setStatus("BOOTING");
        const std::string roms = mpc::contentPath("ROMs");
        std::unique_ptr<Eps16> fresh(new Eps16());
        fresh->panel.eps = true;
        fresh->panel.rack = true;
        fresh->fdc.fast = true;
        fresh->out_rate = sr_;
        fresh->scsi_fitted = getBool(kScsi);
        static const int mb[3] = {1, 2, 4};
        fresh->set_wave_mb(mb[getInt(kWaveMB) % 3]);
        if (!fresh->load_rom_dir(roms))
        {
            setStatus("NO ROM IN Content/ROMs");
            booted_.store(false, std::memory_order_release);
            return;
        }
        fresh->reset();
        // The OS disk: the first .img in the ROMs folder, which is how the stand-alone program
        // boots too - the EPS has no OS of its own, it loads one off a floppy every time.
        std::string os;
        // Prefer a file that looks like an OS disk. Anything else dropped in this folder - an
        // instrument image, say - used to win simply by sorting earlier, and the machine would
        // try to boot it.
        for (const std::string& f : listDisks(roms))
        {
            std::string low = f;
            for (char& c : low) c = (char)std::tolower((unsigned char)c);
            if (low.rfind("os", 0) == 0 || low.find("eps") != std::string::npos) { os = roms + "/" + f; break; }
        }
        if (os.empty()) for (const std::string& f : listDisks(roms)) { os = roms + "/" + f; break; }
        if (!os.empty() && !fresh->insert_disk(os)) setStatus("OS DISK UNREADABLE");
        {
            std::lock_guard<std::mutex> g(machineMx_);
            m_ = std::move(fresh);
            poly_.arm();
        }
        booted_.store(true, std::memory_order_release);
        setStatus(os.empty() ? "NO OS DISK" : "RUNNING");
        nameSelected();
        bumpName();
    }

    void doInsert()
    {
        const std::string dir = mpc::contentPath("Disks");
        const std::vector<std::string> disks = listDisks(dir);
        const int i = getInt(kDisk);
        if (i < 0 || i >= (int)disks.size()) { setStatus("NO DISK THERE"); return; }
        std::string path = dir + "/" + disks[(size_t)i];
        // A single Ensoniq file (.EFE instrument and the rest) is not a disk: put it on a fresh
        // floppy image first, the way you'd copy it onto a disk for the real machine.
        if (efe::is_single_file(path))
        {
            std::string tmp, label;
            const std::string err = efe::make_disk_file({path}, true, "eps16plus-efe", tmp, label);
            if (!err.empty()) { logf("EFE   %s", err.c_str()); setStatus("EFE: CANNOT MAKE DISK"); return; }
            logf("EFE   %s on a floppy", label.c_str());
            path = tmp;
        }
        bool ok = false;
        {
            std::lock_guard<std::mutex> g(machineMx_);
            if (m_) ok = m_->insert_disk(path);
        }
        setStatus(ok ? "DISK IN" : "CANNOT READ IT");
    }

    void nameSelected()
    {
        const std::vector<std::string> disks = listDisks(mpc::contentPath("Disks"));
        const int i = getInt(kDisk);
        std::lock_guard<std::mutex> g(textMx_);
        diskName_ = (i >= 0 && i < (int)disks.size()) ? disks[(size_t)i] : std::string("-");
        if (diskName_.size() > 28) diskName_.resize(28);
    }

    // The screen caches a parameter's text and only asks for it again when the parameter's
    // value changes. formatValue ignores the value and hands back diskName_, so unless this
    // is stepped the browser shows whichever image was selected the first time, for ever.
    // The number itself means nothing; moving is the whole point.
    void bumpName()
    {
        nameVer_ = (nameVer_ + 1) % 100;
        put(kDiskName, (float)nameVer_);
    }

    void setStatus(const char* s) { logf("STATUS %s", s); std::lock_guard<std::mutex> g(textMx_); status_ = s; }

    // ---- state ---------------------------------------------------------------------------------
    static constexpr int kQueue = 64;
    static constexpr int kRing = 256;
    static constexpr int kDirtyWords = (kNumParams + 31) / 32;
    std::atomic<uint32_t> dirty_[kDirtyWords];
    std::atomic<int> notified_{0};
    float lastPut_[kNumParams];
    struct Line { float t = 0.0f; char text[160] = {0}; };
    Line line_[kRing];
    std::atomic<int> lw_{0}, lr_{0}, dropped_{0};
    std::string logPath_;
    std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
    char lastLine_[kCols] = {0};
    long long emulated_ = 0, ran_ = 0;
    int short_ = 0, rate_ = 0, got_ = 0;

    std::unique_ptr<Eps16> m_;
    BootPoly poly_;                       // with the machine, under machineMx_
    std::mutex machineMx_, textMx_;
    std::thread worker_;
    std::atomic<bool> quit_{false}, booted_{false}, selfWrite_{false};
    std::atomic<bool> latch_{false};      // RECORD held down
    int nameVer_ = 0;
    unsigned blink_ = 0;                  // refresh counter, for lamps the machine blinks
    bool recDown_ = false;
    std::atomic<int> want_{cmNone};
    std::string status_ = "STARTING", diskName_ = "-";

    uint8_t queue_[kQueue] = {0};
    std::atomic<int> write_{0}, read_{0};
    int  holdFor_[kNumButtons] = {0};
    int  stale_[kNumButtons]   = {0};
    bool wantDown_[kNumButtons] = {false};
    bool wantUp_[kNumButtons]   = {false};
    bool down_[kNumButtons]     = {false};

    std::vector<float> scratch_[2];
    Smoother vol_;
    float sr_ = 44100.0f;
    int acc_ = 0;
};

MPC_PLUGIN_ENTRY(EPS16Plus)
