/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the key frames read so far (see key_index.hpp).
 */
#include "key_index.hpp"

#include <algorithm>

namespace vhs {

void KeyIndex::clear()
{
    keys_.clear();
    spans_.clear();
    cur_ = -1;
    reordered_ = false;
    ++version_;
}

void KeyIndex::start_run()
{
    cur_ = -1;
}

void KeyIndex::mark_bof()
{
    if (cur_ < 0 || spans_[static_cast<std::size_t>(cur_)].bof) return;
    spans_[static_cast<std::size_t>(cur_)].bof = true;
    ++version_;
}

void KeyIndex::mark_eof()
{
    if (cur_ < 0 || spans_[static_cast<std::size_t>(cur_)].eof) return;
    spans_[static_cast<std::size_t>(cur_)].eof = true;
    merge_from(static_cast<std::size_t>(cur_)); /* an eof span reaches every later one */
    ++version_;
}

/* spans_[i] merged with the neighbours it overlaps; cur_ follows it (the callers move the version) */
void KeyIndex::merge_from(std::size_t i)
{
    auto join = [](Span &a, const Span &b) {
        a.lo = std::min(a.lo, b.lo);
        a.hi = std::max(a.hi, b.hi);
        a.bof = a.bof || b.bof;
        a.eof = a.eof || b.eof;
    };
    while (i > 0 && (spans_[i - 1].eof || spans_[i - 1].hi >= spans_[i].lo)) {
        join(spans_[i - 1], spans_[i]);
        spans_.erase(spans_.begin() + static_cast<std::ptrdiff_t>(i));
        --i;
    }
    while (i + 1 < spans_.size() && (spans_[i].eof || spans_[i + 1].lo <= spans_[i].hi)) {
        join(spans_[i], spans_[i + 1]);
        spans_.erase(spans_.begin() + static_cast<std::ptrdiff_t>(i) + 1);
    }
    cur_ = static_cast<int>(i);
}

void KeyIndex::add(std::int64_t ms, bool key)
{
    if (reordered_) return;
    if (cur_ >= 0 && ms < run_last_) { /* reordered frames: the spans would lie */
        keys_.clear();
        spans_.clear();
        cur_ = -1;
        reordered_ = true;
        ++version_;
        return;
    }
    if (keys_.size() >= kMaxKeys || spans_.size() >= kMaxSpans) { /* the bound: start again from this packet */
        keys_.clear();
        spans_.clear();
        cur_ = -1;
        ++version_;
    }
    const std::size_t spans_before = spans_.size();
    if (cur_ < 0) {
        Span s;
        s.lo = s.hi = ms;
        auto it = std::upper_bound(spans_.begin(), spans_.end(), ms, [](std::int64_t v, const Span &x) { return v < x.lo; });
        const std::size_t at = static_cast<std::size_t>(it - spans_.begin());
        spans_.insert(it, s);
        merge_from(at);
    } else {
        Span &s = spans_[static_cast<std::size_t>(cur_)];
        if (ms > s.hi) {
            s.hi = ms;
            if (static_cast<std::size_t>(cur_) + 1 < spans_.size() && spans_[static_cast<std::size_t>(cur_) + 1].lo <= ms)
                merge_from(static_cast<std::size_t>(cur_));
        }
    }
    if (spans_.size() != spans_before) ++version_; /* a new span, or two met (complete() may change) */
    run_last_ = ms;
    if (key) {
        auto it = std::lower_bound(keys_.begin(), keys_.end(), ms);
        if (it == keys_.end() || *it != ms) {
            keys_.insert(it, ms);
            ++version_;
        }
    }
}

int KeyIndex::span_of(std::int64_t t) const
{
    auto it = std::upper_bound(spans_.begin(), spans_.end(), t, [](std::int64_t v, const Span &x) { return v < x.lo; });
    if (it != spans_.begin()) {
        const Span &s = *(it - 1);
        if (t <= s.hi || s.eof) return static_cast<int>(it - spans_.begin()) - 1;
    }
    if (it != spans_.end() && it->bof && t < it->lo) return static_cast<int>(it - spans_.begin());
    return -1;
}

KeyIndex::Answer KeyIndex::at_or_before(std::int64_t t, std::int64_t &k) const
{
    if (reordered_) return Answer::Unknown;
    const int si = span_of(t);
    if (si < 0) return Answer::Unknown;
    const Span &s = spans_[static_cast<std::size_t>(si)];
    auto it = std::upper_bound(keys_.begin(), keys_.end(), t);
    if (it != keys_.begin() && (*(it - 1) >= s.lo || s.bof)) {
        k = *(it - 1);
        return Answer::Found;
    }
    return s.bof ? Answer::None : Answer::Unknown;
}

KeyIndex::Answer KeyIndex::at_or_after(std::int64_t t, std::int64_t &k) const
{
    if (reordered_) return Answer::Unknown;
    const int si = span_of(t);
    if (si < 0) return Answer::Unknown;
    const Span &s = spans_[static_cast<std::size_t>(si)];
    auto it = std::lower_bound(keys_.begin(), keys_.end(), t);
    if (it != keys_.end() && (*it <= s.hi || s.eof)) {
        k = *it;
        return Answer::Found;
    }
    return s.eof ? Answer::None : Answer::Unknown;
}

bool KeyIndex::complete() const
{
    return !reordered_ && spans_.size() == 1 && spans_[0].bof && spans_[0].eof;
}

} // namespace vhs
