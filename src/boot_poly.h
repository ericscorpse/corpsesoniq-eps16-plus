// Boot script: puts MIDI IN MODE on POLY once the EPS operating system is up.
//
// The EPS boots in MULTI, where every instrument answers on its own MIDI channel, so pads sent on
// one channel only ever reach one instrument. In POLY they play whichever instrument is selected.
// The setting lives in the machine's RAM and is lost at every power-up, so it has to be made
// again on every boot.
//
// It presses the same buttons a person would - EDIT, SYSTEM-MIDI, RIGHT to the page, DOWN to the
// value - but reads the display after each one instead of counting. Counting is not safe: one of
// the pages on the way (FX SEND BUS2 / 3) has two fields and can swallow a press.
//
// Runs on the audio thread with the machine: no allocation, no files, no locks.
//
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "panel.h"
#include <cstring>

class BootPoly
{
public:
    enum State { Idle, WaitOs, Edit, System, Seek, Set, HomeLoad, HomeInst };

    void arm() { state_ = WaitOs; key_ = -1; down_ = false; t_ = 0.0; quiet_ = 0.0; tries_ = 0; ok_ = false; sawOs_ = false; last_[0] = 0; }

    // True while it is pressing buttons, when the player's own presses must be kept off the panel.
    bool running() const { return state_ > WaitOs; }
    bool ok() const { return ok_; }

    // Call once per block. `mayStart` is false while the player has a button held;
    // `leave` means the machine is to stay as it booted, decided once, when the OS is ready.
    // Returns true on the call where the script finishes.
    bool step(Panel& p, double seconds, bool mayStart, bool leave = false)
    {
        if (state_ == Idle) return false;
        if (std::memcmp(p.disp, last_, sizeof last_) != 0) { std::memcpy(last_, p.disp, sizeof last_); quiet_ = 0.0; }
        else quiet_ += seconds;

        if (state_ == WaitOs)
        {
            // The boot ROM leaves all eight yellow lamps lit; the OS puts them out when it starts.
            // Until then (no OS disk, still loading) there is nothing to press buttons on.
            int lit = 0;
            for (int i = 8; i < 16; ++i) lit += p.ind[i] == 1 ? 1 : 0;
            if (lit < 8) sawOs_ = true;
            if (sawOs_ && quiet_ >= 0.5 && !blank())
            {
                if (leave) state_ = Idle;
                else if (mayStart) { state_ = Edit; press(p, kEdit); }
            }
            return false;
        }

        // A press in progress: hold it, let go, then wait for the display to finish drawing.
        t_ += seconds;
        if (down_)
        {
            if (t_ >= 0.05) { p.button(key_, false); down_ = false; t_ = 0.0; quiet_ = 0.0; }
            return false;
        }
        if (t_ < 2.0 && (t_ < 0.08 || quiet_ < 0.06 || blank())) return false;

        switch (state_)
        {
            case Edit:   state_ = System; press(p, kSystem); break;
            case System: state_ = Seek; tries_ = 0;                      // fall through
            case Seek:
                if (starts("MIDI IN MODE=")) { state_ = Set; tries_ = 0; }
                else if (++tries_ > 30)      { state_ = HomeLoad; press(p, kLoad); break; }
                else                         { press(p, kRight); break; }
                                                                         // fall through
            case Set:
                if (starts("MIDI IN MODE=POLY")) ok_ = true;
                if (ok_ || ++tries_ > 6) { state_ = HomeLoad; press(p, kLoad); }
                else press(p, kDown);
                break;
            case HomeLoad: state_ = HomeInst; press(p, kInst); break;    // back to where it booted
            case HomeInst: state_ = Idle; key_ = -1; return true;
            default: break;
        }
        return false;
    }

private:
    enum { kEdit = 5, kSystem = 27, kRight = 17, kDown = 11, kLoad = 26, kInst = 15 };

    void press(Panel& p, int code) { key_ = code; down_ = true; t_ = 0.0; p.button(code, true); }
    bool starts(const char* s) const { return std::strncmp(last_, s, std::strlen(s)) == 0; }
    bool blank() const { for (char c : last_) if (c != ' ') return false; return true; }

    State  state_ = Idle;
    int    key_ = -1, tries_ = 0;
    bool   down_ = false, ok_ = false, sawOs_ = false;
    double t_ = 0.0, quiet_ = 0.0;
    char   last_[Panel::COLS] = {0};
};
