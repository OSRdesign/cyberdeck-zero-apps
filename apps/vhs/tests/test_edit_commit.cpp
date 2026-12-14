/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, 0.8.0 (Edit and Merge, report 065 task E5), group `editcommit`: the commit of an edit's or a merge's temporaries
 * and its recovery at start (core/edit/commit.hpp).
 *   the sweep   seven saves (new files with one and three pieces, a time-lapse's; Replace with one piece and with three of a
 *               time-lapse; Merge keeping, deleting with a locked original and a two-part recording, deleting two
 *               time-lapses): a FileOps that fails every file operation in turn (EIO, ENOSPC) or "kills" VHS there (that
 *               operation and every later one never happen), then recover_edits() with the real files; afterwards either the
 *               originals byte-identical and no result, or every result complete under its final name (the originals gone only
 *               when asked and not locked); never another visible file, no temporary, journals that list only files there and
 *               the TIME-LAPSE marks with the results' own counts. Also a kill at every step of the recovery itself after a
 *               kill at every step of the commit (two saves)
 *   the cases   ENOSPC at rename time (once, and every time: left for the next start), a name taken meanwhile (cut, Replace,
 *               merge: the next free name, a new number from the counter), a source changed (Replace and Merge refused), a
 *               locked source (Replace refused; Merge Delete keeps it), a read-only folder (fake and real), thumbnails, the
 *               cache and a stale lock entry, the run-start guard, an unreadable record, a pending record finished by the next
 *               commit, bad requests, the names of the temporaries
 *   end to end  real files from the build box's FFmpeg (tiny MJPEG MKV, with and without AAC, and time-lapses) through
 *               run_cut -> run_commit and run_join -> run_commit
 */
#include "check.hpp"

#include "edit/commit.hpp"
#include "edit/cut.hpp"
#include "edit/join.hpp"
#include "edit/plan.hpp"
#include "edit/texts.hpp"
#include "modes/formats.hpp"
#include "record/av_libs.hpp"
#include "record/journal.hpp"
#include "record/mkv_writer.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "scenes/json.hpp"
#include "scenes/locks.hpp"
#include "scenes/naming.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

using namespace vhs;

namespace {

/* ------------------------------------------------------------------------------------------------ the seams */

/* posix_file_ops() with a fault at the n-th operation that changes the disk (open for writing, write, sync, truncate, close of
 * a written file, rename, unlink, mkdir, rmdir): Fail returns `err` there once; Kill makes it and every later call fail and do
 * nothing (VHS is gone); ReadOnly fails every such operation with EROFS. Syncs are counted but not made (speed). */
class FaultOps : public FileOps {
public:
    enum Mode { None, Fail, Kill, ReadOnly };
    FileOps &real = posix_file_ops();
    Mode mode = None;
    int at = -1;
    int err = -EIO;
    int rename_err = 0;      /* renames fail with this ... */
    int rename_fails = 0;    /* ... this many times (-1: always) */
    int count = 0;           /* the operations that change the disk, so far */
    bool dead = false;
    std::set<int> wfds;

    int gate()
    {
        if (dead) return -EIO;
        const int k = count++;
        if (mode == ReadOnly) return -EROFS;
        if (k == at && mode == Kill) {
            dead = true;
            return -EIO;
        }
        if (k == at && mode == Fail) return err;
        return 0;
    }
    int rgate() const { return dead ? -EIO : 0; }

    int open(const std::string &p, int f, int m) override
    {
        if (f & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC)) {
            if (const int g = gate()) return g;
            const int fd = real.open(p, f, m);
            if (fd >= 0) wfds.insert(fd);
            return fd;
        }
        if (const int g = rgate()) return g;
        return real.open(p, f, m);
    }
    int close(int fd) override
    {
        const bool w = wfds.erase(fd) > 0;
        const int g = w ? gate() : rgate();
        const int r = real.close(fd); /* always closed: no descriptor leaks from a "kill" */
        return g ? g : r;
    }
    ssize_t write(int fd, const void *b, size_t n) override
    {
        if (const int g = gate()) return g;
        return real.write(fd, b, n);
    }
    ssize_t pwrite(int fd, const void *b, size_t n, uint64_t o) override
    {
        if (const int g = gate()) return g;
        return real.pwrite(fd, b, n, o);
    }
    ssize_t pread(int fd, void *b, size_t n, uint64_t o) override
    {
        if (const int g = rgate()) return g;
        return real.pread(fd, b, n, o);
    }
    int fdatasync(int) override { return gate(); }
    int fsync(int) override { return gate(); }
    int ftruncate(int fd, uint64_t l) override
    {
        if (const int g = gate()) return g;
        return real.ftruncate(fd, l);
    }
    int fstat(int fd, StatInfo &s) override
    {
        if (const int g = rgate()) return g;
        return real.fstat(fd, s);
    }
    int stat(const std::string &p, StatInfo &s) override
    {
        if (const int g = rgate()) return g;
        return real.stat(p, s);
    }
    int rename(const std::string &a, const std::string &b) override
    {
        if (const int g = gate()) return g;
        const std::string from = a.substr(a.find_last_of('/') + 1);
        if (rename_err && rename_fails != 0 && is_edit_temp_name(from) && from != ".edit-commit.json.tmp") { /* a result's rename */
            if (rename_fails > 0) --rename_fails;
            return rename_err;
        }
        return real.rename(a, b);
    }
    int unlink(const std::string &p) override
    {
        if (const int g = gate()) return g;
        return real.unlink(p);
    }
    int mkdir(const std::string &p) override
    {
        if (const int g = gate()) return g;
        return real.mkdir(p);
    }
    int rmdir(const std::string &p) override
    {
        if (const int g = gate()) return g;
        return real.rmdir(p);
    }
    int fsync_dir(const std::string &) override { return gate(); }
    int list_dir(const std::string &p, std::vector<std::string> &n) override
    {
        if (const int g = rgate()) return g;
        return real.list_dir(p, n);
    }
    int free_space(const std::string &p, uint64_t &a) override
    {
        if (const int g = rgate()) return g;
        return real.free_space(p, a);
    }
};

class FixedClock : public Clock {
public:
    uint64_t mono_ms() override { return 1000; }
    int64_t wall_s() override { return 1800000000; }
    void sleep_ms(uint32_t) override {}
};

std::string slurp(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

bool there(const std::string &path)
{
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

void set_mtime(const std::string &path, time_t t)
{
    struct utimbuf u;
    u.actime = u.modtime = t;
    ::utime(path.c_str(), &u);
}

std::vector<std::string> listing(const std::string &d)
{
    std::vector<std::string> n;
    posix_file_ops().list_dir(d, n);
    std::sort(n.begin(), n.end());
    return n;
}

int edit_temps(const std::string &d)
{
    int k = 0;
    for (const std::string &n : listing(d)) k += is_edit_temp_name(n) || n == ".edit-commit.json";
    return k;
}

std::string tl_journal_json(const std::vector<std::string> &parts, int frames)
{
    Journal j;
    j.state = "closed";
    j.kind = "timelapse";
    j.series = "";
    j.file = parts.front();
    j.parts = parts;
    j.frames = frames;
    j.started = 1790000000;
    j.interval_s = 10;
    return journal_to_json(j);
}

std::string rec_journal_json(const std::vector<std::string> &parts, bool repaired)
{
    Journal j;
    j.state = "closed";
    j.file = parts.front();
    j.parts = parts;
    j.started = 1790000000;
    j.repaired = repaired;
    return journal_to_json(j);
}

std::string stem(const std::string &n)
{
    return n.substr(0, n.find_last_of('.'));
}

/* ------------------------------------------------------------------------------------------------ the saves */

struct Scn {
    const char *tag = "";
    CommitMode mode = CommitMode::NewFiles;
    std::vector<std::pair<std::string, std::string>> sources; /* name, bytes */
    std::set<std::string> locked;
    std::vector<CommitItem> items;
    std::vector<std::string> bytes;                            /* each item's */
    std::vector<std::string> finals;                           /* the names expected */
    std::vector<std::pair<std::string, std::string>> journals; /* stem, JSON (set up before) */
    std::map<std::string, int> tl_after;                       /* committed: a visible name's TIME-LAPSE count (0 none) */
};

const std::string S = "scene_014_20261114-185200", T = "scene_030_20261201-080000";

std::vector<Scn> saves()
{
    std::vector<Scn> v;
    {
        Scn s;
        s.tag = "new-1";
        s.sources = {{S + ".mkv", "SOURCE 14 with sound"}};
        s.items = {{"." + S + "-cut1.edit.mkv", S + "-cut1.mkv", 0}};
        s.bytes = {"PIECE 1 of 14"};
        s.finals = {S + "-cut1.mkv"};
        v.push_back(s);
    }
    {
        Scn s;
        s.tag = "new-3-timelapse";
        s.sources = {{T + ".mkv", "TIMELAPSE 30 (90 frames)"}};
        s.journals = {{T, tl_journal_json({T + ".mkv"}, 90)}};
        for (int i = 1; i <= 3; ++i) {
            s.items.push_back({"." + T + "-cut" + std::to_string(i) + ".edit.mkv", T + "-cut" + std::to_string(i) + ".mkv", 40 - 10 * i});
            s.bytes.push_back("TL PIECE " + std::to_string(i));
            s.finals.push_back(T + "-cut" + std::to_string(i) + ".mkv");
            s.tl_after[s.finals.back()] = 40 - 10 * i;
        }
        s.tl_after[T + ".mkv"] = 90;
        v.push_back(s);
    }
    {
        Scn s;
        s.tag = "replace-1";
        s.mode = CommitMode::ReplaceOriginal;
        s.sources = {{S + ".mkv", "SOURCE 14 repaired"}};
        s.journals = {{S, rec_journal_json({S + ".mkv"}, true)}};
        s.items = {{"." + S + "-cut1.edit.mkv", S + "-cut1.mkv", 0}};
        s.bytes = {"TRIMMED 14"};
        s.finals = {S + ".mkv"};
        v.push_back(s);
    }
    {
        Scn s;
        s.tag = "replace-3-timelapse";
        s.mode = CommitMode::ReplaceOriginal;
        s.sources = {{T + ".mkv", "TIMELAPSE 30 (90 frames)"}};
        s.journals = {{T, tl_journal_json({T + ".mkv"}, 90)}};
        for (int i = 1; i <= 3; ++i) {
            s.items.push_back({"." + T + "-cut" + std::to_string(i) + ".edit.mkv", T + "-cut" + std::to_string(i) + ".mkv", 40 - 10 * i});
            s.bytes.push_back("TL PIECE " + std::to_string(i));
        }
        s.finals = {T + ".mkv", T + "-cut1.mkv", T + "-cut2.mkv"};
        s.tl_after = {{T + ".mkv", 30}, {T + "-cut1.mkv", 20}, {T + "-cut2.mkv", 10}};
        v.push_back(s);
    }
    const std::string A = "scene_020_20261210-100000.mkv", B = "scene_021_20261210-110000.mkv", C1 = "scene_023_20261211-090000.mkv",
                      C2 = "scene_023_20261211-090000_p2.mkv", M = "scene_024_20261213-153000";
    {
        Scn s;
        s.tag = "merge-keep";
        s.mode = CommitMode::MergeKeep;
        s.sources = {{A, "SCENE 20"}, {B, "SCENE 21"}};
        s.items = {{"." + M + ".merge.mkv", M + ".mkv", 0}};
        s.bytes = {"MERGED 20+21"};
        s.finals = {M + ".mkv"};
        v.push_back(s);
    }
    {
        Scn s;
        s.tag = "merge-delete-locked";
        s.mode = CommitMode::MergeDelete;
        s.sources = {{A, "SCENE 20"}, {B, "SCENE 21 locked"}, {C1, "SCENE 23 part 1"}, {C2, "SCENE 23 part 2"}};
        s.locked = {B};
        s.journals = {{stem(A), rec_journal_json({A}, false)}, {stem(C1), rec_journal_json({C1, C2}, true)}};
        s.items = {{"." + M + ".merge.mkv", M + ".mkv", 0}, {"." + M + "_p2.merge.mkv", M + "_p2.mkv", 0}};
        s.bytes = {"MERGED part 1", "MERGED part 2"};
        s.finals = {M + ".mkv", M + "_p2.mkv"};
        v.push_back(s);
    }
    {
        Scn s;
        s.tag = "merge-delete-timelapse";
        s.mode = CommitMode::MergeDelete;
        const std::string t1 = "scene_040_nodate.mkv", t2 = "scene_041_nodate.mkv";
        s.sources = {{t1, "TL 40"}, {t2, "TL 41"}};
        s.journals = {{stem(t1), tl_journal_json({t1}, 45)}, {stem(t2), tl_journal_json({t2}, 20)}};
        s.items = {{"." + M + ".merge.mkv", M + ".mkv", 65}};
        s.bytes = {"MERGED TL 65"};
        s.finals = {M + ".mkv"};
        s.tl_after = {{M + ".mkv", 65}};
        v.push_back(s);
    }
    return v;
}

bool merge_delete(const Scn &s) { return s.mode == CommitMode::MergeDelete; }

/* rm -rf without a shell (the sweep sets a folder up thousands of times) */
void wipe(const std::string &p)
{
    struct stat st;
    if (::lstat(p.c_str(), &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        std::vector<std::string> names;
        posix_file_ops().list_dir(p, names);
        for (const std::string &n : names) wipe(p + "/" + n);
        ::rmdir(p.c_str());
    } else {
        ::unlink(p.c_str());
    }
}

/* The folder as an engine left it: the sources, their journals and locks, the verified temporaries, a cache. */
CommitRequest setup(const std::string &d, const Scn &s)
{
    wipe(d);
    make_dirs(d + "/.journal");
    make_dirs(d + "/cache/thumbs");
    for (const auto &src : s.sources) write_file(d + "/" + src.first, src.second);
    for (const auto &j : s.journals) write_file(d + "/.journal/" + j.first + ".json", j.second);
    if (!s.locked.empty()) {
        std::string t;
        for (const std::string &n : s.locked) t += n + "\n";
        write_file(d + "/.locked", t);
    }
    for (std::size_t i = 0; i < s.items.size(); ++i) write_file(d + "/" + s.items[i].temp, s.bytes[i]);
    CommitRequest q;
    q.folder = d;
    q.cache_dir = d + "/cache";
    q.mode = s.mode;
    q.items = s.items;
    for (const auto &src : s.sources) {
        CommitSource c;
        c.name = src.first;
        StatInfo st;
        posix_file_ops().stat(d + "/" + src.first, st);
        c.size = st.size;
        c.mtime = st.mtime;
        c.locked = s.locked.count(src.first) != 0;
        q.sources.push_back(c);
    }
    return q;
}

/* The invariant (header). committed: which of the two states the folder is in. */
bool check_state(const std::string &d, const Scn &s, std::string &why, bool &committed)
{
    if (edit_temps(d) != 0) {
        why = "a temporary or the record is left";
        return false;
    }
    std::set<std::string> visible;
    for (const std::string &n : listing(d))
        if (n[0] != '.' && n != "cache") visible.insert(n);
    /* rolled back: every source as it was, nothing else */
    std::set<std::string> a;
    bool is_a = true;
    for (const auto &src : s.sources) {
        a.insert(src.first);
        is_a = is_a && slurp(d + "/" + src.first) == src.second && there(d + "/" + src.first);
    }
    is_a = is_a && visible == a;
    /* committed: every result, the sources kept or gone as asked */
    std::set<std::string> b;
    bool is_b = true;
    for (std::size_t i = 0; i < s.finals.size(); ++i) {
        b.insert(s.finals[i]);
        is_b = is_b && there(d + "/" + s.finals[i]) && slurp(d + "/" + s.finals[i]) == s.bytes[i];
    }
    for (const auto &src : s.sources) {
        if (s.mode == CommitMode::ReplaceOriginal) continue; /* its name holds piece 1 (above) */
        if (merge_delete(s) && !s.locked.count(src.first)) continue;
        b.insert(src.first);
        is_b = is_b && there(d + "/" + src.first) && slurp(d + "/" + src.first) == src.second;
    }
    is_b = is_b && visible == b;
    if (is_a == is_b) {
        why = is_a ? "both states" : "neither the originals alone nor every result";
        std::string list;
        for (const std::string &n : visible) list += " " + n;
        why += ":" + list;
        return false;
    }
    committed = is_b;
    /* the journals: their parts are there; the rolled-back ones as they were */
    std::vector<std::string> js;
    posix_file_ops().list_dir(d + "/.journal", js);
    for (const std::string &jn : js) {
        if (jn.size() < 6 || jn.compare(jn.size() - 5, 5, ".json") != 0) continue;
        Journal j;
        if (!journal_read(posix_file_ops(), d + "/.journal/" + jn, j)) {
            why = "journal " + jn + " unreadable";
            return false;
        }
        for (const std::string &p : j.parts)
            if (!visible.count(p)) {
                why = "journal " + jn + " lists " + p + ", which is not there";
                return false;
            }
    }
    if (!committed)
        for (const auto &j : s.journals)
            if (slurp(d + "/.journal/" + j.first + ".json") != j.second) {
                why = "journal " + j.first + " changed by a rolled-back save";
                return false;
            }
    /* the TIME-LAPSE marks */
    std::map<std::string, int> marks;
    for (const SceneEntry &e : list_scenes(posix_file_ops(), d)) marks[e.name] = e.tl_frames;
    if (committed)
        for (const auto &t : s.tl_after)
            if (marks[t.first] != t.second) {
                why = t.first + ": TIME-LAPSE " + std::to_string(marks[t.first]) + ", expected " + std::to_string(t.second);
                return false;
            }
    for (const auto &t : marks)
        if (committed && !s.tl_after.count(t.first) && t.second != 0) {
            why = t.first + ": an unexpected TIME-LAPSE mark";
            return false;
        }
    /* a locked source stays locked */
    const std::set<std::string> locks = read_locks(posix_file_ops(), d);
    for (const std::string &n : s.locked)
        if (!locks.count(n)) {
            why = n + " lost its lock";
            return false;
        }
    return true;
}

/* ------------------------------------------------------------------------------------------------ the sweep */

/* VHS_COMMIT_SWEEP_STEP=N runs every Nth fault point only (the sanitizer runs); unset or 1: every one */
int sweep_step()
{
    const char *e = std::getenv("VHS_COMMIT_SWEEP_STEP");
    const int n = e ? std::atoi(e) : 1;
    return n > 1 ? n : 1;
}

void sweep()
{
    const int step = sweep_step();
    if (step > 1) std::fprintf(stderr, "editcommit: the sweep runs every %dth fault point (VHS_COMMIT_SWEEP_STEP)\n", step);
    const std::string base = make_temp_dir("editcommit");
    const std::string d = base + "/vhs-folder";
    FixedClock clk;
    for (const Scn &s : saves()) {
        /* a clean run: committed, and the number of operations */
        CommitRequest q = setup(d, s);
        FaultOps f0;
        const CommitOutcome ok = run_commit(CommitEnv{&f0, &clk}, q);
        CHECK(ok.ok);
        CHECK_EQ(ok.names, s.finals);
        std::string why;
        bool committed = false;
        CHECK(check_state(d, s, why, committed));
        CHECK(committed);
        if (!why.empty()) std::fprintf(stderr, "editcommit: %s clean run: %s\n", s.tag, why.c_str());
        const int n = f0.count;
        if (merge_delete(s)) {
            CHECK_EQ(ok.kept_locked.size(), s.locked.size());
        }
        /* every operation: EIO once, ENOSPC once, a kill */
        struct Fault {
            FaultOps::Mode mode;
            int err;
            const char *name;
        };
        int bad = 0, pending_after_one_fault = 0, runs = 0, rolled_back = 0;
        for (const Fault &fault : {Fault{FaultOps::Fail, -EIO, "EIO"}, Fault{FaultOps::Fail, -ENOSPC, "ENOSPC"}, Fault{FaultOps::Kill, 0, "kill"}}) {
            for (int k = 0; k < n; k += step) {
                q = setup(d, s);
                FaultOps f;
                f.mode = fault.mode;
                f.at = k;
                f.err = fault.err;
                const CommitOutcome o = run_commit(CommitEnv{&f, &clk}, q);
                if (fault.mode == FaultOps::Fail && o.error == CommitError::Pending) ++pending_after_one_fault;
                if (fault.mode == FaultOps::Fail && !o.ok && o.text.empty()) ++bad;
                const RecoverReport rr = recover_edits(posix_file_ops(), d);
                ++runs;
                std::string w;
                bool c = false;
                const bool good = check_state(d, s, w, c);
                /* a failure the commit reported must have kept nothing; a success everything */
                const bool agrees = fault.mode == FaultOps::Kill || o.error == CommitError::Pending || o.ok == c;
                if (!good || !agrees) {
                    if (++bad <= 6)
                        std::fprintf(stderr, "editcommit: %s, %s at operation %d of %d: %s%s (commit %s, recovery %d)\n", s.tag, fault.name, k, n,
                                     good ? "" : w.c_str(), agrees ? "" : " the outcome disagrees with the folder", o.ok ? "ok" : o.detail.c_str(),
                                     static_cast<int>(rr.kind));
                }
                rolled_back += !c;
            }
        }
        std::fprintf(stderr, "editcommit: %-24s %3d operations, %4d faulted runs, %3d rolled back, the rest finished\n", s.tag, n, runs, rolled_back);
        CHECK_EQ(bad, 0);
        CHECK_EQ(pending_after_one_fault, 0); /* one failure is retried at once */
        CHECK(rolled_back > 0 && rolled_back < runs);
    }
    /* a kill during the recovery itself, after a kill at every step of the commit */
    for (const Scn &s : saves()) {
        if (std::string(s.tag) != "replace-3-timelapse" && std::string(s.tag) != "merge-delete-locked") continue;
        CommitRequest q = setup(d, s);
        FaultOps f0;
        run_commit(CommitEnv{&f0, &clk}, q);
        const int n = f0.count;
        int bad = 0, runs = 0;
        for (int k = 0; k < n; k += step) {
            /* the recovery's own operations after this kill */
            q = setup(d, s);
            FaultOps fk;
            fk.mode = FaultOps::Kill;
            fk.at = k;
            run_commit(CommitEnv{&fk, &clk}, q);
            FaultOps count;
            recover_edits(count, d);
            const int m = count.count;
            for (int j = 0; j < m; j += step) {
                q = setup(d, s);
                FaultOps a;
                a.mode = FaultOps::Kill;
                a.at = k;
                run_commit(CommitEnv{&a, &clk}, q);
                FaultOps b;
                b.mode = FaultOps::Kill;
                b.at = j;
                recover_edits(b, d);
                recover_edits(posix_file_ops(), d);
                ++runs;
                std::string w;
                bool c = false;
                if (!check_state(d, s, w, c) && ++bad <= 6)
                    std::fprintf(stderr, "editcommit: %s, kill at commit step %d then at recovery step %d: %s\n", s.tag, k, j, w.c_str());
            }
        }
        std::fprintf(stderr, "editcommit: %-24s %4d runs with a kill in the recovery too\n", s.tag, runs);
        CHECK_EQ(bad, 0);
        CHECK(runs > 0);
    }
    rm_tree(base);
}

/* ------------------------------------------------------------------------------------------------ the cases */

const Scn &scn(const std::vector<Scn> &v, const char *tag)
{
    for (const Scn &s : v)
        if (std::string(s.tag) == tag) return s;
    return v.front();
}

void cases()
{
    const std::vector<Scn> v = saves();
    const std::string base = make_temp_dir("editcommit");
    const std::string d = base + "/vhs-folder";
    FixedClock clk;
    std::string why;
    bool c = false;

    /* the names of the temporaries */
    CHECK(is_edit_temp_name(".scene_014_20261114-185200-cut1.edit.mkv"));
    CHECK(is_edit_temp_name(".scene_022_20261213-153000_p2.merge.mp4"));
    CHECK(is_edit_temp_name(".clip.edit"));
    CHECK(is_edit_temp_name(".edit-commit.json.tmp"));
    CHECK(!is_edit_temp_name(".edit-commit.json"));
    CHECK(!is_edit_temp_name("scene_014.edit.mkv"));
    CHECK(!is_edit_temp_name(".scene_007-h264.part.mp4"));
    CHECK(!is_edit_temp_name(".scene_007.repair.mkv"));
    CHECK(!is_edit_temp_name(".scene_007.build.mkv"));
    CHECK(!is_edit_temp_name(".notes.edit.txt"));
    CHECK(!is_edit_temp_name(".edit.mkv"));
    CHECK_EQ(std::string(commit_mode_name(CommitMode::MergeDelete)), std::string("merge-delete"));
    CHECK_EQ(edit_commit_path("/x/VHS"), std::string("/x/VHS/.edit-commit.json"));
    CHECK_EQ(std::string(recover_notice(RecoverReport())), std::string());
    {
        CutResult r;
        r.ok = true;
        CutPiece p;
        p.name = "a-cut1.mkv";
        p.temp_path = "/x/.a-cut1.edit.mkv";
        p.tl_frames = 7;
        r.pieces.push_back(p);
        const std::vector<CommitItem> it = commit_items(r);
        CHECK(it.size() == 1 && it[0].temp == ".a-cut1.edit.mkv" && it[0].name == "a-cut1.mkv" && it[0].tl_frames == 7);
        r.ok = false;
        CHECK(commit_items(r).empty());
    }

    /* bad requests: refused, the temporaries removed */
    {
        CommitRequest q = setup(d, scn(v, "new-1"));
        q.items.clear();
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{nullptr, &clk}, q).error), static_cast<int>(CommitError::BadRequest));
        q = setup(d, scn(v, "new-1"));
        q.sources.push_back(q.sources.front());
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{nullptr, &clk}, q).error), static_cast<int>(CommitError::BadRequest));
        CHECK_EQ(edit_temps(d), 0);
        q = setup(d, scn(v, "merge-keep"));
        q.sources.pop_back();
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{nullptr, &clk}, q).error), static_cast<int>(CommitError::BadRequest));
        q = setup(d, scn(v, "new-1"));
        q.items[0].name = "../escape.mkv";
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{nullptr, &clk}, q).error), static_cast<int>(CommitError::BadRequest));
        q = setup(d, scn(v, "new-1"));
        q.items[0].temp = S + ".mkv"; /* the source itself is no temporary: never removed */
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{nullptr, &clk}, q).error), static_cast<int>(CommitError::BadRequest));
        CHECK(there(d + "/" + S + ".mkv"));
    }

    /* ENOSPC at rename time: once (retried at once), and every time (left for the next start, then finished) */
    {
        const Scn &s = scn(v, "replace-3-timelapse");
        CommitRequest q = setup(d, s);
        FaultOps f;
        f.rename_err = -ENOSPC;
        f.rename_fails = 1;
        CommitOutcome o = run_commit(CommitEnv{&f, &clk}, q);
        CHECK(o.ok);
        CHECK(check_state(d, s, why, c) && c);
        q = setup(d, s);
        FaultOps g;
        g.rename_err = -ENOSPC;
        g.rename_fails = -1;
        o = run_commit(CommitEnv{&g, &clk}, q);
        CHECK(!o.ok);
        CHECK_EQ(static_cast<int>(o.error), static_cast<int>(CommitError::Pending));
        CHECK_EQ(o.text, std::string(kCommitPending));
        CHECK_EQ(o.names, s.finals);
        CHECK(there(edit_commit_path(d)));
        CHECK_EQ(slurp(d + "/" + T + ".mkv"), s.sources[0].second); /* nothing renamed yet: the original as it was */
        const RecoverReport rr = recover_edits(posix_file_ops(), d);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Finished));
        CHECK(!rr.pending);
        CHECK_EQ(std::string(recover_notice(rr)), std::string(kEditRecovered));
        CHECK_EQ(rr.names, s.finals);
        CHECK(check_state(d, s, why, c) && c);
        if (!why.empty()) std::fprintf(stderr, "editcommit: ENOSPC: %s\n", why.c_str());
    }

    /* a pending record is finished by the next commit before its own */
    {
        const Scn &s = scn(v, "replace-3-timelapse");
        CommitRequest q = setup(d, s);
        FaultOps g;
        g.rename_err = -EIO;
        g.rename_fails = -1;
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{&g, &clk}, q).error), static_cast<int>(CommitError::Pending));
        write_file(d + "/" + S + ".mkv", "SOURCE 14");
        write_file(d + "/." + S + "-cut1.edit.mkv", "PIECE 14");
        CommitRequest q2;
        q2.folder = d;
        q2.items = {{"." + S + "-cut1.edit.mkv", S + "-cut1.mkv", 0}};
        q2.sources = {CommitSource{S + ".mkv", 0, 0, false, 0}};
        const CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, q2);
        CHECK(o.ok);
        CHECK(!there(edit_commit_path(d)));
        CHECK_EQ(slurp(d + "/" + T + ".mkv"), std::string("TL PIECE 1"));
        CHECK_EQ(slurp(d + "/" + T + "-cut2.mkv"), std::string("TL PIECE 3"));
        CHECK_EQ(slurp(d + "/" + S + "-cut1.mkv"), std::string("PIECE 14"));
        CHECK_EQ(edit_temps(d), 0);
    }

    /* a name taken meanwhile: the next free one */
    {
        const Scn &s = scn(v, "new-1");
        CommitRequest q = setup(d, s);
        write_file(d + "/" + S + "-cut1.mkv", "OTHER");
        CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, q);
        CHECK(o.ok);
        CHECK(o.names.size() == 1 && o.names[0] == S + "-cut2.mkv");
        CHECK_EQ(slurp(d + "/" + S + "-cut1.mkv"), std::string("OTHER"));
        CHECK_EQ(slurp(d + "/" + S + "-cut2.mkv"), s.bytes[0]);

        const Scn &r = scn(v, "replace-3-timelapse"); /* Replace: pieces 2 .. skip the names taken */
        q = setup(d, r);
        write_file(d + "/" + T + "-cut1.mkv", "OTHER");
        o = run_commit(CommitEnv{nullptr, &clk}, q);
        CHECK(o.ok);
        CHECK(o.names.size() == 3 && o.names[0] == T + ".mkv" && o.names[1] == T + "-cut2.mkv" && o.names[2] == T + "-cut3.mkv");
        CHECK_EQ(slurp(d + "/" + T + "-cut1.mkv"), std::string("OTHER"));
        std::map<std::string, int> marks;
        for (const SceneEntry &e : list_scenes(posix_file_ops(), d)) marks[e.name] = e.tl_frames;
        CHECK_EQ(marks[T + ".mkv"], 30);
        CHECK_EQ(marks[T + "-cut2.mkv"], 20);
        CHECK_EQ(marks[T + "-cut3.mkv"], 10);
        CHECK_EQ(marks[T + "-cut1.mkv"], 0);

        const Scn &m = scn(v, "merge-delete-locked"); /* a merge: a new number from the counter for every part */
        q = setup(d, m);
        write_file(d + "/scene_024_20261213-153000_p2.mkv", "OTHER");
        o = run_commit(CommitEnv{nullptr, &clk}, q);
        CHECK(o.ok);
        CHECK(o.names.size() == 2 && o.names[0] == "scene_025_20261213-153000.mkv" && o.names[1] == "scene_025_20261213-153000_p2.mkv");
        CHECK_EQ(slurp(d + "/.counter"), std::string("25\n"));
        CHECK_EQ(slurp(d + "/scene_024_20261213-153000_p2.mkv"), std::string("OTHER"));
        CHECK_EQ(slurp(d + "/scene_025_20261213-153000_p2.mkv"), m.bytes[1]);
        CHECK(!there(d + "/scene_024_20261213-153000.mkv"));
        CHECK(o.kept_locked.size() == 1 && o.kept_locked[0] == "scene_021_20261210-110000.mkv");
        CHECK(there(d + "/scene_021_20261210-110000.mkv"));
        CHECK(!there(d + "/scene_020_20261210-100000.mkv"));
        CHECK(!there(d + "/.journal/scene_023_20261211-090000.json"));
    }

    /* the source changed meanwhile: Replace refused, Merge refused; nothing kept, the originals as they were */
    {
        const Scn &s = scn(v, "replace-1");
        CommitRequest q = setup(d, s);
        q.sources[0].mtime += 5;
        CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, q);
        CHECK_EQ(static_cast<int>(o.error), static_cast<int>(CommitError::SourceChanged));
        CHECK_EQ(o.text, std::string(kCutSourceChanged));
        CHECK(check_state(d, s, why, c) && !c);
        const Scn &m = scn(v, "merge-delete-locked");
        q = setup(d, m);
        write_file(d + "/" + m.sources[2].first, "SCENE 23 part 1, changed");
        o = run_commit(CommitEnv{nullptr, &clk}, q);
        CHECK_EQ(static_cast<int>(o.error), static_cast<int>(CommitError::SourceChanged));
        CHECK(there(d + "/" + m.sources[0].first) && there(d + "/" + m.sources[3].first));
        CHECK_EQ(edit_temps(d), 0);
        q = setup(d, s);
        ::unlink((d + "/" + S + ".mkv").c_str()); /* gone */
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{nullptr, &clk}, q).error), static_cast<int>(CommitError::SourceChanged));
        CHECK(!there(d + "/" + S + ".mkv"));
        CHECK_EQ(edit_temps(d), 0);
    }

    /* a locked source: Replace refused (the lock file, or the row's lock) */
    {
        const Scn &s = scn(v, "replace-1");
        CommitRequest q = setup(d, s);
        write_file(d + "/.locked", S + ".mkv\n");
        CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, q);
        CHECK_EQ(static_cast<int>(o.error), static_cast<int>(CommitError::Locked));
        CHECK_EQ(o.text, std::string(kEditLocked));
        CHECK_EQ(slurp(d + "/" + S + ".mkv"), s.sources[0].second);
        CHECK_EQ(edit_temps(d), 0);
        q = setup(d, s);
        q.sources[0].locked = true;
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{nullptr, &clk}, q).error), static_cast<int>(CommitError::Locked));
        CHECK(check_state(d, s, why, c) && !c);
        q = setup(d, scn(v, "new-1")); /* new files from a locked scene: fine */
        write_file(d + "/.locked", S + ".mkv\n");
        CHECK(run_commit(CommitEnv{nullptr, &clk}, q).ok);
        CHECK(read_locks(posix_file_ops(), d).count(S + ".mkv") == 1);
    }

    /* a read-only folder: refused before the record, nothing changed; the temporaries go at the next start */
    {
        const Scn &s = scn(v, "replace-1");
        CommitRequest q = setup(d, s);
        FaultOps ro;
        ro.mode = FaultOps::ReadOnly;
        const CommitOutcome o = run_commit(CommitEnv{&ro, &clk}, q);
        CHECK_EQ(static_cast<int>(o.error), static_cast<int>(CommitError::ReadOnly));
        CHECK_EQ(o.text, std::string(kCommitReadOnly));
        CHECK_EQ(slurp(d + "/" + S + ".mkv"), s.sources[0].second);
        CHECK(!there(edit_commit_path(d)));
        const RecoverReport rr = recover_edits(posix_file_ops(), d);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Cancelled));
        CHECK_EQ(std::string(recover_notice(rr)), std::string(kEditRolledBack));
        CHECK(check_state(d, s, why, c) && !c);
        if (::geteuid() != 0) { /* the real thing (root ignores the mode) */
            q = setup(d, scn(v, "new-1"));
            ::chmod(d.c_str(), 0555);
            const CommitOutcome r = run_commit(CommitEnv{nullptr, &clk}, q);
            ::chmod(d.c_str(), 0755);
            CHECK_EQ(static_cast<int>(r.error), static_cast<int>(CommitError::ReadOnly));
            CHECK(!there(d + "/" + S + "-cut1.mkv"));
            recover_edits(posix_file_ops(), d);
            CHECK(check_state(d, scn(v, "new-1"), why, c) && !c);
        } else {
            SKIP("editcommit: running as root: the real read-only folder is not tested");
        }
    }

    /* the thumbnails, the cache and a stale lock entry */
    {
        const Scn &s = scn(v, "replace-1");
        CommitRequest q = setup(d, s);
        write_file(d + "/cache/thumbs/" + S + ".mkv-1234-1790000000.raw", "T");
        write_file(d + "/cache/thumbs/" + S + ".mkv.other-1-2.raw", "T");
        write_file(d + "/cache/thumbs/keep.mkv-1-2.raw", "T");
        write_file(d + "/cache/index.json", "{\"entries\": {\"" + S + ".mkv\": {\"size\": 1, \"mtime\": 2, \"duration_ms\": 3, \"codec\": \"MJPEG\", \"w\": 64, \"h\": 48},"
                                            " \"keep.mkv\": {\"size\": 1, \"mtime\": 2, \"duration_ms\": 3, \"codec\": \"MJPEG\", \"w\": 64, \"h\": 48}}}");
        CHECK(run_commit(CommitEnv{nullptr, &clk}, q).ok);
        CHECK(!there(d + "/cache/thumbs/" + S + ".mkv-1234-1790000000.raw"));
        CHECK(there(d + "/cache/thumbs/" + S + ".mkv.other-1-2.raw"));
        CHECK(there(d + "/cache/thumbs/keep.mkv-1-2.raw"));
        json::Value root;
        CHECK(json::parse(slurp(d + "/cache/index.json"), root));
        const json::Value *e = root.get("entries");
        CHECK(e && !e->get(S + ".mkv") && e->get("keep.mkv"));
        Journal j; /* a recording's journal keeps its repaired mark */
        CHECK(journal_read(posix_file_ops(), d + "/.journal/" + S + ".json", j) && j.repaired && j.parts.size() == 1);

        q = setup(d, scn(v, "new-1"));
        write_file(d + "/.locked", S + "-cut1.mkv\nkeep.mkv\n");
        CHECK(run_commit(CommitEnv{nullptr, &clk}, q).ok);
        const std::set<std::string> locks = read_locks(posix_file_ops(), d);
        CHECK(locks.size() == 1 && locks.count("keep.mkv") == 1);
    }

    /* the record: what it holds */
    {
        const Scn &s = scn(v, "merge-delete-locked");
        CommitRequest q = setup(d, s);
        FaultOps g;
        g.rename_err = -EIO;
        g.rename_fails = -1;
        run_commit(CommitEnv{&g, &clk}, q);
        json::Value rec;
        CHECK(json::parse(slurp(edit_commit_path(d)), rec));
        const json::Value *mode = rec.get("mode"), *res = rec.get("results"), *rem = rec.get("remove"), *lk = rec.get("locked");
        CHECK(mode && mode->s == "merge-delete");
        CHECK(res && res->arr.size() == 2 && res->arr[1].get("temp")->s == s.items[1].temp && res->arr[1].get("name")->s == s.finals[1]);
        CHECK(rem && rem->arr.size() == 3);
        CHECK(lk && lk->arr.size() == 1 && lk->arr[0].s == "scene_021_20261210-110000.mkv");
        recover_edits(posix_file_ops(), d);
        CHECK(check_state(d, s, why, c) && c);
    }

    /* the run-start guard: an edit of this run is left alone */
    {
        rm_tree(d);
        make_dirs(d);
        write_file(d + "/.old.edit.mkv", "half");
        write_file(d + "/.new.merge.mkv", "being written");
        write_file(d + "/.edit-commit.json.tmp", "{");
        set_mtime(d + "/.old.edit.mkv", 1700000000);
        set_mtime(d + "/.edit-commit.json.tmp", 1700000000);
        set_mtime(d + "/.new.merge.mkv", 1800000100);
        RecoverReport rr = recover_edits(posix_file_ops(), d, 1800000000);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Cancelled));
        CHECK_EQ(rr.temps_removed, 2);
        CHECK(!there(d + "/.old.edit.mkv") && there(d + "/.new.merge.mkv"));
        /* a record of this run: neither it nor its temporaries are touched */
        write_file(d + "/.a-cut1.edit.mkv", "piece");
        write_file(edit_commit_path(d), "{\"mode\": \"new\", \"results\": [{\"temp\": \".a-cut1.edit.mkv\", \"name\": \"a-cut1.mkv\"}]}");
        set_mtime(d + "/.a-cut1.edit.mkv", 1700000000);
        set_mtime(edit_commit_path(d), 1800000100);
        rr = recover_edits(posix_file_ops(), d, 1800000000);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Nothing));
        CHECK(there(d + "/.a-cut1.edit.mkv") && there(edit_commit_path(d)) && !there(d + "/a-cut1.mkv"));
        /* the next start: finished */
        rr = recover_edits(posix_file_ops(), d, 1900000000);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Finished));
        CHECK_EQ(slurp(d + "/a-cut1.mkv"), std::string("piece"));
        CHECK(!there(edit_commit_path(d)) && !there(d + "/.new.merge.mkv"));
        CHECK_EQ(rr.temps_removed, 1);
        /* nothing to do: no notice */
        rr = recover_edits(posix_file_ops(), d);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Nothing));
    }

    /* an unreadable record: nothing deleted, each temporary under the name it stands for */
    {
        rm_tree(d);
        make_dirs(d);
        write_file(d + "/" + S + ".mkv", "SOURCE");
        write_file(d + "/." + S + "-cut1.edit.mkv", "PIECE");
        write_file(d + "/.scene_022_nodate_p2.merge.mkv", "PART");
        write_file(edit_commit_path(d), "{\"mode\": \"replace\", \"results\": [{\"temp\": \"../x\"");
        set_mtime(d + "/." + S + "-cut1.edit.mkv", 1700000000);
        set_mtime(d + "/.scene_022_nodate_p2.merge.mkv", 1700000000);
        set_mtime(edit_commit_path(d), 1700000005);
        const RecoverReport rr = recover_edits(posix_file_ops(), d);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Finished));
        CHECK_EQ(slurp(d + "/" + S + "-cut1.mkv"), std::string("PIECE"));
        CHECK_EQ(slurp(d + "/scene_022_nodate_p2.mkv"), std::string("PART"));
        CHECK_EQ(slurp(d + "/" + S + ".mkv"), std::string("SOURCE"));
        CHECK_EQ(edit_temps(d), 0);
    }
    rm_tree(base);
}

/* ------------------------------------------------------------------------------------------------ end to end (FFmpeg) */

std::vector<std::uint8_t> jpeg_frame(int i, int w = 64, int h = 48)
{
    char com[32];
    std::snprintf(com, sizeof com, "F=%06d", i);
    const std::size_t cl = std::strlen(com);
    std::vector<std::uint8_t> d = {0xFF, 0xD8, 0xFF, 0xFE, static_cast<std::uint8_t>((cl + 2) >> 8), static_cast<std::uint8_t>(cl + 2)};
    d.insert(d.end(), com, com + cl);
    const std::uint8_t sof[] = {0xFF, 0xC0, 0x00, 0x11, 0x08, static_cast<std::uint8_t>(h >> 8), static_cast<std::uint8_t>(h), static_cast<std::uint8_t>(w >> 8),
                                static_cast<std::uint8_t>(w), 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01};
    d.insert(d.end(), sof, sof + sizeof sof);
    d.push_back(0xFF);
    d.push_back(0xD9);
    return d;
}

/* A tiny MJPEG MKV as a recording (or a time-lapse, rate 0) writes it: frame i at i x 1000 / fps, AAC silence at `rate` mono. */
bool make_mjpeg(const AvLibs &av, const std::string &path, int frames, int fps, int rate, int first_id)
{
    std::vector<EncodedAudio> audio;
    std::string err;
    if (rate > 0) {
        AacEncoder a;
        if (!a.open(av, rate, 1, &err)) return false;
        std::vector<std::int16_t> pcm(static_cast<std::size_t>(rate) * static_cast<std::size_t>(frames + 3) / static_cast<std::size_t>(fps), 0);
        a.push(pcm.data(), pcm.size());
        a.finish();
        EncodedAudio ea;
        while (a.pop(ea)) audio.push_back(ea);
    }
    AacEncoder enc;
    if (rate > 0 && !enc.open(av, rate, 1, &err)) return false;
    MkvMuxer m;
    VideoFormat vf;
    vf.w = 64;
    vf.h = 48;
    vf.fps = fps;
    if (!m.open(av, path, vf, rate > 0 ? &enc : nullptr, &err)) return false;
    std::size_t ai = 0;
    auto audio_ms = [&](std::size_t k) { return rescale(audio[k].pts, 1000, rate); };
    for (int i = 0; i < frames; ++i) {
        const std::int64_t pts = static_cast<std::int64_t>(i) * 1000 / fps;
        while (ai < audio.size() && audio_ms(ai) <= pts) {
            m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, rate));
            ++ai;
        }
        const std::vector<std::uint8_t> f = jpeg_frame(first_id + i);
        if (m.write_video(f.data(), f.size(), pts, 1000 / fps, true) < 0) return false;
    }
    for (; ai < audio.size(); ++ai) m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, rate));
    return m.close(&err) == 0;
}

SourceFacts facts(const AvLibs &av, const std::string &path, SourceKind kind, int tl_frames)
{
    SourceFacts f;
    f.name = path.substr(path.find_last_of('/') + 1);
    f.kind = kind;
    f.codec = "MJPEG";
    f.ext = "mkv";
    f.fps = 30;
    f.tl_frames = tl_frames;
    std::string why;
    probe_join_facts(av, path, f, &why);
    f.kind = kind;
    const SceneMeta m = probe_movie(av, path);
    f.w = m.w;
    f.h = m.h;
    f.duration_ms = m.duration_ms;
    StatInfo st;
    posix_file_ops().stat(path, st);
    f.size = st.size;
    return f;
}

CommitSource commit_source(const std::string &path, bool locked = false)
{
    CommitSource c;
    c.name = path.substr(path.find_last_of('/') + 1);
    StatInfo st;
    posix_file_ops().stat(path, st);
    c.size = st.size;
    c.mtime = st.mtime;
    c.locked = locked;
    return c;
}

Piece piece(std::int64_t a, std::int64_t b)
{
    Piece p;
    p.start_ms = a;
    p.end_ms = b;
    return p;
}

void end_to_end(const AvLibs &av)
{
    const std::string d = make_temp_dir("editcommit");
    FixedClock clk;
    auto rows = [&] {
        std::map<std::string, SceneEntry> m;
        for (const SceneEntry &e : list_scenes(posix_file_ops(), d)) m[e.name] = e;
        return m;
    };

    /* cut -> commit, new files: two pieces of a scene with sound */
    const std::string src = d + "/" + S + ".mkv";
    CHECK(make_mjpeg(av, src, 90, 30, 16000, 0));
    const std::string before = slurp(src);
    {
        CutRequest q;
        q.src_path = src;
        q.facts = facts(av, src, SourceKind::MjpegMkv, 0);
        q.src_mtime = commit_source(src).mtime;
        q.pieces = {piece(0, 1000), piece(1000, 2000)};
        q.pieces[1].index = 2;
        q.floor_bytes = 0;
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(r.ok);
        CommitRequest c;
        c.folder = d;
        c.cache_dir = d + "/cache";
        c.items = commit_items(r);
        c.sources = {commit_source(src)};
        const CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, c);
        CHECK(o.ok);
        CHECK(o.names.size() == 2 && o.names[0] == S + "-cut1.mkv" && o.names[1] == S + "-cut2.mkv");
        for (const std::string &n : o.names) {
            const SceneMeta m = probe_movie(av, d + "/" + n);
            CHECK(m.ok && m.codec == "MJPEG");
            CHECK_NEAR(m.duration_ms, 1000, 120);
        }
        CHECK(slurp(src) == before);
        CHECK_EQ(rows().size(), 3u);
        CHECK_EQ(edit_temps(d), 0);
    }

    /* cut -> commit, Replace original: a trim keeps the name */
    {
        CutRequest q;
        q.src_path = src;
        q.facts = facts(av, src, SourceKind::MjpegMkv, 0);
        q.src_mtime = commit_source(src).mtime;
        q.pieces = {piece(500, 2000)};
        q.floor_bytes = 0;
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(r.ok);
        CHECK(r.ok && r.pieces[0].name == S + "-cut3.mkv");
        CommitRequest c;
        c.folder = d;
        c.mode = CommitMode::ReplaceOriginal;
        c.items = commit_items(r);
        c.sources = {commit_source(src)};
        const CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, c);
        CHECK(o.ok);
        CHECK(o.names.size() == 1 && o.names[0] == S + ".mkv");
        const SceneMeta m = probe_movie(av, src);
        CHECK(m.ok);
        CHECK_NEAR(m.duration_ms, 1500, 120);
        CHECK(!there(d + "/" + S + "-cut3.mkv"));
        CHECK_EQ(rows().size(), 3u);
        CHECK_EQ(edit_temps(d), 0);
    }

    /* a time-lapse cut: each piece keeps the TIME-LAPSE mark with its own frames */
    const std::string tl = d + "/" + T + ".mkv";
    CHECK(make_mjpeg(av, tl, 60, 30, 0, 1000));
    make_dirs(d + "/.journal");
    write_file(d + "/.journal/" + T + ".json", tl_journal_json({T + ".mkv"}, 60));
    {
        CutRequest q;
        q.src_path = tl;
        q.facts = facts(av, tl, SourceKind::TimelapseMkv, 60);
        q.src_mtime = commit_source(tl).mtime;
        q.pieces = {piece(0, 500), piece(500, 2000)};
        q.pieces[1].index = 2;
        q.floor_bytes = 0;
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(r.ok);
        CommitRequest c;
        c.folder = d;
        c.items = commit_items(r);
        c.sources = {commit_source(tl)};
        const CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, c);
        CHECK(o.ok);
        auto m = rows();
        CHECK_EQ(m[T + ".mkv"].tl_frames, 60);
        CHECK_EQ(m[T + "-cut1.mkv"].tl_frames, 15);
        CHECK_EQ(m[T + "-cut2.mkv"].tl_frames, 45);
    }

    /* join -> commit, Delete originals with one locked: the result, the unlocked original gone, the locked one kept */
    {
        const std::string a = d + "/scene_020_20261210-100000.mkv", b = d + "/scene_021_20261210-110000.mkv";
        CHECK(make_mjpeg(av, a, 45, 30, 16000, 2000));
        CHECK(make_mjpeg(av, b, 30, 30, 16000, 3000));
        set_locked(posix_file_ops(), d, base_name(b), true);
        JoinRequest q;
        JoinSource sa, sb;
        sa.path = a;
        sa.facts = facts(av, a, SourceKind::MjpegMkv, 0);
        sa.mtime = commit_source(a).mtime;
        sb.path = b;
        sb.facts = facts(av, b, SourceKind::MjpegMkv, 0);
        sb.facts.locked = true;
        sb.mtime = commit_source(b).mtime;
        q.scenes = {sa, sb};
        q.name = "scene_024_20261213-153000.mkv";
        q.floor_bytes = 0;
        const JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(r.ok);
        CommitRequest c;
        c.folder = d;
        c.cache_dir = d + "/cache";
        c.mode = CommitMode::MergeDelete;
        c.items = commit_items(r);
        c.sources = {commit_source(a), commit_source(b, true)};
        const CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, c);
        CHECK(o.ok);
        CHECK(o.kept_locked.size() == 1 && o.kept_locked[0] == base_name(b));
        const SceneMeta m = probe_movie(av, d + "/scene_024_20261213-153000.mkv");
        CHECK(m.ok);
        CHECK_NEAR(m.duration_ms, 2500, 300); /* the container counts the last scene's sound after its last frame (kept) */
        CHECK(!there(a) && there(b));
        CHECK_EQ(edit_temps(d), 0);
    }

    /* join -> commit, two time-lapses kept: the result's mark is the sum */
    {
        const std::string t1 = d + "/scene_040_nodate.mkv", t2 = d + "/scene_041_nodate.mkv";
        CHECK(make_mjpeg(av, t1, 45, 30, 0, 7000));
        CHECK(make_mjpeg(av, t2, 20, 30, 0, 8000));
        write_file(d + "/.journal/scene_040_nodate.json", tl_journal_json({base_name(t1)}, 45));
        write_file(d + "/.journal/scene_041_nodate.json", tl_journal_json({base_name(t2)}, 20));
        JoinRequest q;
        JoinSource s1, s2;
        s1.path = t1;
        s1.facts = facts(av, t1, SourceKind::TimelapseMkv, 45);
        s1.mtime = commit_source(t1).mtime;
        s2.path = t2;
        s2.facts = facts(av, t2, SourceKind::TimelapseMkv, 20);
        s2.mtime = commit_source(t2).mtime;
        q.scenes = {s1, s2};
        q.name = "scene_042_20261213-153000.mkv";
        q.floor_bytes = 0;
        const JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(r.ok);
        CommitRequest c;
        c.folder = d;
        c.mode = CommitMode::MergeKeep;
        c.items = commit_items(r);
        c.sources = {commit_source(t1), commit_source(t2)};
        const CommitOutcome o = run_commit(CommitEnv{nullptr, &clk}, c);
        CHECK(o.ok);
        auto m = rows();
        CHECK_EQ(m["scene_042_20261213-153000.mkv"].tl_frames, 65);
        CHECK_EQ(m["scene_040_nodate.mkv"].tl_frames, 45);
        CHECK_EQ(m["scene_041_nodate.mkv"].tl_frames, 20);
    }

    /* a kill between the record and the renames of a real Replace: the next start finishes it */
    {
        const std::string r1 = d + "/scene_050_20261213-120000.mkv";
        CHECK(make_mjpeg(av, r1, 60, 30, 16000, 9000));
        CutRequest q;
        q.src_path = r1;
        q.facts = facts(av, r1, SourceKind::MjpegMkv, 0);
        q.src_mtime = commit_source(r1).mtime;
        q.pieces = {piece(0, 1000), piece(1000, 2000)};
        q.pieces[1].index = 2;
        q.floor_bytes = 0;
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(r.ok);
        CommitRequest c;
        c.folder = d;
        c.mode = CommitMode::ReplaceOriginal;
        c.items = commit_items(r);
        c.sources = {commit_source(r1)};
        FaultOps f;
        f.rename_err = -EIO;
        f.rename_fails = -1;
        CHECK_EQ(static_cast<int>(run_commit(CommitEnv{&f, &clk}, c).error), static_cast<int>(CommitError::Pending));
        const RecoverReport rr = recover_edits(posix_file_ops(), d);
        CHECK_EQ(static_cast<int>(rr.kind), static_cast<int>(RecoverKind::Finished));
        const SceneMeta m1 = probe_movie(av, r1), m2 = probe_movie(av, d + "/scene_050_20261213-120000-cut1.mkv");
        CHECK(m1.ok && m2.ok);
        CHECK_NEAR(m1.duration_ms, 1000, 120);
        CHECK_NEAR(m2.duration_ms, 1000, 120);
        CHECK_EQ(edit_temps(d), 0);
    }
    rm_tree(d);
}

} // namespace

void test_edit_commit()
{
    cases();
    sweep();
    std::string why;
    const AvLibs *avp = real_av_libs(&why);
    if (!avp) {
        SKIP(("editcommit: the end-to-end runs need FFmpeg's libraries (" + why + ")").c_str());
        return;
    }
    end_to_end(*avp);
}
