/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the reader and the writer (see tracks_gpx.hpp).
 */
#include "tracks_gpx.hpp"

#include "gpx_xml.hpp"
#include "place.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace atlas {

namespace {

constexpr std::size_t kFieldMax = 8192;

struct Attr {
    std::string name, value;
};

enum class Field { None, Name, Ele, Time };

struct Parser {
    const std::string &s;
    const TracksParseOptions &opt;
    std::size_t i = 0;
    TracksGpxResult res;
    std::vector<std::string> stack;     /* the open elements' names as written */
    bool root_seen = false, root_closed = false;
    bool stopped = false;               /* salvage: the read ended early */

    /* the track, segment and point being read */
    bool in_trk = false, in_seg = false, in_pt = false;
    ParsedTrack cur;
    StatsAccumulator acc;
    bool seg_pending = false;           /* a <trkseg> was opened and no point of it has been stored yet */
    bool seg_started_in_acc = false;
    bool got_name = false;
    bool frozen = false;                /* too long: nothing more is stored */
    bool pt_has_lat = false, pt_has_lon = false, got_ele = false, got_time = false;
    double pt_lat = 0, pt_lon = 0;
    std::string pt_ele, pt_time;
    Field field = Field::None;
    std::string text;

    Parser(const std::string &t, const TracksParseOptions &o) : s(t), opt(o) {}

    bool fail(GpxError e)
    {
        if (opt.salvage) {
            stopped = true;
            res.salvaged = true;
            return false;
        }
        if (res.error == TracksFileError::None) {
            res.error = TracksFileError::CannotRead;
            res.detail = e;
        }
        res.tracks.clear();
        return false;
    }

    void take_text(std::size_t from, std::size_t to)
    {
        if (field == Field::None || to <= from || text.size() >= kFieldMax) return;
        gpxx::decode_entities(s.data() + from, to - from, text, kFieldMax);
    }

    bool read_name(std::string &out)
    {
        const std::size_t a = i;
        while (i < s.size() && !gpxx::is_space(s[i]) && s[i] != '>' && s[i] != '/' && s[i] != '=' && s[i] != '<') ++i;
        if (i == a || i - a > 200) return false;
        out.assign(s, a, i - a);
        return true;
    }

    void skip_space()
    {
        while (i < s.size() && gpxx::is_space(s[i])) ++i;
    }

    bool read_attrs(std::vector<Attr> &attrs, bool &self_close)
    {
        self_close = false;
        for (;;) {
            skip_space();
            if (i >= s.size()) return false;
            if (s[i] == '>') {
                ++i;
                return true;
            }
            if (s[i] == '/') {
                if (i + 1 < s.size() && s[i + 1] == '>') {
                    i += 2;
                    self_close = true;
                    return true;
                }
                return false;
            }
            Attr a;
            if (!read_name(a.name)) return false;
            skip_space();
            if (i >= s.size() || s[i] != '=') return false;
            ++i;
            skip_space();
            if (i >= s.size() || (s[i] != '"' && s[i] != '\'')) return false;
            const char q = s[i++];
            const std::size_t from = i;
            while (i < s.size() && s[i] != q) ++i;
            if (i >= s.size()) return false;
            if (attrs.size() < 64) {
                a.value.clear();
                gpxx::decode_entities(s.data() + from, i - from, a.value, 256);
                attrs.push_back(std::move(a));
            }
            ++i;
        }
    }

    /* ---- the track under construction */

    void begin_trk()
    {
        in_trk = true;
        in_seg = in_pt = false;
        cur = ParsedTrack();
        acc = StatsAccumulator();
        seg_pending = false;
        got_name = false;
        frozen = false;
        ++res.trk_total;
    }

    void begin_seg()
    {
        in_seg = true;
        seg_pending = true;
        acc.begin_segment();
    }

    void begin_pt(const std::vector<Attr> &attrs)
    {
        in_pt = true;
        pt_has_lat = pt_has_lon = got_ele = got_time = false;
        pt_ele.clear();
        pt_time.clear();
        for (const Attr &a : attrs) {
            const std::string n = gpxx::local_name(a.name);
            if (n == "lat" && !pt_has_lat) pt_has_lat = gpxx::parse_number(a.value, pt_lat);
            else if (n == "lon" && !pt_has_lon) pt_has_lon = gpxx::parse_number(a.value, pt_lon);
        }
    }

    void finish_pt()
    {
        in_pt = false;
        if (!pt_has_lat || !pt_has_lon || !valid_lat(pt_lat) || !valid_lon(pt_lon)) {
            ++cur.bad_points;
            return;
        }
        ++cur.points_total;
        if (opt.progress) opt.progress->fetch_add(1, std::memory_order_relaxed);
        if (frozen) return;
        if (cur.points_total > kTrackPointsMax) {
            frozen = true;
            cur.too_long = true;
            cur.track.segs.clear();
            cur.track.segs.shrink_to_fit();
            return;
        }
        TrackPoint p;
        p.lat = pt_lat;
        p.lon = pt_lon;
        double e = 0;
        if (gpxx::parse_number(pt_ele, e) && std::fabs(e) < 100000.0) {
            p.has_ele = true;
            p.ele = e;
        }
        std::int64_t t = 0;
        if (parse_gpx_time(pt_time, t)) {
            p.has_time = true;
            p.time = t;
        }
        acc.add(p);
        if (opt.keep_points) {
            if (seg_pending || cur.track.segs.empty()) cur.track.segs.emplace_back();
            cur.track.segs.back().pts.push_back(p);
        }
        seg_pending = false;
    }

    void finish_trk()
    {
        in_trk = in_seg = in_pt = false;
        cur.track.stats = acc.finish();
        if (cur.too_long) {
            /* the numbers of a track that was cut at the limit are not the track's: keep only what the preview needs */
            cur.track.stats.points = cur.points_total;
        }
        if (static_cast<int>(res.tracks.size()) >= kTracksParseKeep) ++res.not_kept;
        else res.tracks.push_back(std::move(cur));
        cur = ParsedTrack();
    }

    void begin_field(Field f, bool &got)
    {
        field = Field::None;
        text.clear();
        if (!got) field = f;
    }

    void end_field()
    {
        if (field == Field::None) return;
        switch (field) {
        case Field::Name:
            cur.track.name = clean_track_name_text(text);
            got_name = true;
            break;
        case Field::Ele:
            pt_ele = text;
            got_ele = true;
            break;
        case Field::Time:
            pt_time = text;
            got_time = true;
            break;
        case Field::None: break;
        }
        field = Field::None;
        text.clear();
    }

    static std::string clean_track_name_text(const std::string &t) { return clean_name(t); }

    bool on_start(const std::string &local, const std::vector<Attr> &attrs, std::size_t depth)
    {
        if (depth == 1) {
            if (local != "gpx") return fail(GpxError::NotGpx);
            root_seen = true;
            return true;
        }
        if (depth == 2) {
            if (local == "trk") begin_trk();
            else if (local == "wpt") ++res.wpt_count;
            else if (local == "rte") ++res.rte_count;
        } else if (depth == 3 && in_trk) {
            if (local == "name") begin_field(Field::Name, got_name);
            else if (local == "trkseg") begin_seg();
        } else if (depth == 4 && in_seg) {
            if (local == "trkpt") begin_pt(attrs);
        } else if (depth == 5 && in_pt) {
            if (local == "ele") begin_field(Field::Ele, got_ele);
            else if (local == "time") begin_field(Field::Time, got_time);
        }
        return true;
    }

    void on_end(const std::string &local, std::size_t depth)
    {
        if (depth == 1) {
            root_closed = true;
        } else if (depth == 2) {
            if (in_trk && local == "trk") finish_trk();
        } else if (depth == 3 && in_trk) {
            if (local == "name") end_field();
            else if (local == "trkseg") in_seg = false;
        } else if (depth == 4 && in_pt) {
            if (local == "trkpt") finish_pt();
        } else if (depth == 5 && in_pt) {
            end_field();
        }
    }

    bool start_tag(const std::string &q, const std::vector<Attr> &attrs, bool self_close)
    {
        if (root_closed) return fail(GpxError::Damaged);
        if (static_cast<int>(stack.size()) >= kGpxMaxDepth) return fail(GpxError::Damaged);
        const std::string local = gpxx::local_name(q);
        const std::size_t depth = stack.size() + 1;
        if (!on_start(local, attrs, depth)) return false;
        if (self_close) on_end(local, depth);
        else stack.push_back(q);
        return true;
    }

    bool end_tag(const std::string &q)
    {
        if (stack.empty() || stack.back() != q) return fail(GpxError::Damaged);
        const std::size_t depth = stack.size();
        stack.pop_back();
        on_end(gpxx::local_name(q), depth);
        return true;
    }

    bool skip_doctype()
    {
        int brackets = 0;
        char quote = 0;
        while (i < s.size()) {
            const char c = s[i++];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '"' || c == '\'') quote = c;
            else if (c == '[') ++brackets;
            else if (c == ']') --brackets;
            else if (c == '>' && brackets <= 0) return true;
        }
        return false;
    }

    bool run()
    {
        if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF && static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) i = 3;
        bool any_markup = false;
        while (i < s.size()) {
            const std::size_t lt = s.find('<', i);
            const std::size_t stop = lt == std::string::npos ? s.size() : lt;
            if (!stack.empty()) take_text(i, stop);
            if (lt == std::string::npos) {
                i = s.size();
                break;
            }
            i = lt + 1;
            any_markup = true;
            if (s.compare(i, 3, "!--") == 0) {
                const std::size_t e = s.find("-->", i + 3);
                if (e == std::string::npos) return fail(GpxError::Damaged);
                i = e + 3;
            } else if (s.compare(i, 8, "![CDATA[") == 0) {
                const std::size_t e = s.find("]]>", i + 8);
                if (e == std::string::npos) return fail(GpxError::Damaged);
                if (field != Field::None && !stack.empty() && text.size() < kFieldMax) text.append(s, i + 8, std::min(e - (i + 8), kFieldMax - text.size()));
                i = e + 3;
            } else if (i < s.size() && s[i] == '?') {
                const std::size_t e = s.find("?>", i + 1);
                if (e == std::string::npos) return fail(GpxError::Damaged);
                i = e + 2;
            } else if (i < s.size() && s[i] == '!') {
                if (!skip_doctype()) return fail(GpxError::Damaged);
            } else if (i < s.size() && s[i] == '/') {
                ++i;
                std::string q;
                if (!read_name(q)) return fail(GpxError::Damaged);
                skip_space();
                if (i >= s.size() || s[i] != '>') return fail(GpxError::Damaged);
                ++i;
                if (!end_tag(q)) return false;
            } else {
                std::string q;
                if (!read_name(q)) return fail(root_seen ? GpxError::Damaged : GpxError::NotXml);
                std::vector<Attr> attrs;
                bool self_close = false;
                if (!read_attrs(attrs, self_close)) return fail(root_seen || !stack.empty() ? GpxError::Damaged : GpxError::NotXml);
                if (!start_tag(q, attrs, self_close)) return false;
            }
        }
        if (!any_markup || !root_seen) return fail(any_markup ? GpxError::NotGpx : GpxError::NotXml);
        if (!stack.empty()) return fail(GpxError::Damaged); /* cut short */
        return true;
    }
};

} // namespace

TracksGpxResult parse_tracks_gpx(const std::string &text, const TracksParseOptions &opt)
{
    if (opt.progress) opt.progress->store(0, std::memory_order_relaxed);
    if (text.size() > opt.max_bytes) {
        TracksGpxResult r;
        r.error = TracksFileError::TooBig;
        r.detail = GpxError::TooBig;
        return r;
    }
    Parser p(text, opt);
    p.run();
    if (opt.salvage) {
        if (p.in_trk) p.finish_trk(); /* the track that was being written when the text ended */
        p.res.salvaged = p.res.salvaged || !p.stack.empty();
    }
    if (p.res.ok() && p.res.trk_total == 0) {
        p.res.error = TracksFileError::NoTracks;
        p.res.tracks.clear();
    }
    return std::move(p.res);
}

/* ------------------------------------------------------------------------------------------------ writer */

std::string tracks_gpx_head()
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<gpx version=\"1.1\" creator=\"Deck Atlas\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n";
}

std::string tracks_gpx_tail() { return "</gpx>\n"; }

std::string trkpt_xml(const TrackPoint &p)
{
    char buf[128];
    std::snprintf(buf, sizeof buf, "      <trkpt lat=\"%.6f\" lon=\"%.6f\">", p.lat, p.lon);
    std::string out = buf;
    if (p.has_ele) {
        std::snprintf(buf, sizeof buf, "<ele>%.1f</ele>", p.ele);
        out += buf;
    }
    if (p.has_time) {
        const std::string t = format_gpx_time(p.time);
        if (!t.empty()) out += "<time>" + t + "</time>";
    }
    out += "</trkpt>\n";
    return out;
}

std::string track_open_xml(const std::string &name) { return "  <trk>\n    <name>" + xml_escape(name) + "</name>\n"; }

std::string track_xml(const Track &t)
{
    std::string out = track_open_xml(t.name);
    std::size_t n = 0;
    for (const TrackSegment &s : t.segs) n += s.pts.size();
    out.reserve(out.size() + n * 96 + 64);
    for (const TrackSegment &s : t.segs) {
        if (s.pts.empty()) continue;
        out += "    <trkseg>\n";
        for (const TrackPoint &p : s.pts) out += trkpt_xml(p);
        out += "    </trkseg>\n";
    }
    out += "  </trk>\n";
    return out;
}

std::string write_tracks_gpx(const std::vector<Track> &tracks)
{
    std::string out = tracks_gpx_head();
    for (const Track &t : tracks) out += track_xml(t);
    out += tracks_gpx_tail();
    return out;
}

std::string write_track_gpx(const Track &t) { return tracks_gpx_head() + track_xml(t) + tracks_gpx_tail(); }

} // namespace atlas
