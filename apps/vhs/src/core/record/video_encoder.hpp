/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a): the H.264 encoder of a recording, through libavcodec opened at run time (record/av_libs.hpp; no codec
 * code is shipped: libx264 comes with Debian's libavcodec, the hardware encoder is the V4L2 memory-to-memory wrapper of the
 * same library, "h264_v4l2m2m", which drives the bcm2835 codec node of the Zero 2 W, the Pi 3A+ and the Pi 4B).
 *
 *   input    the camera's frames as they come: MJPEG (decoded with libavcodec's own MJPEG decoder, one thread) or packed
 *            YUYV (the Zero 2 W's 640x480 default); both are converted to I420 in the video range (record/pixconv.hpp)
 *   timing   the encoder's time base is 1 / fps and the caller passes each frame's slot (its time in the scene times fps,
 *            made strictly increasing), so the hardware encoder's rate control sees the real frame rate and the packets
 *            carry a constant-rate timeline; the packets' pts come back in ms
 *   output   H.264 packets (a keyframe every second, no B-frames: dts = pts), with the codec's extradata available to the
 *            muxer through context() (the global-header flag is set)
 * One owner thread (the recorder's writer). LVGL-free.
 */
#pragma once

#include "av_libs.hpp"
#include "modes/formats.hpp"
#include "pixconv.hpp"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace vhs {

enum class FrameSrc { Mjpeg, Yuyv, I420 }; /* 0.5.0: I420 = the conversion's own frames (push_i420 / frame_planes + submit) */

struct EncodedVideo {
    std::vector<std::uint8_t> data;
    std::int64_t pts_ms = 0;
    std::int64_t dur_ms = 0;
    bool key = false;
};

/* The SPS and PPS NAL units (4-byte start codes) of an Annex B packet, up to its first slice (tests). */
std::vector<std::uint8_t> h264_annexb_headers(const std::uint8_t *d, std::size_t n);

class H264Encoder {
public:
    H264Encoder() = default;
    ~H264Encoder();
    H264Encoder(const H264Encoder &) = delete;
    H264Encoder &operator=(const H264Encoder &) = delete;

    bool open(const AvLibs &av, const EncoderPlan &plan, FrameSrc src, int w, int h, int fps, std::string *err);
    /* One camera frame at the given slot. 0 on success, 1 when the frame was skipped (it did not decode, or has another size:
     * counted in skipped()), negative on an encoder error. */
    int push(const std::uint8_t *data, std::size_t n, std::int64_t slot);
    /* 0.5.0 (conversion): a frame of the planes libavcodec's decoder gave (full or video range), at the encoder's size; or the encoder's
     * own frame to fill (frame_planes, then submit(slot)). Same results as push(). */
    int push_i420(const PlanarSrc &s, std::int64_t slot);
    int frame_planes(I420Dst &dst);
    int submit(std::int64_t slot);
    /* The end: the encoder's delayed frames. */
    int finish();
    bool pop(EncodedVideo &out);
    av::CodecContext *context() const { return enc_; }
    /* The SPS and PPS (Annex B) read from the encoder's first keyframe when the encoder gives no extradata of its own (the
     * hardware one); empty for x264, whose context has them. The muxer's header takes them (MkvMuxer::open). */
    const std::vector<std::uint8_t> &headers() const { return headers_; }
    int width() const { return w_; }
    int height() const { return h_; }
    int fps() const { return fps_; }
    std::uint64_t frames_in() const { return frames_in_; }
    std::uint64_t skipped() const { return skipped_; }
    std::size_t waiting() const { return out_.size(); }
    const std::string &name() const { return name_; }

private:
    int drain(bool flushing = false);
    static std::vector<std::uint8_t> probe_headers(const AvLibs &av, const EncoderPlan &plan, int w, int h, int fps, bool gh,
                                                   std::string *open_err);
    bool decode(const std::uint8_t *data, std::size_t n);
    const AvLibs *av_ = nullptr;
    av::CodecContext *enc_ = nullptr, *dec_ = nullptr;
    av::Frame *eframe_ = nullptr, *dframe_ = nullptr;
    av::Packet *pkt_ = nullptr, *dpkt_ = nullptr;
    FrameSrc src_ = FrameSrc::Mjpeg;
    int w_ = 0, h_ = 0, fps_ = 30;
    std::uint64_t frames_in_ = 0, skipped_ = 0;
    bool finished_ = false, warned_format_ = false;
    std::string name_;
    std::vector<std::uint8_t> headers_;
    std::deque<EncodedVideo> out_;
};

} // namespace vhs
