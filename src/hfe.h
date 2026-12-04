// HxC floppy emulator images (.hfe) -> the flat sector image the WD1772 already serves.
//
// An .hfe does not hold sectors. It holds the magnetic bitstream of each track as the drive
// head would see it, so the sectors have to be recovered the way a real controller recovers
// them: find the sync marks, decode the MFM cells, check the CRCs. That is what this does.
//
// Layout of a v1 file ("HXCPICFE"):
//   0   8   signature
//   8   1   format revision
//   9   1   tracks
//   10  1   sides
//   11  1   track encoding (0 = ISO/IBM MFM)
//   12  2   bit rate, kbit/s, little endian
//   14  2   RPM
//   16  1   interface mode
//   17  1   unused
//   18  2   offset of the track table, in 512-byte blocks
//   20  1   write allowed
// The track table holds one 4-byte entry per track: offset in 512-byte blocks, then the
// length in bytes of the two sides together. The track data itself alternates 256 bytes of
// side 0 with 256 bytes of side 1, and the bits inside every byte run least significant
// first - the order they came off the head.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace hfe {

inline bool isHfe(const std::vector<uint8_t>& d)
{
    return d.size() >= 512 && (std::memcmp(d.data(), "HXCPICFE", 8) == 0 ||
                               std::memcmp(d.data(), "HXCHFEV3", 8) == 0);
}

inline uint16_t crc16(const uint8_t* p, size_t n, uint16_t crc = 0xffff)
{
    while (n-- > 0)
    {
        crc ^= (uint16_t)(*p++) << 8;
        for (int i = 0; i < 8; ++i) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

// One side of one track, as a flat array of MFM cells.
struct Bits
{
    std::vector<uint8_t> b;                       // one cell per entry, 0 or 1
    size_t size() const { return b.size(); }
    int at(size_t i) const { return b[i % b.size()]; }   // tracks are a loop, so wrap

    // A sync mark is sixteen cells; everything else is read as eight data cells paired with
    // eight clock cells, data second.
    uint16_t raw16(size_t pos) const
    {
        uint16_t v = 0;
        for (int i = 0; i < 16; ++i) v = (uint16_t)((v << 1) | at(pos + (size_t)i));
        return v;
    }
    uint8_t byteAt(size_t pos) const
    {
        uint8_t v = 0;
        for (int i = 0; i < 8; ++i) v = (uint8_t)((v << 1) | at(pos + (size_t)(i * 2 + 1)));
        return v;
    }
};

// Pull one side of one track out of the interleaved 256-byte blocks.
inline void sideBits(const std::vector<uint8_t>& d, size_t off, size_t len, int side, Bits& out)
{
    out.b.clear();
    out.b.reserve(len * 4);
    for (size_t blk = 0; blk * 512 < len; ++blk)
    {
        const size_t base = off + blk * 512 + (size_t)side * 256;
        size_t n = 256;
        const size_t remain = len - blk * 512;
        if (remain < 512) n = remain > 256 ? (side == 0 ? 256 : remain - 256) : (side == 0 ? remain : 0);
        for (size_t i = 0; i < n; ++i)
        {
            if (base + i >= d.size()) return;
            const uint8_t by = d[base + i];
            for (int bit = 0; bit < 8; ++bit) out.b.push_back((uint8_t)((by >> bit) & 1));   // LSB first
        }
    }
}

struct Sector { int cyl = 0, head = 0, sec = 0, size = 0; std::vector<uint8_t> data; };

// Walk one side's bitstream and pull out every sector whose CRCs check out.
inline void readSide(const Bits& t, int side, std::vector<Sector>& out, int& badCrc)
{
    if (t.size() < 64) return;
    const size_t n = t.size();
    for (size_t pos = 0; pos < n; ++pos)
    {
        if (t.raw16(pos) != 0x4489) continue;            // the A1 sync, with its clock bit missing
        size_t p = pos;
        int syncs = 0;
        while (syncs < 4 && t.raw16(p) == 0x4489) { ++syncs; p += 16; }
        if (syncs < 3) continue;
        const uint8_t mark = t.byteAt(p);
        p += 16;

        if (mark == 0xfe)                                 // sector header
        {
            uint8_t h[6];
            for (int i = 0; i < 6; ++i) h[i] = t.byteAt(p + (size_t)i * 16);
            uint8_t crcbuf[9] = { 0xa1, 0xa1, 0xa1, 0xfe, h[0], h[1], h[2], h[3] };
            const uint16_t want = (uint16_t)((h[4] << 8) | h[5]);
            if (crc16(crcbuf, 8) != want) { ++badCrc; continue; }
            Sector s;
            s.cyl = h[0]; s.head = h[1]; s.sec = h[2];
            s.size = 128 << (h[3] & 7);
            // The data field follows within a gap of a few dozen bytes.
            size_t q = p + 6 * 16;
            for (int guard = 0; guard < 80 * 16; ++guard, ++q)
            {
                if (t.raw16(q) != 0x4489) continue;
                size_t r = q; int s2 = 0;
                while (s2 < 4 && t.raw16(r) == 0x4489) { ++s2; r += 16; }
                if (s2 < 3) continue;
                const uint8_t dm = t.byteAt(r);
                if (dm != 0xfb && dm != 0xf8) break;      // another header: this sector has no data
                r += 16;
                std::vector<uint8_t> body((size_t)s.size + 2);
                for (size_t i = 0; i < body.size(); ++i) body[i] = t.byteAt(r + i * 16);
                std::vector<uint8_t> chk; chk.reserve(body.size() + 4);
                chk.push_back(0xa1); chk.push_back(0xa1); chk.push_back(0xa1); chk.push_back(dm);
                chk.insert(chk.end(), body.begin(), body.end() - 2);
                const uint16_t w2 = (uint16_t)((body[body.size() - 2] << 8) | body[body.size() - 1]);
                if (crc16(chk.data(), chk.size()) != w2) { ++badCrc; break; }
                s.data.assign(body.begin(), body.end() - 2);
                s.head = side;                            // trust where we found it, not the header
                out.push_back(s);
                break;
            }
        }
    }
}

// Decode a whole image. Returns false and fills `err` when the file is not usable.
inline bool decode(const std::vector<uint8_t>& d, std::vector<uint8_t>& out, std::string& err)
{
    out.clear();
    if (!isHfe(d)) { err = "not an HFE image"; return false; }
    if (std::memcmp(d.data(), "HXCHFEV3", 8) == 0)
    {
        err = "HFE v3 images are not supported - re-save as HFE v1";
        return false;
    }
    const int tracks = d[9];
    const int sides  = d[10];
    const int enc    = d[11];
    if (tracks <= 0 || tracks > 90 || sides < 1 || sides > 2) { err = "odd HFE geometry"; return false; }
    if (enc != 0 && enc != 0xff) { err = "only ISO/IBM MFM HFE images are supported"; return false; }
    const size_t lut = (size_t)(d[18] | (d[19] << 8)) * 512;
    if (lut + (size_t)tracks * 4 > d.size()) { err = "HFE track table is past the end of the file"; return false; }

    std::vector<Sector> all;
    int badCrc = 0;
    for (int tr = 0; tr < tracks; ++tr)
    {
        const size_t e = lut + (size_t)tr * 4;
        const size_t off = (size_t)(d[e] | (d[e + 1] << 8)) * 512;
        const size_t len = (size_t)(d[e + 2] | (d[e + 3] << 8));
        if (off >= d.size() || len == 0) continue;
        for (int side = 0; side < sides; ++side)
        {
            Bits b; sideBits(d, off, len, side, b);
            std::vector<Sector> got;
            readSide(b, side, got, badCrc);
            for (Sector& s : got) { s.cyl = tr; all.push_back(std::move(s)); }
        }
    }
    if (all.empty()) { err = "no readable sectors in the HFE image"; return false; }

    // Work the geometry out from what was actually on the disk rather than assuming it.
    int minSec = 255, maxSec = 0, ssize = 0, maxCyl = 0, maxHead = 0;
    for (const Sector& s : all)
    {
        if (s.sec < minSec) minSec = s.sec;
        if (s.sec > maxSec) maxSec = s.sec;
        if (s.cyl > maxCyl) maxCyl = s.cyl;
        if (s.head > maxHead) maxHead = s.head;
        if (s.size > ssize) ssize = s.size;
    }
    const int spt = maxSec - minSec + 1;
    const int nh  = maxHead + 1;
    const int nt  = maxCyl + 1;
    if (spt <= 0 || spt > 32 || ssize <= 0) { err = "could not work out the HFE sector layout"; return false; }

    out.assign((size_t)nt * nh * spt * ssize, 0);
    size_t placed = 0;
    for (const Sector& s : all)
    {
        if ((int)s.data.size() != ssize) continue;
        const size_t idx = (((size_t)s.cyl * nh + (size_t)s.head) * (size_t)spt + (size_t)(s.sec - minSec)) * (size_t)ssize;
        if (idx + (size_t)ssize > out.size()) continue;
        std::memcpy(&out[idx], s.data.data(), (size_t)ssize);
        ++placed;
    }
    const size_t want = (size_t)nt * nh * spt;
    if (placed * 10 < want * 9)        // more than a tenth of the disk missing: say so
    {
        char buf[128];
        std::snprintf(buf, sizeof buf, "HFE unreadable: %zu of %zu sectors, %d CRC errors", placed, want, badCrc);
        err = buf;
        return false;
    }
    return true;
}

}  // namespace hfe
