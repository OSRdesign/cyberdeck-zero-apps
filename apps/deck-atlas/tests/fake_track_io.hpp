/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, GPX tracks: a disk in memory for TrackFileIo, with the failures a card or a stick gives (a write that fails with a
 * reason, a full disk, a folder that is gone, a listing that fails), and counters.
 */
#pragma once

#include "tracks_store.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

class FakeTrackIo : public atlas::TrackFileIo {
public:
    std::map<std::string, std::string> files;
    std::set<std::string> dirs;
    std::string fail_write_of;            /* a write_atomic (or an append) to a path containing this text fails */
    std::string fail_write_exact;         /* a write_atomic or an append to exactly this path fails */
    std::string fail_remove_of;           /* a remove of a path containing this text fails */
    std::string fail_read_of;             /* a read of a path containing this text fails */
    bool fail_append = false;
    bool fail_make_dirs = false;
    bool fail_list = false;
    atlas::IoError fail_with = atlas::IoError::Other;
    bool has_free = false;
    std::uint64_t free = 0;
    int writes = 0, appends = 0, removes = 0, renames = 0, reads = 0;
    atlas::IoError err = atlas::IoError::None;

    bool read(const std::string &path, std::string &out, std::size_t max_bytes) override
    {
        ++reads;
        err = atlas::IoError::None;
        auto it = files.find(path);
        if (it == files.end() || (!fail_read_of.empty() && path.find(fail_read_of) != std::string::npos) || it->second.size() > max_bytes) {
            err = atlas::IoError::Other;
            return false;
        }
        out = it->second;
        return true;
    }
    bool write_atomic(const std::string &path, const std::string &data) override
    {
        ++writes;
        err = atlas::IoError::None;
        if (path == fail_write_exact || (!fail_write_of.empty() && path.find(fail_write_of) != std::string::npos)) {
            err = fail_with;
            return false;
        }
        if (has_free && data.size() > free) {
            err = atlas::IoError::DiskFull;
            return false;
        }
        files[path] = data;
        return true;
    }
    bool exists(const std::string &path) override { return files.count(path) != 0 || dirs.count(path) != 0; }
    bool make_dirs(const std::string &path) override
    {
        err = atlas::IoError::None;
        if (fail_make_dirs) {
            err = fail_with;
            return false;
        }
        dirs.insert(path);
        return true;
    }
    bool append(const std::string &path, const std::string &data) override
    {
        ++appends;
        err = atlas::IoError::None;
        if (fail_append || path == fail_write_exact || (!fail_write_of.empty() && path.find(fail_write_of) != std::string::npos)) {
            err = fail_with;
            return false;
        }
        files[path] += data;
        return true;
    }
    bool remove(const std::string &path) override
    {
        ++removes;
        err = atlas::IoError::None;
        if (!fail_remove_of.empty() && path.find(fail_remove_of) != std::string::npos) {
            err = fail_with;
            return false;
        }
        files.erase(path);
        return true;
    }
    bool rename_file(const std::string &from, const std::string &to) override
    {
        ++renames;
        auto it = files.find(from);
        if (it == files.end()) return false;
        files[to] = it->second;
        files.erase(from);
        return true;
    }
    bool list(const std::string &dir, std::vector<std::string> &names) override
    {
        names.clear();
        if (fail_list || !dirs.count(dir)) return false;
        const std::string pre = dir + "/";
        for (const auto &kv : files)
            if (kv.first.compare(0, pre.size(), pre) == 0 && kv.first.find('/', pre.size()) == std::string::npos) names.push_back(kv.first.substr(pre.size()));
        return true;
    }
    bool file_size(const std::string &path, std::uint64_t &out) override
    {
        auto it = files.find(path);
        if (it == files.end()) return false;
        out = it->second.size();
        return true;
    }
    bool free_bytes(const std::string &, std::uint64_t &out) override
    {
        if (!has_free) return false;
        out = free;
        return true;
    }
    atlas::IoError last_error() const override { return err; }
};
