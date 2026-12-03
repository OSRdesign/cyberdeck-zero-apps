/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the fragmented MP4 repair (see fmp4_repair.hpp).
 */
#include "fmp4_repair.hpp"

#include "scenes/fileops.hpp"

#include <fcntl.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace vhs {
namespace {

struct Box {
    std::uint64_t start = 0, size = 0;
    char type[5] = {0, 0, 0, 0, 0};
    bool header_ok = false;
};

bool printable(const char *t)
{
    for (int i = 0; i < 4; ++i)
        if (static_cast<unsigned char>(t[i]) < 0x20 || static_cast<unsigned char>(t[i]) > 0x7e) return false;
    return true;
}

/* The box at `at`: its size and type, header_ok false when the header itself is cut or not a box. */
Box read_box(FileOps &ops, int fd, std::uint64_t at, std::uint64_t file_size)
{
    Box b;
    b.start = at;
    unsigned char h[16];
    if (at + 8 > file_size) return b;
    if (ops.pread(fd, h, 8, at) != 8) return b;
    std::uint64_t size = (static_cast<std::uint64_t>(h[0]) << 24) | (static_cast<std::uint64_t>(h[1]) << 16) |
                         (static_cast<std::uint64_t>(h[2]) << 8) | h[3];
    std::memcpy(b.type, h + 4, 4);
    if (!printable(b.type)) return b;
    if (size == 1) { /* a 64-bit size */
        if (at + 16 > file_size || ops.pread(fd, h + 8, 8, at + 8) != 8) return b;
        size = 0;
        for (int i = 0; i < 8; ++i) size = (size << 8) | h[8 + i];
    } else if (size == 0) { /* to the end of the file: not what VHS writes; treat as the rest of the file */
        size = file_size - at;
    }
    if (size < 8) return b;
    b.size = size;
    b.header_ok = true;
    return b;
}

} // namespace

Fmp4Scan fmp4_scan(FileOps &ops, const std::string &path)
{
    Fmp4Scan r;
    StatInfo st;
    if (ops.stat(path, st) != 0) {
        r.error = "missing";
        return r;
    }
    r.size = st.size;
    const int fd = ops.open(path, O_RDONLY, 0);
    if (fd < 0) {
        r.error = "cannot be opened";
        return r;
    }
    bool have_ftyp = false;
    bool pending_moof = false;
    std::uint64_t pos = 0;
    while (pos < r.size) {
        const Box b = read_box(ops, fd, pos, r.size);
        if (!b.header_ok || pos + b.size > r.size) break; /* a cut or damaged box: the rest is not saved */
        const bool moof = std::strcmp(b.type, "moof") == 0, mdat = std::strcmp(b.type, "mdat") == 0;
        if (!have_ftyp) {
            if (std::strcmp(b.type, "ftyp") != 0) break; /* not an MP4 */
            have_ftyp = true;
            pos += b.size;
            continue;
        }
        if (moof) {
            if (!r.has_moov) break;
            pending_moof = true;
            pos += b.size;
            continue;
        }
        if (mdat && pending_moof) {
            pending_moof = false;
            ++r.fragments;
            pos += b.size;
            r.good_end = pos;
            continue;
        }
        if (pending_moof) break; /* a moof must be followed by its mdat */
        if (std::strcmp(b.type, "moov") == 0) r.has_moov = true;
        pos += b.size;
        if (r.has_moov) r.good_end = pos;
    }
    ops.close(fd);
    r.ok = have_ftyp && r.has_moov && r.fragments > 0;
    if (!r.ok && r.error.empty()) r.error = !have_ftyp ? "not an MP4" : !r.has_moov ? "no header (cut before the first fragment)" : "no complete fragment";
    return r;
}

bool fmp4_has_avcc(FileOps &ops, const std::string &path, int *size)
{
    if (size) *size = 0;
    StatInfo st;
    if (ops.stat(path, st) != 0) return false;
    const int fd = ops.open(path, O_RDONLY, 0);
    if (fd < 0) return false;
    bool found = false;
    std::uint64_t pos = 0;
    while (pos < st.size) {
        const Box b = read_box(ops, fd, pos, st.size);
        if (!b.header_ok || pos + b.size > st.size) break;
        if (std::strcmp(b.type, "moov") == 0) {
            std::vector<unsigned char> buf(static_cast<std::size_t>(std::min<std::uint64_t>(b.size, 1u << 20)));
            const ssize_t n = ops.pread(fd, buf.data(), buf.size(), pos);
            for (ssize_t i = 4; n > 8 && i + 4 <= n; ++i) {
                if (std::memcmp(&buf[static_cast<std::size_t>(i)], "avcC", 4) != 0) continue;
                const int len = (buf[static_cast<std::size_t>(i) - 4] << 24) | (buf[static_cast<std::size_t>(i) - 3] << 16) |
                                (buf[static_cast<std::size_t>(i) - 2] << 8) | buf[static_cast<std::size_t>(i) - 1];
                if (size) *size = len;
                found = len >= 8 + 7 + 3; /* the record's 6 bytes, an SPS count, and at least one NAL: the 8-byte box is empty */
                break;
            }
            break;
        }
        pos += b.size;
    }
    ops.close(fd);
    return found;
}

Fmp4Scan fmp4_trim(FileOps &ops, const std::string &path)
{
    Fmp4Scan r = fmp4_scan(ops, path);
    if (!r.ok) return r;
    if (r.good_end < r.size) {
        const int fd = ops.open(path, O_WRONLY, 0);
        if (fd < 0 || ops.ftruncate(fd, r.good_end) != 0) {
            if (fd >= 0) ops.close(fd);
            r.ok = false;
            r.error = "cannot be trimmed";
            return r;
        }
        ops.fsync(fd);
        ops.close(fd);
    }
    return r;
}

} // namespace vhs
