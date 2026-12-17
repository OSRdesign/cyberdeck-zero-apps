/*
 * SPDX-License-Identifier: MIT
 *
 * Copied from Vinyl 0.3.0 (apps/vinyl at origin/main fdad829, itself copied from Cassette) for VHS (plan 062, brief 3.1).
 *
 * Cassette takes: small-file helpers on the FileOps seam. atomic_write_file() writes <path>.tmp, fsyncs it, renames it
 * over <path> and fsyncs the directory, so a crash or a failure at any step leaves the old file or the new one, never a
 * mix (a failed write removes the temp file). LVGL-free.
 */
#pragma once

#include "fileops.hpp"

#include <string>

namespace vhs {

/* 0 or -errno. VHS 0.9.0 (066 V4): `mode` is the new file's mode (0600 for network-cameras.json, which holds tokens); a
 * temp file left by an earlier crash is removed first, so its mode never carries over. */
int atomic_write_file(FileOps &ops, const std::string &path, const std::string &body, int mode = 0644);
/* Reads a whole small file (at most max_bytes, else -EFBIG). 0 or -errno. */
int read_small_file(FileOps &ops, const std::string &path, std::string &out, size_t max_bytes = 1u << 20);
/* Creates every missing directory of path (like mkdir -p). 0 or -errno. */
int make_dirs(FileOps &ops, const std::string &path);
/* "a/b/c.wav" -> "a/b"; "c.wav" -> "." */
std::string dir_name(const std::string &path);
/* "a/b/c.wav" -> "c.wav" */
std::string base_name(const std::string &path);
/* Does the path exist (stat succeeds)? */
bool path_exists(FileOps &ops, const std::string &path);

}  // namespace vhs
