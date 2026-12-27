// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <cstring>
#include "packfile.h"

static unsigned Read32(const Bytes& b, size_t at)
{
    unsigned v = 0;
    if (at <= b.size() && b.size() - at >= 4) memcpy(&v, &b[at], 4);
    return v;
}

static unsigned Read16(const Bytes& b, size_t at)
{
    return at < b.size() && b.size() - at >= 2 ? b[at] | b[at + 1] << 8 : 0;
}

static bool Fits(const Bytes& b, size_t at, size_t length)
{
    return at <= b.size() && length <= b.size() - at;
}

// Deflate (RFC 1951) in a zlib wrapper (RFC 1950). The checksum is not checked.
namespace {
struct Bits {
    const unsigned char* data;
    size_t   length, at;
    unsigned held;
    int      count;
    bool     bad;

    int Take(int n)
    {
        while (count < n) {
            if (at >= length) { bad = true; return 0; }
            held |= (unsigned)data[at++] << count;
            count += 8;
        }
        const int v = (int)(held & ((1u << n) - 1));
        held >>= n;
        count -= n;
        return v;
    }
};

struct Codes {
    unsigned short number[16]; // how many codes of each length
    unsigned short symbol[288];

    // False if there are more codes than the lengths allow.
    bool Build(const unsigned char* lengths, int n)
    {
        memset(number, 0, sizeof(number));
        for (int i = 0; i < n; ++i) ++number[lengths[i]];
        number[0] = 0;
        int left = 1;
        for (int i = 1; i < 16; ++i)
            if ((left = left * 2 - number[i]) < 0) return false;
        unsigned short next[16] = {};
        for (int i = 1; i < 15; ++i) next[i + 1] = next[i] + number[i];
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[next[lengths[i]]++] = (unsigned short)i;
        return true;
    }

    int Read(Bits& in) const
    {
        int code = 0, first = 0, index = 0;
        for (int i = 1; i < 16; ++i) {
            code |= in.Take(1);
            if (in.bad) return -1;
            if (code - number[i] < first) return symbol[index + (code - first)];
            index += number[i];
            first = (first + number[i]) << 1;
            code <<= 1;
        }
        return -1;
    }
};
}

static bool ReadCodes(Bits& in, Codes& literals, Codes& distances)
{
    static const unsigned char ORDER[19] =
        { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    const int nl = in.Take(5) + 257, nd = in.Take(5) + 1, nc = in.Take(4) + 4;
    if (nl > 286 || nd > 30) return false;
    unsigned char lengths[286 + 30] = {}, small[19] = {};
    for (int i = 0; i < nc; ++i) small[ORDER[i]] = (unsigned char)in.Take(3);
    Codes codes;
    if (!codes.Build(small, 19)) return false;
    for (int i = 0; i < nl + nd;) {
        const int s = codes.Read(in);
        if (s < 0) return false;
        if (s < 16) { lengths[i++] = (unsigned char)s; continue; }
        if (s == 16 && !i) return false;
        const unsigned char value = s == 16 ? lengths[i - 1] : 0;
        int repeat = s == 16 ? 3 + in.Take(2) : s == 17 ? 3 + in.Take(3) : 11 + in.Take(7);
        if (i + repeat > nl + nd) return false;
        while (repeat--) lengths[i++] = value;
    }
    return literals.Build(lengths, nl) && distances.Build(lengths + nl, nd) && !in.bad;
}

bool Inflate(const unsigned char* data, size_t length, size_t size, Bytes& out)
{
    static const unsigned short LENGTH[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23,
        27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const unsigned char LENGTH_BITS[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2,
        2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const unsigned short DISTANCE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97,
        129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };

    out.clear();
    if (length < 2 || (data[0] & 15) != 8 || (data[0] << 8 | data[1]) % 31 || data[1] & 32) return false;
    out.reserve(size);
    Bits in = { data, length, 2, 0, 0, false };
    for (bool last = false; !last && out.size() < size;) {
        last = in.Take(1) != 0;
        const int type = in.Take(2);
        if (in.bad || type == 3) return false;
        if (type == 0) {
            in.held = 0;
            in.count = 0;
            if (length - in.at < 4) return false;
            const size_t n = data[in.at] | data[in.at + 1] << 8;
            const size_t check = data[in.at + 2] | data[in.at + 3] << 8;
            in.at += 4;
            if ((n ^ check) != 0xFFFF || length - in.at < n) return false;
            const size_t use = n < size - out.size() ? n : size - out.size();
            out.insert(out.end(), data + in.at, data + in.at + use);
            in.at += n;
            continue;
        }
        Codes literals, distances;
        if (type == 1) {
            unsigned char lengths[288];
            for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            literals.Build(lengths, 288);
            memset(lengths, 5, 30);
            distances.Build(lengths, 30);
        } else if (!ReadCodes(in, literals, distances)) {
            return false;
        }
        while (out.size() < size) {
            int s = literals.Read(in);
            if (s < 0) return false;
            if (s < 256) { out.push_back((unsigned char)s); continue; }
            if (s == 256) break;
            if ((s -= 257) >= 29) return false;
            size_t n = LENGTH[s] + in.Take(LENGTH_BITS[s]);
            const int d = distances.Read(in);
            if (d < 0 || d >= 30) return false;
            const size_t back = DISTANCE[d] + in.Take(d < 2 ? 0 : d / 2 - 1);
            if (in.bad || back > out.size()) return false;
            for (; n && out.size() < size; --n) {
                const unsigned char copy = out[out.size() - back];
                out.push_back(copy);
            }
        }
    }
    return out.size() == size;
}

// Finds a file in the archive and unpacks its first `need` bytes, or all if 0.
static bool ReadFile(const Bytes& archive, const std::string& name, size_t need, Bytes& out)
{
    static const size_t SECTOR = 2048, ENTRY = 24, LIMIT = 64 << 20;
    if (Read32(archive, 0) != 0x51890ACE || Read32(archive, 4) != 6) return false;
    const unsigned flags = Read32(archive, 332), count = Read32(archive, 340);
    const size_t entriesSize = Read32(archive, 348), namesSize = Read32(archive, 352);
    const bool packed = (flags & 1) != 0;
    if (flags & 2 || count > 100000 || entriesSize != count * ENTRY) return false; // 2 = one solid stream
    if (!Fits(archive, SECTOR, entriesSize)) return false;
    const auto round = [](size_t n) { return (n + SECTOR - 1) / SECTOR * SECTOR; };
    const size_t names = SECTOR + round(entriesSize);
    if (!Fits(archive, names, namesSize)) return false;
    const size_t data = names + round(namesSize);
    size_t at = data;

    // The entries hold unpacked positions; packed files simply follow each other.
    for (unsigned i = 0; i < count; ++i) {
        const size_t e = SECTOR + i * ENTRY;
        const size_t nameAt = Read32(archive, e), size = Read32(archive, e + 12);
        const unsigned packedSize = Read32(archive, e + 16);
        const bool plain = !packed || packedSize == 0xFFFFFFFF;
        const size_t stored = plain ? size : packedSize;
        if (!packed) at = data + Read32(archive, e + 8);
        if (!Fits(archive, at, stored)) return false;
        if (nameAt < namesSize && namesSize - nameAt > name.size()
            && memcmp(&archive[names + nameAt], name.c_str(), name.size() + 1) == 0) {
            if (!need) need = size;
            if (need > size || need > LIMIT || !stored) return false;
            if (!plain) return Inflate(&archive[at], stored, need, out);
            out.assign(archive.begin() + at, archive.begin() + at + need);
            return true;
        }
        at += round(stored);
    }
    return false;
}

bool ReadPicture(const Bytes& archive, const std::string& sheet, const std::string& picture,
                 Picture& out)
{
    const size_t HEADER = 24, ENTRY = 72;
    const unsigned BGRA = 0x197;
    Bytes info;
    if (!ReadFile(archive, sheet + ".cpeg_pc", 0, info)) return false;
    if (Read32(info, 0) != 0x564B4547 || Read32(info, 4) != 13) return false; // "GEKV"
    const unsigned count = Read16(info, 16);
    size_t name = HEADER + count * ENTRY;
    for (unsigned i = 0; i < count; ++i) {
        if (name >= info.size()) return false;
        const void* end = memchr(&info[name], 0, info.size() - name);
        if (!end) return false;
        const char* text = (const char*)&info[name];
        if (picture != text) { name += strlen(text) + 1; continue; }

        const size_t e = HEADER + i * ENTRY;
        const size_t start = Read32(info, e);
        out.width = Read16(info, e + 8);
        out.height = Read16(info, e + 10);
        const size_t size = (size_t)out.width * out.height * 4;
        if (Read16(info, e + 12) != BGRA || !size || out.width > 4096 || out.height > 4096
            || start > (64 << 20)) return false;
        Bytes data;
        if (!ReadFile(archive, sheet + ".gpeg_pc", start + size, data)) return false;
        out.pixels.assign(data.begin() + start, data.end());
        return true;
    }
    return false;
}
