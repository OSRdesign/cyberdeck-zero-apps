/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a movie's video stream, demuxed and decoded to fit the picture box (brief 4.4, 10). Its own libavformat demuxer
 * (the audio is Vinyl's engine's, on a second demuxer of the same file: brief section 20). MJPEG (VHS's scenes): each
 * packet is a JPEG, decoded by TurboJPEG at the box scale (the live view's fit rule). Other codecs: FFmpeg's software
 * decoder (2 frame threads), YUV420P / YUVJ420P / YUV422P / YUVJ422P / NV12 converted by the own YUV-to-RGB with fit
 * (live/convert.hpp; no libswscale); any other pixel format, or no decoder: "cannot be played". Late frames: an MJPEG
 * packet is skipped before decoding; another codec's decoder is told to skip non-reference frames until it catches up
 * (AVOption skip_frame). Seeking: MJPEG to the exact frame (the cues bring the reader back to the cluster, then it reads
 * forward); others to the keyframe before, then decoded forward to the target. One owner: the movie thread (or the
 * scenes worker for a thumbnail). LVGL-free.
 * 0.8.0 (Edit, report 065 task E6): exact steps for the Edit page (step()): the next frame (decoded on from where the
 * reader is when it shows that frame, else from a seek), the frame before (MJPEG: the frame at or before, read straight
 * from the cluster; others: from the key frame before, decoded forward), the next / previous key frame, a second on /
 * back (others: the key frame at or after / at or before the target, report 065 3.1) and a position (the seek bar's tap:
 * the frame, or the key frame, at or before it). Each reports the shown frame's pts exactly (the packet's time in ms, as
 * next() reports it), its number in the file when known and whether it is the file's first or last frame. Steps assume
 * frames in decoding order (MJPEG, H.264 without B-frames: VHS's own files). Every packet read feeds a KeyIndex (the key
 * frames as far as they were read; no file scan). A damaged MJPEG frame is passed over in the step's direction; every
 * step reads at most kStepGuard packets, so none hangs.
 */
#pragma once

#include "live/pipeline.hpp"
#include "movie/key_index.hpp"
#include "record/av_libs.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace vhs {

class VideoDecoder {
public:
    /* 0.8.0 (E6): the steps of the Edit page. Key kinds on MJPEG (every frame a key frame) are frame steps. */
    enum class Step {
        NextFrame, PrevFrame, /* one frame on / back (exact for every codec) */
        NextKey, PrevKey,     /* the next key frame after / the last key frame before the frame on show */
        Forward, Back,        /* arg ms on / back: MJPEG the frame at or before the target (at least one frame); others the key
                               * frame at or after (Forward) / at or before (Back) it; past an end: the last / first one */
        At, AtKey,            /* the frame (At) or key frame (AtKey; MJPEG: the frame) at or before arg ms; before the first:
                               * the first */
    };
    enum StepResult { Moved = 1, Stayed = 0, Failed = -1 }; /* Stayed: nothing that way (the first or last frame / key frame) */
    struct Shown {
        std::int64_t pts_ms = -1; /* the frame on show after the step (Stayed: the frame it started from) */
        std::int64_t index = -1;  /* its number in the file (0 = the first frame); -1 unknown (not read from the start) */
        bool key = false;         /* a key frame (MJPEG: always) */
        bool first = false;       /* known to be the file's first frame */
        bool last = false;        /* known to be the file's last frame */
    };
    static constexpr int kStepGuard = 1 << 16; /* packets one step may read at most */
    static constexpr int kDamagedTries = 32;   /* damaged MJPEG frames passed over in a row before a step gives up */

    VideoDecoder() = default;
    ~VideoDecoder();
    VideoDecoder(const VideoDecoder &) = delete;
    VideoDecoder &operator=(const VideoDecoder &) = delete;

    /* false with why ("no video stream", "This video cannot be played": no decoder) */
    bool open(const AvLibs &av, const std::string &path, int box_w, int box_h, PixFmt fmt, std::string *why);
    void close();
    enum Result { Picture_ = 1, Skipped = 0, End = -1, Error = -2 };
    /* The next frame: Picture_ with out filled and pts_ms; Skipped when `late` dropped it (MJPEG) or the decoder needs
     * more input; End at the end; Error (why). For FFmpeg codecs `late` switches non-reference skipping on / off. */
    int next(Picture &out, std::int64_t &pts_ms, bool late, std::string *why = nullptr);
    /* Positions the reader so the next picture is the frame at (MJPEG) or after the keyframe before (others) ms;
     * frames before `ms` are then skipped by next() until it is reached (the exact target). */
    bool seek(std::int64_t ms);

    /* 0.3.0 (full screen): the box the next pictures are fitted to (any thread; each picture reads the pair once). The decode
     * scale follows the fit rule, so a change costs nothing but the next pictures' size. */
    void set_box(int box_w, int box_h)
    {
        box_.store((static_cast<std::uint64_t>(static_cast<std::uint32_t>(box_w)) << 32) | static_cast<std::uint32_t>(box_h));
    }
    int box_w() const { return static_cast<int>(box_.load() >> 32); }
    int box_h() const { return static_cast<int>(box_.load() & 0xFFFFFFFFu); }

    bool mjpeg() const { return mjpeg_; }
    int codec_id() const { return codec_; }
    int width() const { return w_; }
    int height() const { return h_; }
    std::int64_t duration_ms() const { return duration_ms_; }
    double frame_ms() const { return frame_ms_; }    /* one frame period (33.3 at 30 fps) */
    /* 0.9.0 (the board test of the network camera: its 17.4 fps scenes played as "30 fps"): a file without an average rate
     * (VHS's MKV has no default duration; FFmpeg's probe finds a standard one such as a USB camera's 30, not the network
     * camera's 17.4) gets the rate of its first 2 s of video packets (at most kRatePackets), read by a second demuxer, as
     * Merge measures it (edit/plan.hpp nominal_rate: 17.4 for the network camera's HD). After open(); false when the file
     * has its rate or nothing could be measured (the period stays as it was). */
    bool measure_rate(const std::string &path);
    bool rate_measured() const { return rate_measured_; }
    static constexpr int kRatePackets = 48;
    static constexpr std::int64_t kRateScanMs = 2000;
    std::string codec_name() const;                  /* "MJPEG", "H.264" ... */
    std::uint64_t decoded() const { return decoded_; }
    std::uint64_t dropped() const { return dropped_; }

    /* 0.8.0 (E6): one step. from_ms: the frame on show (-1: the last frame this decoder gave, by next() or a step; none yet:
     * the first frame); arg_ms: Forward / Back the distance, At / AtKey the position. Moved: out and shown filled; Stayed:
     * out untouched, shown says where it stays (first / last set when that is why); Failed: why. Afterwards next() goes
     * on from the shown frame (playback after a step). */
    int step(Step kind, std::int64_t from_ms, std::int64_t arg_ms, Picture &out, Shown &shown, std::string *why = nullptr);
    /* The key frames read so far (not MJPEG: every frame is one there). */
    const KeyIndex &key_index() const { return keys_; }
    std::int64_t first_ms() const { return first_ms_; } /* the file's first / last video packet (ms), -1 unknown yet */
    std::int64_t last_ms() const { return last_ms_; }
    std::uint64_t packets_read() const { return packets_read_; } /* video packets read from the file (the tests' cost check) */

private:
    struct PacketInfo {
        std::int64_t ms = 0, index = -1;
        bool key = false;
    };
    int convert(av::Frame *f, Picture &out, int box_w, int box_h, std::string *why);
    bool seek_impl(std::int64_t ms);
    bool retry_at_last_frame(); /* the end came while a seek was still skipping: a seek past the last frame shows the last frame */
    /* E6 */
    std::int64_t to_ms(std::int64_t ts) const;
    std::int64_t floor_ts(std::int64_t ms) const;    /* the largest stream time whose ms is at or before ms */
    int read_video();                               /* the next video packet in pkt_ (put back one first): 1, 0 at the end */
    void put_back();                                /* pkt_ is read again next (pend_) */
    void drop_pending();
    void note_packet();                             /* the index, the ring, the numbers, the first and last */
    void reset_after_seek();
    bool reposition(std::int64_t ms);               /* a seek to the frame (key frame) at or before ms, the decoder flushed */
    int decode_from(std::int64_t min_ms, Picture &out, PacketInfo &got, std::string *why); /* the first frame at or after min_ms */
    int show_mjpeg(std::int64_t t, bool first_if_none, Picture &out, PacketInfo &got, std::string *why);
    int scan_at_or_before(std::int64_t t, bool key_only, bool first_if_none, std::int64_t &found);
    int key_at_or_after(std::int64_t t, bool from_reader, std::int64_t &found, std::int64_t &last_key);
    int land(std::int64_t t, Picture &out, PacketInfo &got, std::string *why);
    int step_impl(Step kind, std::int64_t from, std::int64_t arg, Picture &out, PacketInfo &got, std::string *why);
    void peek_end();                                /* one packet read ahead: is the frame on show the last one? */
    bool ring_find(std::int64_t ms, PacketInfo &pi) const;
    bool ring_prev(std::int64_t ms, std::int64_t &prev) const;
    void nonref(bool on);
    const AvLibs *av_ = nullptr;
    av::FormatContext *ic_ = nullptr;
    av::CodecContext *dec_ = nullptr;
    av::Packet *pkt_ = nullptr;
    av::Packet *pend_ = nullptr; /* E6: a video packet read ahead and put back (read first by read_video) */
    av::Packet *cand_ = nullptr; /* E6: MJPEG, the frame at or before a target while the cluster is read */
    av::Frame *frame_ = nullptr;
    bool has_pend_ = false;
    PacketInfo cur_, pend_info_;
    bool reader_eof_ = false;    /* the reader reached the end since the last seek */
    bool run_fresh_ = true;      /* the next packet read is the first since the open or a seek */
    bool seeked_ = false;        /* a seek happened since the open */
    std::int64_t run_index_ = -1; /* the next packet's number in the file (-1 unknown) */
    std::int64_t run_last_ms_ = -1;
    std::int64_t first_ms_ = -1, last_ms_ = -1;
    std::int64_t out_ms_ = -1;   /* the last frame given (next() or a step) */
    bool cont_ = false;          /* the reader and the decoder go on right after out_ms_ (nothing skipped, no seek since) */
    KeyIndex keys_;
    std::array<PacketInfo, 128> ring_{}; /* the run's last packets, in reading order */
    std::size_t ring_n_ = 0, ring_head_ = 0;
    std::uint64_t packets_read_ = 0;
    int vs_ = -1, codec_ = -1, w_ = 0, h_ = 0;
    av::Rational tb_{1, 1000};
    bool mjpeg_ = false;
    std::atomic<std::uint64_t> box_{0}; /* the box: width in the high half, height in the low */
    PixFmt fmt_ = PixFmt::RGB565;
    std::int64_t duration_ms_ = -1;
    double frame_ms_ = 1000.0 / 30;
    bool rate_declared_ = false, rate_measured_ = false;
    std::int64_t skip_before_ms_ = -1; /* after a seek: frames before it are not shown */
    std::int64_t last_seen_pts_ = -1;  /* the pts of the last frame read since the seek */
    bool end_retry_ = false;           /* the seek may still go back to the last frame once */
    bool skipping_nonref_ = false;
    bool eof_sent_ = false;
    std::uint64_t decoded_ = 0, dropped_ = 0;
};

/* The first picture of a movie of any codec fitted to a box (the scenes list's thumbnails for codecs other than MJPEG). */
bool first_picture(const AvLibs &av, const std::string &path, int box_w, int box_h, PixFmt fmt, Picture &out, std::string *why);

} // namespace vhs
