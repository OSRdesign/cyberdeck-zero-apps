/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the import page's file browser. It starts at the places maps come from (the home folder, USB sticks
 * and SD cards mounted under /media, /run/media and /mnt) and lists folders and the files it can import: .mbtiles and
 * .pmtiles archives, and z/x/y tile folders (a folder of zoom folders of column folders of tile files, MapTileDl's and
 * most tile downloaders' layout), which the engine converts into one MBTiles. Other files are not shown; hidden ones
 * (a leading dot) neither. The listing goes through a Lister (POSIX here, a fake in the tests) and runs on the app's
 * worker thread (a USB stick can be slow). Pure apart from PosixLister and folder_bytes().
 */
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace atlas {

struct DirEntry {
    std::string name;
    bool dir = false;
    std::uint64_t size = 0;
};

class Lister {
public:
    virtual ~Lister() = default;
    /* the entries of a folder (no "." / ".."), false when it cannot be read (errno-style reason in why) */
    virtual bool list(const std::string &path, std::vector<DirEntry> &out, std::string *why) = 0;
    /* A folder is a stick or card only when something is mounted on it: an empty folder under /mnt (a mount point nobody mounted on) is not. The
     * default says yes (a scripted lister of the tests); PosixLister asks the kernel. */
    virtual bool is_mount(const std::string &path)
    {
        (void)path;
        return true;
    }
};

class PosixLister : public Lister {
public:
    bool list(const std::string &path, std::vector<DirEntry> &out, std::string *why) override;
    /* /proc/self/mountinfo names it as a mount point, or its device differs from its parent's */
    bool is_mount(const std::string &path) override;
};

/* True when the mountinfo text (the lines of /proc/self/mountinfo) has a mount at path (field 5, with its octal escapes read). */
bool path_in_mountinfo(const std::string &mountinfo, const std::string &path);
/* A write under /mnt, /media or /run/media failed: true when no folder of its path below that base is a mount (the stick is gone, or never was). */
bool stick_gone(Lister &lister, const std::string &path);

enum class RowKind { Root, Up, Folder, Archive, ImportFolder, Note };

struct BrowserRow {
    RowKind kind = RowKind::Note;
    std::string label, value, path;
};

constexpr int kMaxEntries = 1000;       /* a folder's rows shown at most (the rest: a note) */

std::string path_join(const std::string &dir, const std::string &name);
std::string path_parent(const std::string &path); /* "/" stays "/" */
std::string path_name(const std::string &path);   /* the last part */
/* "~/Maps" for a path under home, else the path. */
std::string path_display(const std::string &path, const std::string &home);

/* .mbtiles / .pmtiles, any case */
bool is_archive_name(const std::string &name);
/* "12", "0": a zoom, column or row folder or file stem (digits only, at most 9) */
bool is_number(const std::string &s);
/* A tile file name: digits, then nothing or an image extension (.png .jpg .jpeg .webp .pbf .mvt, also "*.png.tile"). */
bool is_tile_file_name(const std::string &name);
/* The folder is a z/x/y tile folder: one of its number folders holds number folders holding tile files (checked on
 * the first few of each, so a 10,000-tile folder costs a handful of listings). */
bool looks_like_tile_folder(Lister &lister, const std::string &path);

/* The places to start from: Home, then each stick or card that is really mounted (/media/<user>/<label>, /media/<label>,
 * /run/media/<user>/<label>, /mnt/<label>), each with what it is ("Home folder", "USB stick or card"). */
std::vector<BrowserRow> browser_roots(Lister &lister, const std::string &home, const std::string &user);
/* The rows of one folder: "Import this folder" first when it is a tile folder (and then nothing else of it), else
 * "Up one level", the folders, then the archives with their size; a note when nothing can be imported here. */
std::vector<BrowserRow> browser_rows(Lister &lister, const std::string &path, bool at_top, std::string *error);

/* The bytes and files under a tile folder (z/x/y, three levels; stops early when cancel turns true). */
std::uint64_t folder_bytes(const std::string &path, std::uint64_t *files, const std::function<bool()> &cancel);
/* Free bytes for an unprivileged user on the file system of path (statvfs f_bavail); 0 when unknown. */
std::uint64_t free_bytes(const std::string &path);
/* The size of a file, 0 when it is not a regular file. */
std::uint64_t file_size(const std::string &path);

} // namespace atlas
