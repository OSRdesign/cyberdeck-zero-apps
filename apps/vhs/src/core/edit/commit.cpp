/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0: the commit of an edit or a merge and its recovery at start (see commit.hpp).
 */
#include "edit/commit.hpp"

#include "edit/cut.hpp"
#include "edit/join.hpp"
#include "edit/texts.hpp"
#include "record/journal.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "scenes/json.hpp"
#include "scenes/locks.hpp"
#include "scenes/naming.hpp"
#include "scenes/thumbs.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>

namespace vhs {
namespace {

constexpr const char *kRecordName = ".edit-commit.json";

/* What the record holds: everything roll_forward() needs, decided before it is written, so every step can be done again. */
struct Record {
    CommitMode mode = CommitMode::NewFiles;
    std::vector<std::pair<std::string, std::string>> renames;  /* temporary -> final name */
    std::vector<std::string> remove;                           /* originals to delete */
    std::vector<std::string> locked;                           /* originals that stay (locked) */
    std::vector<std::pair<std::string, std::string>> journals; /* stem -> the journal's JSON */
    std::vector<std::string> forget;                           /* thumbnails and cache entries that go */
    std::vector<std::string> unlock;                           /* stale lock entries that go */
    std::string cache;                                         /* the cache folder ("" none) */
};

bool plain_name(const std::string &n)
{
    return !n.empty() && n[0] != '.' && n.find('/') == std::string::npos;
}

bool temp_ok(const std::string &n)
{
    return is_edit_temp_name(n) && n.find('/') == std::string::npos && n != std::string(kRecordName) + ".tmp";
}

std::string stem_of(const std::string &name)
{
    const std::size_t dot = name.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

bool exists(FileOps &ops, const std::string &path)
{
    StatInfo st;
    return ops.stat(path, st) == 0;
}

bool mode_from_name(const std::string &s, CommitMode &m)
{
    for (CommitMode x : {CommitMode::NewFiles, CommitMode::ReplaceOriginal, CommitMode::MergeKeep, CommitMode::MergeDelete})
        if (s == commit_mode_name(x)) {
            m = x;
            return true;
        }
    return false;
}

json::Value str_array(const std::vector<std::string> &v)
{
    json::Value a;
    a.type = json::Value::Arr;
    for (const std::string &s : v) a.arr.push_back(json::Value::string(s));
    return a;
}

bool read_str_array(const json::Value &o, const char *key, std::vector<std::string> &out)
{
    const json::Value *a = o.get(key);
    if (!a) return true;
    if (a->type != json::Value::Arr) return false;
    for (const json::Value &e : a->arr) {
        if (e.type != json::Value::Str || !plain_name(e.s)) return false;
        out.push_back(e.s);
    }
    return true;
}

std::string record_to_json(const Record &r)
{
    json::Value v = json::Value::object();
    v.set("version", json::Value::number(1));
    v.set("mode", json::Value::string(commit_mode_name(r.mode)));
    json::Value res;
    res.type = json::Value::Arr;
    for (const auto &p : r.renames) {
        json::Value o = json::Value::object();
        o.set("temp", json::Value::string(p.first));
        o.set("name", json::Value::string(p.second));
        res.arr.push_back(o);
    }
    v.set("results", res);
    v.set("remove", str_array(r.remove));
    v.set("locked", str_array(r.locked));
    json::Value js;
    js.type = json::Value::Arr;
    for (const auto &p : r.journals) {
        json::Value o = json::Value::object();
        o.set("stem", json::Value::string(p.first));
        o.set("json", json::Value::string(p.second));
        js.arr.push_back(o);
    }
    v.set("journals", js);
    v.set("forget", str_array(r.forget));
    v.set("unlock", str_array(r.unlock));
    v.set("cache", json::Value::string(r.cache));
    return json::write(v);
}

/* Strict: a record with a name that leaves the folder, or a temporary that is not an edit's, is not read. */
bool record_from_json(const std::string &text, Record &out)
{
    json::Value v;
    if (!json::parse(text, v) || !v.is_obj()) return false;
    Record r;
    const json::Value *m = v.get("mode");
    if (!m || m->type != json::Value::Str || !mode_from_name(m->s, r.mode)) return false;
    const json::Value *res = v.get("results");
    if (!res || res->type != json::Value::Arr || res->arr.empty()) return false;
    for (const json::Value &o : res->arr) {
        const json::Value *t = o.get("temp"), *n = o.get("name");
        if (!t || !n || t->type != json::Value::Str || n->type != json::Value::Str || !temp_ok(t->s) || !plain_name(n->s)) return false;
        r.renames.emplace_back(t->s, n->s);
    }
    if (!read_str_array(v, "remove", r.remove) || !read_str_array(v, "locked", r.locked) || !read_str_array(v, "forget", r.forget) ||
        !read_str_array(v, "unlock", r.unlock))
        return false;
    if (const json::Value *js = v.get("journals")) {
        if (js->type != json::Value::Arr) return false;
        for (const json::Value &o : js->arr) {
            const json::Value *s = o.get("stem"), *j = o.get("json");
            if (!s || !j || s->type != json::Value::Str || j->type != json::Value::Str || !plain_name(s->s)) return false;
            Journal probe;
            if (!journal_from_json(j->s, probe)) return false;
            r.journals.emplace_back(s->s, j->s);
        }
    }
    if (const json::Value *c = v.get("cache"); c && c->type == json::Value::Str) r.cache = c->s;
    out = r;
    return true;
}

/* The lock file read with its errors told apart: false when it exists but cannot be read (then nothing counts as unlocked). */
bool read_locks_sure(FileOps &ops, const std::string &folder, std::set<std::string> &out)
{
    out.clear();
    std::string text;
    const int r = read_small_file(ops, folder + "/.locked", text, 1u << 20);
    if (r == -ENOENT) return true;
    if (r != 0) return false;
    out = read_locks(ops, folder);
    return true;
}

/* The journal that lists `name` (its stem and contents). */
bool find_journal(FileOps &ops, const std::string &folder, const std::string &name, std::string &stem, Journal &j)
{
    std::vector<std::string> names;
    if (ops.list_dir(folder + "/.journal", names) != 0) return false;
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        if (n.size() < 6 || n.compare(n.size() - 5, 5, ".json") != 0) continue;
        Journal x;
        if (!journal_read(ops, folder + "/.journal/" + n, x)) continue;
        if (std::find(x.parts.begin(), x.parts.end(), name) == x.parts.end()) continue;
        stem = n.substr(0, n.size() - 5);
        j = x;
        return true;
    }
    return false;
}

/* The name a temporary stands for (".x.edit.mkv" -> "x.mkv"); "" when it is not one. */
std::string temp_final_name(const std::string &temp)
{
    if (!temp_ok(temp)) return "";
    const std::string body = temp.substr(1);
    for (const char *tag : {".edit", ".merge"}) {
        const std::string t = tag;
        const std::size_t dot = body.find_last_of('.');
        if (body.size() > t.size() && body.compare(body.size() - t.size(), t.size(), t) == 0) return body.substr(0, body.size() - t.size());
        if (dot != std::string::npos && dot >= t.size() && body.compare(dot - t.size(), t.size(), t) == 0)
            return body.substr(0, dot - t.size()) + body.substr(dot);
    }
    return "";
}

struct StepState {
    bool failed = false;
    bool missing = false; /* a result is neither a temporary nor under its name: no original is deleted */
    std::vector<std::string> kept_locked, not_deleted;
    std::string why;
    void fail(const std::string &w)
    {
        failed = true;
        if (why.empty()) why = w;
    }
};

std::string err_text(const char *what, const std::string &name, int r)
{
    return std::string(what) + " " + name + ": " + std::strerror(-r);
}

/* Steps 3-6 (idempotent). True when everything is done and the record is gone. */
bool roll_forward(FileOps &ops, const std::string &folder, const Record &rec, StepState &st)
{
    /* 3. the renames (Replace: piece 1 over the original's name, atomic), then the folder synced */
    for (const auto &p : rec.renames) {
        const std::string tp = folder + "/" + p.first, np = folder + "/" + p.second;
        if (exists(ops, tp)) {
            const int r = ops.rename(tp, np);
            if (r < 0) st.fail(err_text("rename", p.first, r));
        } else if (!exists(ops, np)) {
            st.missing = true;
            std::fprintf(stderr, "[vhs] edit: %s is missing (neither %s nor the result): no original is deleted\n", p.second.c_str(),
                         p.first.c_str());
        }
    }
    if (const int r = ops.fsync_dir(folder); r < 0) st.fail(err_text("fsync", folder, r));
    if (st.failed) return false;

    /* 4. the journals, the lock list, the thumbnails and the cache */
    for (const auto &j : rec.journals) {
        Journal jr;
        journal_from_json(j.second, jr);
        if (const int r = journal_write(ops, folder, j.first, jr); r < 0) st.fail(err_text("journal", j.first, r));
    }
    if (!rec.unlock.empty()) {
        std::set<std::string> locks;
        if (!read_locks_sure(ops, folder, locks)) st.fail("the lock file cannot be read");
        else {
            bool changed = false;
            for (const std::string &n : rec.unlock) changed = locks.erase(n) > 0 || changed;
            if (changed)
                if (const int r = write_locks(ops, folder, locks); r < 0) st.fail(err_text("locks", ".locked", r));
        }
    }
    if (!rec.cache.empty() && !rec.forget.empty()) { /* best effort: both are keyed by size and mtime */
        for (const std::string &n : rec.forget) thumb_remove(ops, rec.cache, n);
        MetaCache mc;
        mc.load(ops, rec.cache + "/index.json");
        for (const std::string &n : rec.forget) mc.erase(n);
        mc.save(ops);
    }
    if (st.failed) return false;

    /* 5. the originals, only when every result is in place; never a locked one */
    if (!st.missing && !rec.remove.empty()) {
        std::set<std::string> locks;
        const bool sure = read_locks_sure(ops, folder, locks);
        for (const std::string &n : rec.remove) {
            if (!sure) {
                st.not_deleted.push_back(n);
                st.fail("the lock file cannot be read");
                continue;
            }
            if (locks.count(n)) {
                st.kept_locked.push_back(n);
                continue;
            }
            std::string why, jstem;
            Journal j;
            const int r = delete_scene(ops, folder, n, why);
            if (r < 0) {
                st.not_deleted.push_back(n);
                st.fail("delete " + n + ": " + why);
            } else if (find_journal(ops, folder, n, jstem, j)) { /* delete_scene does not report its journal write */
                st.fail("the journal " + jstem + " still lists " + n);
            }
        }
    }
    if (st.failed) return false;

    /* 6. the record goes */
    const int u = ops.unlink(folder + "/" + kRecordName);
    if (u < 0 && u != -ENOENT) {
        st.fail(err_text("unlink", kRecordName, u));
        return false;
    }
    if (const int r = ops.fsync_dir(folder); r < 0) {
        st.fail(err_text("fsync", folder, r));
        return false;
    }
    return true;
}

/* Twice: a failure that passes (EIO once, a full disk that a delete just freed) does not leave the record for the next start. */
bool roll_forward_twice(FileOps &ops, const std::string &folder, const Record &rec, StepState &st)
{
    st = StepState();
    if (roll_forward(ops, folder, rec, st)) return true;
    std::fprintf(stderr, "[vhs] edit: commit step failed (%s): trying again\n", st.why.c_str());
    st = StepState();
    return roll_forward(ops, folder, rec, st);
}

/* A record that cannot be read (never written half: it is renamed into place; so a damaged disk): nothing is deleted, each
 * temporary it may have listed (one not newer than the record: they were all complete before it) is renamed to the name it
 * stands for when that name is free, then the record goes. A temporary newer than the record is left to the orphan sweep. */
void finish_unreadable(FileOps &ops, const std::string &folder, const std::set<std::string> &keep, std::int64_t record_mtime,
                       std::vector<std::string> &named)
{
    std::vector<std::string> names;
    ops.list_dir(folder, names);
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        if (!temp_ok(n) || keep.count(n)) continue;
        StatInfo st;
        if (ops.stat(folder + "/" + n, st) != 0 || st.mtime > record_mtime) continue;
        const std::string to = temp_final_name(n);
        if (to.empty() || exists(ops, folder + "/" + to)) continue;
        if (ops.rename(folder + "/" + n, folder + "/" + to) == 0) named.push_back(to);
    }
    ops.fsync_dir(folder);
    ops.unlink(folder + "/" + kRecordName);
    ops.fsync_dir(folder);
}

CommitError error_of(int r)
{
    if (r == -ENOSPC || r == -EDQUOT) return CommitError::DiskFull;
    if (r == -EROFS || r == -EACCES || r == -EPERM) return CommitError::ReadOnly;
    return CommitError::WriteFailed;
}

const char *error_text(CommitError e)
{
    switch (e) {
    case CommitError::DiskFull: return kCutDiskFull;
    case CommitError::ReadOnly: return kCommitReadOnly;
    case CommitError::Locked: return kEditLocked;
    case CommitError::SourceChanged: return kCutSourceChanged;
    case CommitError::Pending: return kCommitPending;
    default: return kCutWriteFailed;
    }
}

} // namespace

const char *commit_mode_name(CommitMode m)
{
    switch (m) {
    case CommitMode::NewFiles: return "new";
    case CommitMode::ReplaceOriginal: return "replace";
    case CommitMode::MergeKeep: return "merge-keep";
    case CommitMode::MergeDelete: return "merge-delete";
    }
    return "new";
}

std::string edit_commit_path(const std::string &folder)
{
    return folder + "/" + kRecordName;
}

bool is_edit_temp_name(const std::string &n)
{
    if (n.size() < 2 || n[0] != '.') return false;
    if (n == std::string(kRecordName) + ".tmp") return true;
    for (const char *tag : {".edit", ".merge"}) {
        const std::string t = tag;
        if (n.size() > t.size() + 1 && n.compare(n.size() - t.size(), t.size(), t) == 0) return true;
        const std::size_t dot = n.find_last_of('.');
        if (dot == std::string::npos || dot < t.size() + 1) continue;
        std::string ext = n.substr(dot + 1);
        for (char &c : ext) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        if ((ext == "mkv" || ext == "mp4") && n.compare(dot - t.size(), t.size(), t) == 0) return true;
    }
    return false;
}

std::vector<CommitItem> commit_items(const CutResult &r)
{
    std::vector<CommitItem> out;
    if (!r.ok) return out;
    for (const CutPiece &p : r.pieces) out.push_back(CommitItem{base_name(p.temp_path), p.name, p.tl_frames});
    return out;
}

std::vector<CommitItem> commit_items(const JoinResult &r)
{
    std::vector<CommitItem> out;
    if (!r.ok) return out;
    for (const JoinPart &p : r.parts) out.push_back(CommitItem{base_name(p.temp_path), p.name, p.tl_frames});
    return out;
}

CommitOutcome run_commit(const CommitEnv &env, const CommitRequest &req)
{
    FileOps &ops = env.ops ? *env.ops : posix_file_ops();
    Clock &clock = env.clock ? *env.clock : system_clock();
    const std::string &folder = req.folder;
    CommitOutcome out;
    auto drop_temps = [&] {
        for (const CommitItem &it : req.items)
            if (temp_ok(it.temp)) ops.unlink(folder + "/" + it.temp);
        ops.fsync_dir(folder);
    };
    auto refuse = [&](CommitError e, const std::string &detail) {
        drop_temps();
        out.ok = false;
        out.error = e;
        out.text = error_text(e);
        out.detail = detail;
        std::fprintf(stderr, "[vhs] edit: commit refused: %s\n", detail.c_str());
        return out;
    };

    /* the request */
    const bool merge = req.mode == CommitMode::MergeKeep || req.mode == CommitMode::MergeDelete;
    const std::size_t n = req.items.size();
    bool bad = folder.empty() || n == 0 || (merge ? req.sources.size() < 2 : req.sources.size() != 1);
    for (const CommitItem &it : req.items) bad = bad || !temp_ok(it.temp) || !plain_name(it.name);
    for (const CommitSource &s : req.sources) bad = bad || !plain_name(s.name);
    if (bad) return refuse(CommitError::BadRequest, "bad request");
    const std::string &src = req.sources.front().name;

    /* (0) a record this run left (a commit that failed twice): finished first, never overwritten */
    if (StatInfo rst; ops.stat(edit_commit_path(folder), rst) == 0) {
        std::string text;
        Record old;
        if (read_small_file(ops, edit_commit_path(folder), text) == 0 && record_from_json(text, old)) {
            StepState st;
            roll_forward_twice(ops, folder, old, st);
        } else {
            std::set<std::string> ours;
            for (const CommitItem &it : req.items) ours.insert(it.temp);
            std::vector<std::string> named;
            finish_unreadable(ops, folder, ours, rst.mtime, named);
        }
        if (exists(ops, edit_commit_path(folder))) return refuse(CommitError::WriteFailed, "an earlier edit's record could not be finished");
    }

    /* (1) the sources as the engines read them */
    for (const CommitSource &s : req.sources) {
        if (s.size == 0 && s.mtime == 0) continue;
        StatInfo st;
        const int r = ops.stat(folder + "/" + s.name, st);
        if (r < 0 || (s.size != 0 && st.size != s.size) || (s.mtime != 0 && st.mtime != s.mtime))
            return refuse(CommitError::SourceChanged, s.name + (r < 0 ? ": gone" : ": size or mtime changed"));
    }
    std::set<std::string> locks;
    const bool locks_sure = read_locks_sure(ops, folder, locks);
    if (req.mode == CommitMode::ReplaceOriginal && (req.sources.front().locked || !locks_sure || locks.count(src)))
        return refuse(CommitError::Locked, src + " is locked");

    /* the final names */
    std::set<std::string> ours, chosen;
    for (const CommitItem &it : req.items) ours.insert(it.temp);
    auto taken = [&](const std::string &name) {
        if (chosen.count(name) || exists(ops, folder + "/" + name)) return true;
        for (const std::string &t : {edit_temp_name(name), merge_temp_name(name)})
            if (!ours.count(t) && exists(ops, folder + "/" + t)) return true;
        return false;
    };
    std::vector<std::string> finals(n);
    if (merge) {
        bool any = false;
        for (const CommitItem &it : req.items) any = any || taken(it.name);
        for (std::size_t i = 0; i < n; ++i) finals[i] = req.items[i].name;
        SceneName sn;
        for (int tries = 0; any && tries < 20; ++tries) {
            if (!parse_scene_name(req.items[0].name, sn)) return refuse(CommitError::WriteFailed, "the merge's name " + req.items[0].name + " is taken");
            int number = 0;
            if (const int r = next_scene_number(ops, folder, number); r < 0) return refuse(error_of(r), err_text("counter", ".counter", r));
            sn.number = number;
            sn.part = 1;
            const std::string base = format_scene_name(sn);
            any = false;
            for (std::size_t i = 0; i < n; ++i) {
                finals[i] = merge_part_name(base, static_cast<int>(i) + 1);
                any = any || taken(finals[i]);
            }
        }
        if (any) return refuse(CommitError::WriteFailed, "no free number for the merge");
        chosen.insert(finals.begin(), finals.end());
    } else if (req.mode == CommitMode::ReplaceOriginal) {
        /* piece 1 over the source's name; pieces 2 .. the next free -cutN names (the one piece 1 was written for is free again) */
        finals[0] = src;
        chosen.insert(src);
        const std::vector<std::string> v = cut_names(src, static_cast<int>(n - 1), taken);
        if (v.size() != n - 1) return refuse(CommitError::WriteFailed, "no free name for every piece");
        for (std::size_t i = 1; i < n; ++i) {
            finals[i] = v[i - 1];
            chosen.insert(v[i - 1]);
        }
    } else {
        for (std::size_t i = 0; i < n; ++i) {
            std::string want = req.items[i].name;
            if (taken(want)) { /* taken meanwhile: the next free -cutN */
                const std::vector<std::string> v = cut_names(src, 1, taken);
                if (v.empty()) return refuse(CommitError::WriteFailed, "no free name for " + want);
                want = v[0];
            }
            finals[i] = want;
            chosen.insert(want);
        }
    }

    /* the record */
    Record rec;
    rec.mode = req.mode;
    rec.cache = req.cache_dir;
    for (std::size_t i = 0; i < n; ++i) rec.renames.emplace_back(req.items[i].temp, finals[i]);
    rec.unlock = finals;
    rec.forget = finals;
    if (req.mode == CommitMode::MergeDelete) {
        std::set<std::string> seen;
        for (const CommitSource &s : req.sources) {
            if (!seen.insert(s.name).second) continue;
            if (s.locked || !locks_sure || locks.count(s.name)) rec.locked.push_back(s.name);
            else {
                rec.remove.push_back(s.name);
                rec.forget.push_back(s.name);
            }
        }
    }
    /* the time-lapse journals: each result its own closed "timelapse" journal with its own count (a merge: one for its parts);
     * Replace: the original's journal with the new count */
    Journal srcj;
    std::string srcj_stem;
    const bool src_journal = find_journal(ops, folder, src, srcj_stem, srcj);
    auto tl_journal = [&](const std::vector<std::string> &parts, int frames) {
        Journal j;
        j.state = "closed";
        j.kind = "timelapse";
        j.file = parts.front();
        j.parts = parts;
        j.frames = std::max(1, frames);
        j.started = src_journal && srcj.started > 0 ? srcj.started : clock.wall_s();
        j.interval_s = src_journal && srcj.timelapse() ? srcj.interval_s : 0;
        return j;
    };
    if (merge) {
        int frames = 0;
        bool all = true;
        for (const CommitItem &it : req.items) {
            frames += it.tl_frames;
            all = all && it.tl_frames > 0;
        }
        if (all) rec.journals.emplace_back(stem_of(finals[0]), journal_to_json(tl_journal(finals, frames)));
    } else {
        for (std::size_t i = 0; i < n; ++i) {
            const int frames = req.items[i].tl_frames;
            if (frames <= 0) continue;
            if (req.mode == CommitMode::ReplaceOriginal && i == 0 && src_journal) {
                Journal j = srcj;
                if (j.parts.size() <= 1) j.frames = frames;
                else if (req.sources.front().own_tl_frames > 0) j.frames = std::max(1, j.frames - req.sources.front().own_tl_frames + frames);
                if (j.timelapse()) rec.journals.emplace_back(srcj_stem, journal_to_json(j));
                continue;
            }
            rec.journals.emplace_back(stem_of(finals[i]), journal_to_json(tl_journal({finals[i]}, frames)));
        }
    }
    if (req.mode == CommitMode::ReplaceOriginal) rec.unlock.erase(rec.unlock.begin()); /* the source was not locked (checked) */

    /* (2) the record, atomically: from here on the commit only goes forward */
    const int w = atomic_write_file(ops, edit_commit_path(folder), record_to_json(rec));
    if (w < 0) {
        if (!exists(ops, edit_commit_path(folder))) {
            ops.unlink(edit_commit_path(folder) + ".tmp");
            return refuse(error_of(w), err_text("record", kRecordName, w));
        }
        /* renamed into place, only the folder's fsync failed: the record is complete, so the commit goes on */
        std::fprintf(stderr, "[vhs] edit: %s: going on\n", err_text("record", kRecordName, w).c_str());
    }

    /* (3-6) */
    StepState st;
    const bool done = roll_forward_twice(ops, folder, rec, st);
    out.names = finals;
    out.kept_locked = rec.locked;
    out.kept_locked.insert(out.kept_locked.end(), st.kept_locked.begin(), st.kept_locked.end());
    out.not_deleted = st.not_deleted;
    if (!done) {
        out.ok = false;
        out.error = CommitError::Pending;
        out.text = kCommitPending;
        out.detail = st.why;
        std::fprintf(stderr, "[vhs] edit: commit left for the next start: %s\n", st.why.c_str());
        return out;
    }
    out.ok = true;
    out.detail = st.missing ? "a result was missing: no original deleted" : "";
    std::fprintf(stderr, "[vhs] edit: committed (%s): %zu result(s), %zu original(s) deleted, %zu locked kept\n", commit_mode_name(req.mode), n,
                 rec.remove.size() - st.kept_locked.size(), out.kept_locked.size());
    return out;
}

RecoverReport recover_edits(FileOps &ops, const std::string &folder, std::int64_t run_start_s)
{
    RecoverReport rep;
    std::set<std::string> listed;
    const std::string rp = edit_commit_path(folder);
    StatInfo rst;
    if (ops.stat(rp, rst) == 0) {
        std::string text;
        Record rec;
        const bool readable = read_small_file(ops, rp, text) == 0 && record_from_json(text, rec);
        if (readable)
            for (const auto &p : rec.renames) listed.insert(p.first);
        if (rst.mtime < run_start_s) {
            if (readable) {
                StepState st;
                const bool done = roll_forward_twice(ops, folder, rec, st);
                rep.kind = RecoverKind::Finished;
                for (const auto &p : rec.renames) rep.names.push_back(p.second);
                rep.kept_locked = rec.locked;
                rep.kept_locked.insert(rep.kept_locked.end(), st.kept_locked.begin(), st.kept_locked.end());
                rep.pending = !done;
                rep.detail = done ? (st.missing ? "a result was missing: no original deleted" : "rolled forward") : st.why;
            } else {
                finish_unreadable(ops, folder, {}, rst.mtime, rep.names);
                rep.kind = RecoverKind::Finished;
                rep.detail = "unreadable record: temporaries renamed to their own names";
            }
        } else {
            rep.detail = "a record of this run: left alone";
        }
    }
    /* roll back, and the orphans: every temporary no record lists, older than this run */
    std::vector<std::string> names;
    ops.list_dir(folder, names);
    for (const std::string &n : names) {
        if (!is_edit_temp_name(n) || listed.count(n)) continue;
        StatInfo st;
        if (ops.stat(folder + "/" + n, st) != 0 || st.mtime >= run_start_s) continue;
        if (ops.unlink(folder + "/" + n) == 0) {
            ++rep.temps_removed;
            std::fprintf(stderr, "[vhs] edit: removed the unfinished file %s\n", n.c_str());
        }
    }
    if (rep.temps_removed > 0) {
        ops.fsync_dir(folder);
        if (rep.kind == RecoverKind::Nothing) rep.kind = RecoverKind::Cancelled;
    }
    if (rep.kind != RecoverKind::Nothing)
        std::fprintf(stderr, "[vhs] edit: recovery at start: %s (%s), %d temporary file(s) removed\n",
                     rep.kind == RecoverKind::Finished ? "finished" : "cancelled", rep.detail.c_str(), rep.temps_removed);
    return rep;
}

const char *recover_notice(const RecoverReport &r)
{
    if (r.kind == RecoverKind::Finished && !r.pending) return kEditRecovered;
    if (r.kind == RecoverKind::Cancelled) return kEditRolledBack;
    return "";
}

} // namespace vhs
