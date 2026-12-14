/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0: the pure texts of the Edit and Merge flows (see edit_flow.hpp).
 */
#include "edit_flow.hpp"

#include "drives/copy.hpp"
#include "edit/texts.hpp"
#include "record/disk_guard.hpp"
#include "scenes/naming.hpp"

#include <cstdio>

namespace vhs {

std::string edit_save_summary(int pieces, std::int64_t kept_ms, std::uint64_t bytes, bool replace)
{
    const std::string n = std::to_string(pieces) + (pieces == 1 ? " scene" : " scenes");
    const std::string rest = kept_time_text(kept_ms) + ", about " + bytes_text(bytes);
    if (replace) return "Replaces the original: " + n + ", " + rest;
    return std::to_string(pieces) + (pieces == 1 ? " new scene, " : " new scenes, ") + rest;
}

std::string save_progress_title(bool merge, bool checking, int n, int of)
{
    const std::string head = checking ? kSaveChecking : merge ? kSaveMerging : kSaveSaving;
    if (of <= 1 && !merge) return head;
    return head + " " + std::to_string(n) + " of " + std::to_string(of);
}

std::string save_progress_line(std::uint64_t done, std::uint64_t total, std::int64_t eta_s)
{
    CopyStatus s;
    s.running = true;
    s.bytes = done;
    s.total = total;
    s.eta_s = eta_s;
    return copy_progress_text(s);
}

std::string merge_parts_note(std::uint64_t bytes, std::uint64_t split_bytes)
{
    const std::uint64_t margin = 16ull << 20;
    if (split_bytes == 0 || split_bytes <= margin || bytes + margin <= split_bytes) return "";
    const std::uint64_t per = split_bytes - margin;
    const std::uint64_t parts = (bytes + per - 1) / per;
    if (parts < 2) return "";
    char size[32];
    if (split_bytes % (1ull << 30) == 0) std::snprintf(size, sizeof size, "%llu GiB", static_cast<unsigned long long>(split_bytes >> 30));
    else std::snprintf(size, sizeof size, "%llu MiB", static_cast<unsigned long long>(split_bytes >> 20));
    return "Written in " + std::to_string(parts) + " parts of " + size + ".";
}

std::string merge_delete_title(int n)
{
    return "Delete the " + std::to_string(n) + (n == 1 ? " original scene?" : " original scenes?");
}

std::string scene_short_name(const std::string &name)
{
    SceneName sn;
    if (parse_scene_name(name, sn)) {
        char num[16];
        std::snprintf(num, sizeof num, "%03d", sn.number);
        return sn.prefix + "_" + num;
    }
    const std::size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

std::string edit_done_text(CommitMode mode, int results)
{
    if (mode == CommitMode::ReplaceOriginal) {
        if (results <= 1) return std::string(kEditReplaced) + ".";
        return std::string(kEditReplaced) + " by " + std::to_string(results) + " scenes.";
    }
    return std::string(kEditSavedNew) + std::to_string(results) + (results == 1 ? " new scene." : " new scenes.");
}

std::string edit_box_new_text(int pieces, std::int64_t kept_ms, std::uint64_t bytes)
{
    return edit_save_summary(pieces, kept_ms, bytes, false) + "." + kSaveOriginalStays;
}

std::string edit_replace_note(int pieces)
{
    return pieces <= 1 ? kSaveReplaceOne : kSaveReplaceNote;
}

std::string edit_replace_text(const std::string &title)
{
    return (title.empty() ? std::string("The scene") : title) + " will be replaced by the edited scene. " + kEditReplaceText;
}

std::string edit_leave_text(int pieces)
{
    std::string t = kEditLeaveText;
    if (pieces > 0) t += " " + std::to_string(pieces) + (pieces == 1 ? " piece was not saved." : " pieces were not saved.");
    return t;
}

std::string merge_done_text(int scenes, const std::string &result_name, int kept_locked)
{
    std::string t = std::string(kMergeDone) + std::to_string(scenes) + " scenes into " + scene_short_name(result_name) + ".";
    if (kept_locked > 0) t += " " + std::to_string(kept_locked) + (kept_locked == 1 ? kMergeLockedStays : kMergeLockedStay);
    return t;
}

MergeBoxWords merge_box_words(const SaveView &v)
{
    MergeBoxWords w;
    const int n = v.scenes;
    w.title = std::string(kMergeTitle) + " " + std::to_string(n) + kMergeBoxScenes;
    w.summary = std::string(kMergeNewScene) + v.name + "\n" + kMergeLength + v.length + kMergeAbout + v.size + ".";
    if (!v.parts_note.empty()) w.summary += "\n" + v.parts_note;
    w.keep_text = (n == 2 ? std::string(kMergeKeepBoth) : "The " + std::to_string(n) + kMergeKeepAll) + kMergeDefault;
    if (n > 0 && v.locked >= n) {
        w.delete_ok = false;
        w.delete_text = kMergeAllLocked;
    } else if (v.locked > 0) {
        w.delete_text = std::string(kMergeAsksAgain) + std::to_string(v.locked) + (v.locked == 1 ? kMergeLockedStays : kMergeLockedStay);
    } else {
        w.delete_text = std::string(kMergeAsksAgain) + kMergeLockedAlways;
    }
    return w;
}

std::string merge_row_line(const MergeRowState &s)
{
    if (s.available) return "";
    if (s.pending) return kMergeUnknown;
    const std::string pre = kMergeNotAvailable;
    std::string t = s.reason;
    if (t.compare(0, pre.size(), pre) != 0) t = pre + t;
    /* "Different size: ..." -> "different size: ..." (a word, not "H.264 ...") */
    const std::size_t i = pre.size();
    if (t.size() > i + 1 && t[i] >= 'A' && t[i] <= 'Z' && t[i + 1] >= 'a' && t[i + 1] <= 'z') t[i] = static_cast<char>(t[i] - 'A' + 'a');
    return t;
}

} // namespace vhs
