/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the MKV file and the AAC encoder (brief 6.1, 6.3, 6.5; D8). Used by the recorder's writer thread (and by the
 * repair on the scenes worker); one owner per context (brief 3.3 rule 1). LVGL-free.
 *
 *   MkvMuxer    one MKV part: a video stream whose packets are written as they come (P1: the camera's MJPEG frames,
 *               V_MJPEG, copied unchanged; the VideoSink interface takes any codec's packets, H.264 is P2) and an
 *               optional AAC stream; timestamps in ms (the stream time base 1/1000); the muxer option
 *               cluster_time_limit 1000 ms, so a crash loses about 1 s at most
 *   AacEncoder  FFmpeg's native "aac" (AAC-LC): S16 interleaved in, converted to float planar by own code (no
 *               libswresample), 64 kbit/s at 24 kHz and below, 128 kbit/s above; packets with their pts in samples
 *   remux_mkv() the repair (brief 6.3): copies the packets of a damaged file until the first read error into a new file
 */
#pragma once

#include "av_libs.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace vhs {

enum class VideoCodec { Mjpeg, H264 };
const char *video_codec_name(VideoCodec c); /* "MJPEG", "H.264" */
/* The file extension a codec's scenes get: "mkv" (MJPEG copy), "mp4" (H.264, fragmented). */
const char *container_ext(VideoCodec c);

struct VideoFormat {
    VideoCodec codec = VideoCodec::Mjpeg;
    int w = 0, h = 0;
    int fps = 30;
};

/* Where the recorder puts video packets: it never looks inside them (brief 4.3: the interface must not assume MJPEG). */
class VideoSink {
public:
    virtual ~VideoSink() = default;
    /* 0 or a negative error. pts / duration in ms from the part's start. */
    virtual int write_video(const std::uint8_t *data, std::size_t n, std::int64_t pts_ms, std::int64_t dur_ms, bool key) = 0;
};

struct EncodedAudio {
    std::vector<std::uint8_t> data;
    std::int64_t pts = 0;      /* samples (may start below 0: the encoder's priming) */
    std::int64_t duration = 0; /* samples */
};

class AacEncoder {
public:
    AacEncoder() = default;
    ~AacEncoder();
    AacEncoder(const AacEncoder &) = delete;
    AacEncoder &operator=(const AacEncoder &) = delete;

    bool open(const AvLibs &av, int rate, int channels, std::string *err);
    /* S16 interleaved frames: buffered into the encoder's frames (1024 samples); packets queue up for pop(). */
    int push(const std::int16_t *interleaved, std::size_t frames);
    /* The end: the last partial frame and the encoder's tail. */
    int finish();
    bool pop(EncodedAudio &out);
    int rate() const { return rate_; }
    int channels() const { return channels_; }
    int frame_size() const { return frame_size_; }
    std::int64_t samples_in() const { return samples_in_; }
    av::CodecContext *context() const { return ctx_; }
    static int bit_rate_for(int rate) { return rate <= 24000 ? 64000 : 128000; }

private:
    int send_current(int nb);
    int drain_packets();
    const AvLibs *av_ = nullptr;
    av::CodecContext *ctx_ = nullptr;
    av::Frame *frame_ = nullptr;
    av::Packet *pkt_ = nullptr;
    int rate_ = 0, channels_ = 0, frame_size_ = 1024;
    int fill_ = 0;              /* samples in the frame being filled */
    std::int64_t next_pts_ = 0; /* the pts (samples) of the frame being filled */
    std::int64_t samples_in_ = 0;
    std::deque<EncodedAudio> out_;
    bool finished_ = false;
};

/* 0.5.0 (conversion): an MP4 for a codec other than H.264 (H.265, AV1) and an audio stream copied from a source file (its codec parameters,
 * the packets written through write_audio with their times in ms). */
struct MuxExtra {
    bool mp4 = false;
    const av::CodecParameters *audio_copy = nullptr;
    /* 0.8.0 (Edit and Merge, report 065 2.1): copy mode. video_copy: the input video stream's codec parameters, taken whole
     * with their extradata (the avcC of an H.264 MP4); `open`'s VideoFormat then only says MKV or MP4 (H.264 is MP4; `mp4`
     * forces MP4 for another codec) and video_ctx / video_headers are not used. video_tb / audio_tb: the input streams'
     * time bases (num 0: ms, as before); the streams ask for them, and write_copy() takes pts, dts and duration in them,
     * so no rounding to ms (the 21.33 ms AAC frames). */
    const av::CodecParameters *video_copy = nullptr;
    av::Rational video_tb{0, 1};
    av::Rational audio_tb{0, 1};
};

class MkvMuxer : public VideoSink {
public:
    MkvMuxer() = default;
    ~MkvMuxer() override;
    MkvMuxer(const MkvMuxer &) = delete;
    MkvMuxer &operator=(const MkvMuxer &) = delete;

    /* audio: the encoder whose parameters the AAC stream takes (null: video only). 0.2.0: H.264 goes into a fragmented MP4
     * (movflags +frag_keyframe+empty_moov+default_base_moof+delay_moov, fragments of at least 2 s cut at a keyframe: a
     * power cut leaves every complete fragment playable, plan 3.3), the video stream taking its parameters (and extradata)
     * from `video_ctx`, the H.264 encoder's context; MJPEG stays in MKV and ignores it. video_headers (Annex B SPS and PPS): the
     * extradata of an encoder that gives none of its own (the V4L2 one puts them in its first keyframe); the muxer's avcC is
     * made from them. */
    bool open(const AvLibs &av, const std::string &path, const VideoFormat &v, const AacEncoder *audio, std::string *err,
              av::CodecContext *video_ctx = nullptr, const std::vector<std::uint8_t> *video_headers = nullptr,
              const MuxExtra *extra = nullptr);
    int write_video(const std::uint8_t *data, std::size_t n, std::int64_t pts_ms, std::int64_t dur_ms, bool key) override;
    int write_audio(const std::uint8_t *data, std::size_t n, std::int64_t pts_ms, std::int64_t dur_ms);
    /* 0.8.0 copy mode: a copied packet with its own dts (av::kNoPts: dts = pts), times in the input stream's time base
     * (MuxExtra::video_tb / audio_tb; ms when that was not given). An audio packet without an audio stream is dropped (0). */
    int write_copy(bool video, const std::uint8_t *data, std::size_t n, std::int64_t pts, std::int64_t dts, std::int64_t dur, bool key);
    /* the time base write_copy() takes for a stream (the input's, or 1/1000) */
    av::Rational input_time_base(bool video) const { return in_tb_[video ? 0 : 1]; }
    /* avio_flush: what the muxer wrote reaches the file (the caller fdatasyncs it). */
    void flush();
    /* The trailer (cues, sizes), then the file is closed. */
    int close(std::string *err);
    bool is_open() const { return fmt_ != nullptr; }
    bool has_audio() const { return audio_index_ >= 0; }
    std::uint64_t bytes() const { return bytes_; } /* packet bytes written */
    std::uint64_t video_packets() const { return video_packets_; }

private:
    int write(int stream, const std::uint8_t *data, std::size_t n, std::int64_t pts_ms, std::int64_t dur_ms, bool key);
    /* the packet in the output stream's time base */
    int write_raw(int stream, const std::uint8_t *data, std::size_t n, std::int64_t pts, std::int64_t dts, std::int64_t dur, bool key);
    const AvLibs *av_ = nullptr;
    av::FormatContext *fmt_ = nullptr;
    av::Packet *pkt_ = nullptr;
    int audio_index_ = -1;
    av::Rational tb_[2] = {{1, 1000}, {1, 1000}};    /* the output streams' (the muxer's choice after the header) */
    av::Rational in_tb_[2] = {{1, 1000}, {1, 1000}}; /* write_copy()'s input time bases */
    std::uint64_t bytes_ = 0, video_packets_ = 0;
    bool header_ = false;
};

struct RemuxResult {
    bool ok = false;               /* a file was written with at least one video packet */
    std::uint64_t video_packets = 0, audio_packets = 0;
    std::int64_t duration_ms = 0;  /* the last video packet's end */
    bool stopped_at_error = false; /* the copy ended at a read error (the damage), not at a clean end */
    std::string error;
};

/* Copies the packets of `in` into a new MKV `out` until the first read error (brief 6.3 step 1). */
RemuxResult remux_mkv(const AvLibs &av, const std::string &in, const std::string &out);

/* x * num / den rounded to the nearest, without overflow for the values VHS uses. */
std::int64_t rescale(std::int64_t x, std::int64_t num, std::int64_t den);

/* S16 interleaved -> float planar, own code (brief 6.1: no libswresample). planes[c] holds `frames` floats. */
void s16_to_float_planar(const std::int16_t *in, std::size_t frames, int channels, float *const *planes);

} // namespace vhs
