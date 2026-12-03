/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a): the repair of a fragmented MP4 scene cut by a power pull or a crash (plan 062 3.3: "an fMP4 trimmed to
 * its last complete fragment"). The recorder writes the header (ftyp, moov: no samples) and then one moof + mdat pair per
 * fragment, so a cut leaves every complete pair playable and, at most, one partial box at the end. fmp4_scan() walks the
 * top-level boxes with positional reads (no FFmpeg); fmp4_trim() cuts the file at the end of the last complete fragment.
 * A file with no complete moov (the cut came before the first fragment: the moov is written with it) has nothing to save.
 * LVGL-free.
 */
#pragma once

#include <cstdint>
#include <string>

namespace vhs {

class FileOps;

struct Fmp4Scan {
    bool ok = false;                 /* ftyp, a complete moov and at least one complete fragment */
    std::uint64_t size = 0;          /* the file */
    std::uint64_t good_end = 0;      /* the end of the last complete unit (moov, or a moof + mdat pair) */
    int fragments = 0;               /* complete moof + mdat pairs */
    bool has_moov = false;
    std::string error;
};

Fmp4Scan fmp4_scan(FileOps &ops, const std::string &path);
/* Cuts the file to good_end when it ends in a partial box (fsync'd). ok when the file now holds a playable fMP4. */
Fmp4Scan fmp4_trim(FileOps &ops, const std::string &path);
/* The file's moov holds an avcC box with the SPS and PPS (more than its 8 bytes of header and the 7 of the record's own); `size`
 * (may be null) receives the box's size. False for a file with no moov, no avcC, or an empty one: such a file is not playable. */
bool fmp4_has_avcc(FileOps &ops, const std::string &path, int *size = nullptr);

} // namespace vhs
