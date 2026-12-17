/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests: stderr into a file for the length of a group, so the group can check that no token reached a log line
 * (the netstore, netfind and netpair groups; netcam has its own copy).
 */
#pragma once

#include "check.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

struct StderrToFile {
    int saved = -1;
    std::string path;
    bool begin(const char *tag)
    {
        const std::string dir = make_temp_dir(tag);
        if (dir.empty()) return false;
        path = dir + "/stderr.txt";
        std::fflush(stderr);
        saved = ::dup(2);
        const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (saved < 0 || fd < 0) return false;
        ::dup2(fd, 2);
        ::close(fd);
        return true;
    }
    /* stderr back; what was written meanwhile (also echoed, now that the caller can check it) */
    std::string end()
    {
        std::fflush(stderr);
        if (saved >= 0) {
            ::dup2(saved, 2);
            ::close(saved);
            saved = -1;
        }
        std::ifstream f(path, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        rm_tree(path.substr(0, path.rfind('/')));
        return ss.str();
    }
};
