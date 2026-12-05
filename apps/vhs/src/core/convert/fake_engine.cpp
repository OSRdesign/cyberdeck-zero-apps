/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the fake conversion engine (tests, scenes; see engine.hpp).
 */
#include "engine.hpp"

#include "scenes/fileops.hpp"

#include <chrono>
#include <fcntl.h>
#include <thread>

namespace vhs {
namespace {

class FakeEngine : public ConvertEngine {
public:
    FakeEngine(FakeEngineFactory &f, const FakeScript &s) : f_(f), s_(s) {}
    ~FakeEngine() override {}
    bool open(const EngineJob &job, std::string *err) override
    {
        job_ = job;
        if (s_.open_delay_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(s_.open_delay_ms));
        if (s_.open_fails) {
            if (err) *err = "the encoder could not be opened";
            return false;
        }
        if (s_.write_part && job.ops) {
            const int fd = job.ops->open(job.part_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) {
                job.ops->write(fd, "part", 4);
                job.ops->close(fd);
                open_ = true;
            }
        }
        return true;
    }
    Step step() override
    {
        if (s_.step_sleep_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(s_.step_sleep_ms));
        if (s_.hold_at >= 0 && done_ >= s_.hold_at) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            return Step::More;
        }
        if (s_.fail_at >= 0 && done_ >= s_.fail_at) {
            err_ = s_.fail_text;
            return Step::Failed;
        }
        if (s_.disk_full_at >= 0 && done_ >= s_.disk_full_at) {
            err_ = "not enough space";
            full_ = true;
            return Step::Failed;
        }
        if (done_ >= s_.total_frames) return Step::Done;
        ++done_;
        f_.last_frames.store(done_);
        return done_ >= s_.total_frames ? Step::Done : Step::More;
    }
    EngineProgress progress() const override
    {
        EngineProgress p;
        p.frames_done = done_;
        p.frames_total = s_.total_frames;
        p.out_bytes = static_cast<std::uint64_t>(done_) * s_.bytes_per_frame;
        return p;
    }
    std::string error() const override { return err_; }
    bool disk_full() const override { return full_; }
    bool finish(std::string *err) override
    {
        if (s_.finish_fails) {
            if (err) *err = "the file could not be closed";
            return false;
        }
        if (s_.result_bytes > 0 && job_.ops) {
            const int fd = job_.ops->open(job_.part_path, O_WRONLY | O_CREAT, 0644);
            if (fd >= 0) {
                job_.ops->ftruncate(fd, s_.result_bytes);
                job_.ops->close(fd);
            }
        }
        ++f_.finished;
        return true;
    }
    void abort() override
    {
        ++f_.aborted;
        if (open_ && job_.ops) job_.ops->unlink(job_.part_path);
        open_ = false;
    }

private:
    FakeEngineFactory &f_;
    FakeScript s_;
    EngineJob job_;
    std::int64_t done_ = 0;
    std::string err_;
    bool full_ = false, open_ = false;
};

} // namespace

std::unique_ptr<ConvertEngine> FakeEngineFactory::make()
{
    ++made;
    return std::make_unique<FakeEngine>(*this, script_);
}

} // namespace vhs
