/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0: the pure plan of Edit and Merge (see plan.hpp).
 */
#include "plan.hpp"

#include "convert/targets.hpp"
#include "edit/texts.hpp"
#include "record/disk_guard.hpp"
#include "scenes/index.hpp"
#include "scenes/naming.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace vhs {
namespace {

std::string lower_ext_of(const std::string &name)
{
    const std::size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return "";
    std::string e = name.substr(dot + 1);
    for (char &c : e) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return e;
}

std::int64_t ceil_div(std::int64_t a, std::int64_t b)
{
    /* a >= 0, b > 0 */
    return (a + b - 1) / b;
}

} // namespace

const char *source_kind_name(SourceKind k)
{
    switch (k) {
    case SourceKind::MjpegMkv: return "mjpeg-mkv";
    case SourceKind::H264Mp4: return "h264-mp4";
    case SourceKind::ConvertedMp4: return "converted-mp4";
    case SourceKind::TimelapseMkv: return "timelapse-mkv";
    case SourceKind::Unsupported: break;
    }
    return "unsupported";
}

SourceKind classify_source(const std::string &codec, const std::string &ext, bool converted_tag, int tl_frames)
{
    if (codec == "MJPEG" && ext == "mkv") return tl_frames > 0 ? SourceKind::TimelapseMkv : SourceKind::MjpegMkv;
    if (codec == "H.264" && ext == "mp4") return converted_tag ? SourceKind::ConvertedMp4 : SourceKind::H264Mp4;
    /* H.265 and AV1 copies: refused until a test shows they have no reordered frames (report 065 1.3) */
    return SourceKind::Unsupported;
}

SourceFacts source_facts(const SceneEntry &e, bool in_queue)
{
    SourceFacts f;
    f.name = e.name;
    f.ext = lower_ext_of(e.name);
    f.codec = e.meta.ok ? e.meta.codec : std::string();
    f.w = e.meta.w;
    f.h = e.meta.h;
    const bool converted = e.parsed && !tag_codec(e.sn.tag).empty();
    f.kind = e.kind == SceneKind::Movie && e.meta.ok ? classify_source(f.codec, f.ext, converted, e.tl_frames) : SourceKind::Unsupported;
    f.fps = e.meta.fps;
    f.sound.codec = e.meta.sound_codec;
    f.sound.rate = e.meta.sound_rate;
    f.sound.channels = e.meta.sound_channels;
    f.extradata_hash = e.meta.extradata_hash;
    f.joinable_known = e.meta.join_facts;
    if (f.kind == SourceKind::TimelapseMkv) {
        /* written by VHS itself (series.cpp): 30 fps, no sound, no extradata */
        if (f.fps <= 0) f.fps = 30;
        f.joinable_known = true;
    }
    f.keyframe_ms = f.kind == SourceKind::H264Mp4 || f.kind == SourceKind::ConvertedMp4 ? 1000 : 0;
    f.duration_ms = std::max<std::int64_t>(0, e.meta.duration_ms);
    f.size = e.size;
    f.tl_frames = e.tl_frames;
    f.damaged = e.damaged;
    f.in_queue = in_queue;
    f.locked = e.locked;
    return f;
}

/* ------------------------------------------------------------------------------------------------ refusals */

const char *edit_refusal_text(EditRefusal r, bool keyframe_cuts)
{
    switch (r) {
    case EditRefusal::None: return "";
    case EditRefusal::TooClose: return keyframe_cuts ? kEditTooCloseKey : kEditTooClose;
    case EditRefusal::StartAfterEnd: return kEditStartAfterEnd;
    case EditRefusal::EndBeforeStart: return kEditEndBeforeStart;
    case EditRefusal::StartPastSplit: return kEditStartPastSplit;
    case EditRefusal::EndBeforeSplit: return kEditEndBeforeSplit;
    case EditRefusal::SplitOutside: return kEditSplitOutside;
    case EditRefusal::TooMany: return kEditTooMany;
    case EditRefusal::NothingToSave: return kEditNothing;
    case EditRefusal::Damaged: return kEditDamaged;
    case EditRefusal::InQueue: return kEditInQueue;
    case EditRefusal::Unsupported: return kEditUnsupported;
    case EditRefusal::Locked: return kEditLocked;
    }
    return "";
}

EditRefusal edit_refusal(const SourceFacts &f)
{
    if (f.damaged) return EditRefusal::Damaged;
    if (f.in_queue) return EditRefusal::InQueue;
    if (f.kind == SourceKind::Unsupported) return EditRefusal::Unsupported;
    return EditRefusal::None;
}

EditRefusal replace_refusal(const SourceFacts &f)
{
    const EditRefusal r = edit_refusal(f);
    if (r != EditRefusal::None) return r;
    return f.locked ? EditRefusal::Locked : EditRefusal::None;
}

/* ------------------------------------------------------------------------------------------------ EditModel */

EditModel::EditModel(SourceFacts f) : f_(std::move(f))
{
    std::sort(f_.keyframes.begin(), f_.keyframes.end());
    f_.keyframes.erase(std::unique(f_.keyframes.begin(), f_.keyframes.end()), f_.keyframes.end());
}

std::int64_t EditModel::snap(std::int64_t t) const
{
    if (t < 0) t = 0;
    if (f_.duration_ms > 0) {
        const std::int64_t last = std::max<std::int64_t>(0, f_.duration_ms - f_.frame_ms());
        if (t > last) t = last;
    }
    if (!f_.keyframe_cuts()) return t;
    if (!f_.keyframes.empty()) {
        auto it = std::upper_bound(f_.keyframes.begin(), f_.keyframes.end(), t);
        return it == f_.keyframes.begin() ? f_.keyframes.front() : *(it - 1);
    }
    return (t / f_.keyframe_ms) * f_.keyframe_ms;
}

std::int64_t EditModel::key_before(std::int64_t t) const
{
    if (!f_.keyframe_cuts()) return snap(t);
    const std::int64_t k = snap(t);
    if (k < t) return k; /* t between two keys: the one at or before it */
    if (!f_.keyframes.empty()) {
        auto it = std::lower_bound(f_.keyframes.begin(), f_.keyframes.end(), k);
        return it == f_.keyframes.begin() ? f_.keyframes.front() : *(it - 1);
    }
    return std::max<std::int64_t>(0, k - f_.keyframe_ms);
}

std::int64_t EditModel::key_after(std::int64_t t) const
{
    if (!f_.keyframe_cuts()) return snap(t);
    const std::int64_t k = snap(t);
    std::int64_t next;
    if (!f_.keyframes.empty()) {
        auto it = std::upper_bound(f_.keyframes.begin(), f_.keyframes.end(), k);
        next = it == f_.keyframes.end() ? k : *it;
    } else {
        next = k + f_.keyframe_ms;
    }
    return snap(next) == next ? next : k; /* past the last key frame: stays */
}

bool EditModel::same(std::int64_t a, std::int64_t b) const
{
    /* after snapping, key-frame kinds compare exactly; MJPEG frames are the same within a millisecond's rounding */
    return f_.keyframe_cuts() ? a == b : std::llabs(a - b) <= 1;
}

bool EditModel::too_close(std::int64_t a, std::int64_t b) const
{
    if (f_.keyframe_cuts()) return a == b; /* two cuts on one key frame */
    return std::llabs(a - b) < std::max<std::int64_t>(2, f_.frame_ms() / 2);
}

std::int64_t EditModel::end_mark_ms() const
{
    if (has_end_) return end_;
    return f_.duration_ms > 0 ? snap(f_.duration_ms) : 0;
}

std::int64_t EditModel::out_ms() const
{
    if (!has_end_) return f_.duration_ms;
    const std::int64_t o = end_ + f_.frame_ms();
    return f_.duration_ms > 0 ? std::min(o, f_.duration_ms) : o;
}

EditRefusal EditModel::set_start(std::int64_t t)
{
    const std::int64_t s = snap(t);
    if (has_end_) {
        if (s > end_) return EditRefusal::StartAfterEnd;
        /* MJPEG: Start and End on one frame is a piece of one frame; key-frame kinds need one key-frame interval */
        if (f_.keyframe_cuts() && s == end_) return EditRefusal::TooClose;
        if (!f_.keyframe_cuts() && !same(s, end_) && too_close(s, end_)) return EditRefusal::TooClose;
    }
    if (!splits_.empty()) {
        if (too_close(s, splits_.front()) || same(s, splits_.front())) return EditRefusal::TooClose;
        if (s > splits_.front()) return EditRefusal::StartPastSplit;
    }
    has_start_ = true;
    start_ = s;
    return EditRefusal::None;
}

EditRefusal EditModel::set_end(std::int64_t t)
{
    const std::int64_t e = snap(t);
    const std::int64_t a = start_ms();
    if (e < a) return EditRefusal::EndBeforeStart;
    if (f_.keyframe_cuts() && e == a) return EditRefusal::TooClose;
    if (!f_.keyframe_cuts() && !same(e, a) && too_close(e, a)) return EditRefusal::TooClose;
    if (!splits_.empty()) {
        const std::int64_t last = splits_.back();
        if (e < last && !same(e, last)) return EditRefusal::EndBeforeSplit;
        if (f_.keyframe_cuts() && e == last) return EditRefusal::TooClose;
        if (!f_.keyframe_cuts() && !same(e, last) && too_close(e, last)) return EditRefusal::TooClose;
    }
    has_end_ = true;
    end_ = e;
    return EditRefusal::None;
}

EditRefusal EditModel::split(std::int64_t t)
{
    const std::int64_t s = snap(t);
    if (mark_at(s) != MarkKind::None) {
        remove(s);
        return EditRefusal::None;
    }
    /* the first frame kept (a split there would leave an empty first piece) and the End mark bound the splits; next to a
     * set mark the toast says "too close", elsewhere "between the start and the end" */
    const std::int64_t a = start_ms();
    if (s <= a || too_close(s, a)) return has_start_ && too_close(s, a) ? EditRefusal::TooClose : EditRefusal::SplitOutside;
    if (has_end_) {
        if (too_close(s, end_)) return EditRefusal::TooClose;
        if (s > end_) return EditRefusal::SplitOutside;
    }
    for (std::int64_t x : splits_)
        if (too_close(s, x)) return EditRefusal::TooClose;
    if (static_cast<int>(splits_.size()) + 2 > kMaxPieces) return EditRefusal::TooMany;
    splits_.insert(std::upper_bound(splits_.begin(), splits_.end(), s), s);
    return EditRefusal::None;
}

MarkKind EditModel::mark_at(std::int64_t t) const
{
    const std::int64_t s = snap(t);
    if (has_start_ && same(s, start_)) return MarkKind::Start;
    if (has_end_ && same(s, end_)) return MarkKind::End;
    for (std::int64_t x : splits_)
        if (same(s, x)) return MarkKind::Split;
    return MarkKind::None;
}

const char *EditModel::split_label(std::int64_t t) const
{
    return mark_at(t) == MarkKind::None ? kEditSplit : kEditRemove;
}

bool EditModel::remove(std::int64_t t)
{
    const std::int64_t s = snap(t);
    switch (mark_at(s)) {
    case MarkKind::Start: has_start_ = false; start_ = 0; return true;
    case MarkKind::End: has_end_ = false; end_ = 0; return true;
    case MarkKind::Split:
        for (auto it = splits_.begin(); it != splits_.end(); ++it)
            if (same(s, *it)) {
                splits_.erase(it);
                return true;
            }
        return false;
    case MarkKind::None: break;
    }
    return false;
}

void EditModel::clear()
{
    has_start_ = has_end_ = false;
    start_ = end_ = 0;
    splits_.clear();
}

namespace {
std::vector<std::int64_t> marks_of(bool hs, std::int64_t s, bool he, std::int64_t e, const std::vector<std::int64_t> &splits)
{
    std::vector<std::int64_t> m;
    if (hs) m.push_back(s);
    m.insert(m.end(), splits.begin(), splits.end());
    if (he) m.push_back(e);
    std::sort(m.begin(), m.end());
    m.erase(std::unique(m.begin(), m.end()), m.end());
    return m;
}
} // namespace

std::int64_t EditModel::next_mark(std::int64_t t) const
{
    for (std::int64_t m : marks_of(has_start_, start_, has_end_, end_, splits_))
        if (m > t && !same(m, t)) return m;
    return -1;
}

std::int64_t EditModel::prev_mark(std::int64_t t) const
{
    const std::vector<std::int64_t> m = marks_of(has_start_, start_, has_end_, end_, splits_);
    for (auto it = m.rbegin(); it != m.rend(); ++it)
        if (*it < t && !same(*it, t)) return *it;
    return -1;
}

std::vector<Piece> EditModel::pieces() const
{
    std::vector<std::int64_t> cut;
    cut.push_back(start_ms());
    cut.insert(cut.end(), splits_.begin(), splits_.end());
    cut.push_back(out_ms());
    std::vector<Piece> out;
    for (std::size_t i = 0; i + 1 < cut.size(); ++i) {
        Piece p;
        p.index = static_cast<int>(i) + 1;
        p.start_ms = cut[i];
        p.end_ms = std::max(cut[i], cut[i + 1]);
        if (f_.kind == SourceKind::TimelapseMkv) p.frames = timelapse_frames_in(p.start_ms, p.end_ms, f_.fps > 0 ? f_.fps : 30, f_.tl_frames);
        else if (f_.fps > 0) p.frames = static_cast<int>((p.length_ms() * f_.fps + 500) / 1000);
        out.push_back(p);
    }
    return out;
}

std::int64_t EditModel::kept_ms() const
{
    return std::max<std::int64_t>(0, out_ms() - start_ms());
}

bool EditModel::changed() const
{
    if (!splits_.empty()) return true;
    if (has_start_ && start_ > 0) return true;
    if (has_end_ && (f_.duration_ms <= 0 || out_ms() < f_.duration_ms)) return true;
    return false;
}

EditRefusal EditModel::can_save() const
{
    const EditRefusal r = edit_refusal(f_);
    if (r != EditRefusal::None) return r;
    return changed() ? EditRefusal::None : EditRefusal::NothingToSave;
}

std::string EditModel::readout() const
{
    const std::size_t n = pieces().size();
    return std::to_string(n) + (n == 1 ? kEditPiece : kEditPieces) + ", " + kept_time_text(kept_ms()) + kEditKept;
}

std::string EditModel::keyframe_note() const
{
    if (!f_.keyframe_cuts()) return "";
    return (f_.codec.empty() ? std::string("These") : f_.codec) + kEditKeyframeNote;
}

int timelapse_frames_in(std::int64_t a, std::int64_t b, int fps, int total)
{
    if (fps <= 0 || b <= a) return 0;
    a = std::max<std::int64_t>(0, a);
    b = std::max<std::int64_t>(0, b);
    /* frame i has pts floor(i x 1000 / fps): a <= pts < b  <=>  ceil(a x fps / 1000) <= i < ceil(b x fps / 1000) */
    const std::int64_t lo = ceil_div(a * fps, 1000);
    std::int64_t hi = ceil_div(b * fps, 1000);
    if (total > 0) hi = std::min<std::int64_t>(hi, total);
    return static_cast<int>(std::max<std::int64_t>(0, hi - lo));
}

/* ------------------------------------------------------------------------------------------------ Merge */

std::string format_chip(const SourceFacts &f)
{
    return (f.codec.empty() ? std::string("video") : f.codec) + " " + video_size_label(f.w, f.h);
}

std::string sound_text(const SoundFacts &s)
{
    if (!s.present()) return kMergeNoSound;
    char rate[32];
    std::snprintf(rate, sizeof rate, "%g kHz", s.rate / 1000.0);
    std::string ch = s.channels == 1 ? "mono" : s.channels == 2 ? "stereo" : std::to_string(s.channels) + " channels";
    return (s.codec == "AAC" ? std::string() : s.codec + " ") + rate + " " + ch;
}

JoinCheck join_reason(const SourceFacts &first, const SourceFacts &c)
{
    JoinCheck r;
    auto no = [&r](JoinReason why, std::string text) {
        r.reason = why;
        r.text = std::move(text);
        return r;
    };
    if (c.damaged) return no(JoinReason::Damaged, kMergeDamaged);
    if (c.in_queue) return no(JoinReason::InQueue, kMergeInQueue);
    if (c.kind == SourceKind::Unsupported || first.kind == SourceKind::Unsupported || c.codec != first.codec || c.ext != first.ext)
        return no(JoinReason::Format, kMergeFormat + format_chip(c));
    if (c.w != first.w || c.h != first.h) return no(JoinReason::Size, kMergeSize + std::to_string(c.w) + "x" + std::to_string(c.h));
    if (!c.joinable_known || !first.joinable_known) return no(JoinReason::Unknown, kMergeUnknown);
    if (c.fps != first.fps) {
        if (c.fps <= 0 || first.fps <= 0) return no(JoinReason::Unknown, kMergeUnknown);
        return no(JoinReason::FrameRate, kMergeRate + std::to_string(c.fps) + " fps");
    }
    if (first.sound.present() && !c.sound.present()) return no(JoinReason::Sound, kMergeNoSound);
    if (!first.sound.present() && c.sound.present()) return no(JoinReason::Sound, kMergeHasSound);
    if (!(first.sound == c.sound)) return no(JoinReason::Sound, kMergeSound + sound_text(c.sound));
    if ((first.keyframe_cuts() || c.keyframe_cuts()) && first.extradata_hash != c.extradata_hash) return no(JoinReason::Settings, kMergeSettings);
    return r;
}

JoinCheck merge_check(const std::vector<SourceFacts> &scenes, std::int64_t free_bytes, std::uint64_t floor_bytes)
{
    JoinCheck r;
    if (scenes.size() < 2) {
        r.reason = JoinReason::TooFew;
        r.text = kMergeNeedsTwo;
        return r;
    }
    for (const SourceFacts &s : scenes) {
        r = join_reason(scenes.front(), s);
        if (!r.ok()) return r;
    }
    const std::uint64_t need = merge_space_need(scenes, floor_bytes);
    const std::string t = space_short_text(free_bytes, need);
    if (!t.empty()) {
        r.reason = JoinReason::Space;
        r.text = t;
    }
    return r;
}

MergeSummary merge_summary(const std::vector<SourceFacts> &scenes)
{
    MergeSummary m;
    bool all_tl = !scenes.empty();
    for (const SourceFacts &s : scenes) {
        m.duration_ms += std::max<std::int64_t>(0, s.duration_ms);
        m.bytes += s.size;
        all_tl = all_tl && s.kind == SourceKind::TimelapseMkv;
        m.tl_frames += s.tl_frames;
    }
    if (!all_tl) m.tl_frames = 0;
    return m;
}

std::string merge_strip_text(const std::vector<SourceFacts> &scenes)
{
    const MergeSummary m = merge_summary(scenes);
    return std::to_string(scenes.size()) + (scenes.size() == 1 ? " scene - " : " scenes - ") + duration_text(m.duration_ms) + " - " + bytes_text(m.bytes);
}

/* ------------------------------------------------------------------------------------------------ space */

std::uint64_t edit_kept_bytes(const SourceFacts &f, std::int64_t kept_ms)
{
    double share = 1.0;
    if (f.duration_ms > 0) share = std::min(1.0, std::max(0.0, static_cast<double>(kept_ms) / static_cast<double>(f.duration_ms)));
    return static_cast<std::uint64_t>(static_cast<double>(f.size) * share * 1.1);
}

std::uint64_t edit_space_need(const SourceFacts &f, std::int64_t kept_ms, std::uint64_t floor_bytes)
{
    return edit_kept_bytes(f, kept_ms) + floor_bytes;
}

std::uint64_t merge_space_need(const std::vector<SourceFacts> &scenes, std::uint64_t floor_bytes)
{
    std::uint64_t sum = 0;
    for (const SourceFacts &s : scenes) sum += s.size;
    return static_cast<std::uint64_t>(static_cast<double>(sum) * 1.05) + floor_bytes;
}

std::string space_short_text(std::int64_t free_bytes, std::uint64_t need_bytes)
{
    if (free_bytes < 0 || static_cast<std::uint64_t>(free_bytes) >= need_bytes) return "";
    return bytes_phrase(static_cast<std::uint64_t>(free_bytes)) + kSpaceFree + bytes_phrase(need_bytes) + kSpaceNeeded;
}

/* ------------------------------------------------------------------------------------------------ helpers */

namespace {
const int kStandardRates[] = {15, 24, 25, 30, 50, 60};
}

bool standard_fps(int fps)
{
    for (int r : kStandardRates)
        if (fps == r) return true;
    return false;
}

double snap_rate(double fps)
{
    if (!(fps > 0)) return 0;
    int best = 0;
    double best_d = 1e9;
    for (int r : kStandardRates) {
        const double d = std::fabs(fps - r);
        if (d < best_d) {
            best_d = d;
            best = r;
        }
    }
    return best_d / best <= 0.08 ? best : fps;
}

int fps_of_rate(double fps)
{
    if (!(fps > 0)) return 0;
    return std::max(1, static_cast<int>(std::lround(snap_rate(fps))));
}

double nominal_rate(std::vector<std::int64_t> iv)
{
    iv.erase(std::remove_if(iv.begin(), iv.end(), [](std::int64_t x) { return x <= 0; }), iv.end());
    if (iv.empty()) return 0;
    std::sort(iv.begin(), iv.end());
    /* one frame: the lower quartile (a network camera's skipped frames, twice the period, can be half the intervals: 9 of
     * 25 in the board test's first 2 s), then the mean of the intervals within half and one and a half times it (a skipped
     * frame or a pause is not one) */
    const double one = static_cast<double>(iv[iv.size() / 4]);
    double sum = 0;
    std::size_t k = 0;
    for (std::int64_t x : iv)
        if (static_cast<double>(x) >= one * 0.5 && static_cast<double>(x) <= one * 1.5) {
            sum += static_cast<double>(x);
            ++k;
        }
    const double mean = k ? sum / static_cast<double>(k) : one;
    return snap_rate(1000.0 / mean);
}

int nominal_fps(std::vector<std::int64_t> iv)
{
    return fps_of_rate(nominal_rate(std::move(iv)));
}

std::string extradata_hash(const std::uint8_t *d, std::size_t n)
{
    if (!d || n == 0) return "";
    std::uint64_t h = 14695981039346656037ull; /* the FNV-1a 64 offset basis */
    for (std::size_t i = 0; i < n; ++i) {
        h ^= d[i];
        h *= 1099511628211ull;
    }
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

std::string mark_time_text(std::int64_t ms)
{
    if (ms < 0) ms = 0;
    const long long cs = (ms + 5) / 10;
    const long long s = cs / 100;
    char buf[40];
    if (s >= 3600) std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld.%02lld", s / 3600, (s / 60) % 60, s % 60, cs % 100);
    else std::snprintf(buf, sizeof buf, "%02lld:%02lld.%02lld", s / 60, s % 60, cs % 100);
    return buf;
}

std::string kept_time_text(std::int64_t ms)
{
    if (ms < 0) ms = 0;
    const long long s = (ms + 500) / 1000;
    char buf[32];
    if (s >= 3600) std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld", s / 3600, (s / 60) % 60, s % 60);
    else std::snprintf(buf, sizeof buf, "%lld:%02lld", s / 60, s % 60);
    return buf;
}

std::string piece_row_text(const Piece &p)
{
    std::string len;
    if (p.length_ms() < 60000) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f s", static_cast<double>(p.length_ms()) / 1000.0);
        len = buf;
    } else {
        len = kept_time_text(p.length_ms());
    }
    return std::to_string(p.index) + "  " + mark_time_text(p.start_ms) + " - " + mark_time_text(p.end_ms) + "  " + len;
}

} // namespace vhs
