/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the conversion engine's interface. One engine converts one scene: open(), then step() until Done (each step is about
 * one frame of work, so the worker can pause between two steps: "pause at a frame boundary", plan 5.3), then finish() (trailer, close,
 * the file synced), or abort() (close and delete the .part file). LibavEngine (libav_engine.cpp) is the real one, through libavformat and
 * libavcodec opened at run time like the recorder; FakeEngine (fake_engine.cpp) is the tests' and the scenes' (a script of frames, a
 * failure, a full disk). LVGL-free.
 */
#pragma once

#include "targets.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace vhs {

struct AvLibs;
class FileOps;

struct EngineJob {
    const AvLibs *av = nullptr;
    FileOps *ops = nullptr;
    std::string src_path;   /* the scene */
    std::string part_path;  /* ".<result>.part.mp4" beside it */
    Target target;
    EncoderPlan plan;       /* the encoder (threads set by the service) */
    Size out;               /* the result's picture size */
    std::int64_t src_ms = 0; /* the source's duration (the progress's total) */
};

struct EngineProgress {
    std::int64_t frames_done = 0, frames_total = 0;
    std::uint64_t out_bytes = 0;
};

enum class Step { More, Done, Failed };

class ConvertEngine {
public:
    virtual ~ConvertEngine() = default;
    virtual bool open(const EngineJob &job, std::string *err) = 0;
    virtual Step step() = 0;
    virtual EngineProgress progress() const = 0;
    virtual std::string error() const = 0; /* after Failed: the reason in the owner's words ("not enough space") */
    virtual bool disk_full() const { return false; } /* after Failed: the reason was a full disk (the job waits instead of failing) */
    virtual bool finish(std::string *err) = 0;
    virtual void abort() = 0;
};

class EngineFactory {
public:
    virtual ~EngineFactory() = default;
    virtual std::unique_ptr<ConvertEngine> make() = 0;
};

/* the answer of the check that comes before a result replaces its original */
struct VerifyResult {
    bool ok = false;
    std::string why;            /* "the result is 3 s shorter than the scene", "the last frame does not decode" */
    std::int64_t src_ms = -1, out_ms = -1;
};
using Verifier = std::function<VerifyResult(const std::string &src_path, const std::string &out_path)>;

/* The real engine and verifier (libav_engine.cpp, verify.cpp). */
std::unique_ptr<EngineFactory> make_libav_factory();
VerifyResult verify_result(const AvLibs &av, const std::string &src_path, const std::string &out_path);

/* The fake (tests, scenes). */
struct FakeScript {
    std::int64_t total_frames = 300;
    int step_sleep_ms = 0;              /* work per step (a slow encoder) */
    std::int64_t fail_at = -1;          /* the frame at which step() fails */
    std::string fail_text = "the encoder stopped";
    std::int64_t disk_full_at = -1;     /* the frame at which the disk is full */
    bool open_fails = false;
    bool finish_fails = false;
    std::uint64_t bytes_per_frame = 10000;
    std::int64_t hold_at = -1;          /* the frame at which the engine stalls (a job "at 42 %" for a scene: still pausable) */
    int open_delay_ms = 0;              /* the time the encoder takes to open (a job is "VHS was closed" meanwhile) */
    std::uint64_t result_bytes = 0;     /* the size the finished result has (a sparse file; 0: the few bytes written) */
    bool write_part = true;             /* a .part file exists while it runs, written to its end at finish (the service renames it) */
};
class FakeEngineFactory : public EngineFactory {
public:
    explicit FakeEngineFactory(FakeScript s = FakeScript()) : script_(s) {}
    std::unique_ptr<ConvertEngine> make() override;
    FakeScript &script() { return script_; }
    int made = 0, aborted = 0, finished = 0;
    std::atomic<std::int64_t> last_frames{0};

private:
    FakeScript script_;
};

} // namespace vhs
