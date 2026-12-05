/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P2d (0.4.0): the microphone. The processing chain before the encoder (Cassette's gain, low cut and limiter on known
 * vectors, the mute that is silence of exactly the length it replaces, the meter), the silence detector (3 s of zeros, never
 * while muted), the card's level as a percent through the fake mixer (nothing written unless asked), the settings keys, the
 * sound input rows (camera microphone first and Default, the first card when there is none, cards by name, Bluetooth headsets
 * and the paired ones that are off, No sound), the Bluetooth microphone through the fake sound server (the exact source, the call
 * rate, mono, the guards), and the controller's Microphone page.
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "audio/bt_capture.hpp"
#include "audio/dsp/processing_sink.hpp"
#include "audio/fake_alsa.hpp"
#include "audio/level.hpp"
#include "audio/mic_level.hpp"
#include "audio/sound_input.hpp"
#include "live/clock.hpp"
#include "play/pulse/fake_pulse.hpp"
#include "play/pulse/pulse_probe.hpp"
#include "settings/settings.hpp"

#include <cmath>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

bool wait_for(int ms, const std::function<bool()> &pred);
std::string make_temp_dir(const char *tag);
void rm_tree(const std::string &dir);

using namespace vhs;

namespace {

struct Collect : FrameSink {
    std::vector<std::int16_t> s;
    size_t calls = 0;
    mutable std::mutex m;
    size_t write(const void *f, size_t n) override
    {
        std::lock_guard<std::mutex> lock(m);
        const auto *p = static_cast<const std::int16_t *>(f);
        s.insert(s.end(), p, p + n);
        ++calls;
        return n;
    }
    size_t count() const /* from another thread than the writer's */
    {
        std::lock_guard<std::mutex> lock(m);
        return s.size();
    }
};

AudioFormat mono(std::uint32_t rate = 16000)
{
    AudioFormat f;
    f.rate = rate;
    f.channels = 1;
    f.bits = 16;
    return f;
}

std::vector<std::int16_t> sine(double hz, double amp, std::size_t n, std::uint32_t rate = 16000)
{
    std::vector<std::int16_t> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<std::int16_t>(amp * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / rate));
    return v;
}

double peak_of(const std::vector<std::int16_t> &v, std::size_t from = 0)
{
    double p = 0;
    for (std::size_t i = from; i < v.size(); ++i) p = std::max(p, std::fabs(static_cast<double>(v[i])));
    return p;
}

double rms_of(const std::vector<std::int16_t> &v, std::size_t from = 0)
{
    double a = 0;
    for (std::size_t i = from; i < v.size(); ++i) a += static_cast<double>(v[i]) * v[i];
    return std::sqrt(a / static_cast<double>(std::max<std::size_t>(1, v.size() - from)));
}

void dsp()
{
    /* gain: +6 dB doubles, +12 dB quadruples (1 dB steps are the page's: 6 steps = 6 dB); no change at 0 dB (the DC blocker is a
     * 5 Hz-class filter: a 1 kHz tone passes it) */
    {
        Collect out;
        ProcessingSink p(mono(), &out);
        const std::vector<std::int16_t> in = sine(1000, 3000, 16000);
        p.write(in.data(), in.size());
        CHECK_EQ(out.s.size(), in.size()); /* no latency, no gap: as many frames out as in */
        CHECK_NEAR(rms_of(out.s, 4000) / rms_of(in, 4000), 1.0, 0.02);
        Collect g6;
        ProcessingSink p6(mono(), &g6);
        p6.set_soft_gain_db(6);
        p6.write(in.data(), in.size());
        CHECK_NEAR(rms_of(g6.s, 4000) / rms_of(in, 4000), 1.995, 0.05);
        Collect g12;
        ProcessingSink p12(mono(), &g12);
        p12.set_soft_gain_db(12);
        p12.write(in.data(), in.size());
        CHECK_NEAR(rms_of(g12.s, 4000) / rms_of(in, 4000), 3.98, 0.1);
        CHECK_EQ(p6.clip_count(), std::uint64_t(0));
    }
    /* +24 dB on a loud tone saturates at full scale (counted) and never wraps */
    {
        Collect out;
        ProcessingSink p(mono(), &out);
        p.set_soft_gain_db(24);
        const std::vector<std::int16_t> in = sine(1000, 20000, 8000);
        p.write(in.data(), in.size());
        CHECK(p.clip_count() > 0);
        for (std::int16_t s : out.s) CHECK(s >= -32768 && s <= 32767);
        CHECK(peak_of(out.s) >= 32760);
        CHECK(p.levels().ch[0].clips > 0 || p.levels().ch[0].peak_lamp);
    }
    /* the limiter: the same tone at +24 dB never passes -1 dBFS (0.891 of full scale), no clipping surprises */
    {
        Collect out;
        ProcessingSink p(mono(), &out);
        p.set_soft_gain_db(24);
        p.set_limiter(true);
        const std::vector<std::int16_t> in = sine(1000, 20000, 8000);
        p.write(in.data(), in.size());
        CHECK(peak_of(out.s) <= 32768.0 * 0.8914 + 2);
        CHECK(peak_of(out.s) > 20000); /* it limits, it does not kill the sound */
        CHECK_EQ(p.clip_count(), std::uint64_t(0));
        CHECK_EQ(out.s.size(), in.size());
    }
    /* the low cut: 80 Hz second order, -3 dB at 80 Hz, -12 dB an octave down, a 1 kHz tone untouched */
    {
        const std::vector<std::int16_t> lo = sine(40, 8000, 16000), mid = sine(1000, 8000, 16000), at80 = sine(80, 8000, 16000);
        auto run = [&](const std::vector<std::int16_t> &in, bool on) {
            Collect out;
            ProcessingSink p(mono(), &out);
            p.set_highpass(on);
            p.write(in.data(), in.size());
            return rms_of(out.s, 8000) / rms_of(in, 8000);
        };
        CHECK(run(lo, true) < 0.35);            /* an octave under the cut-off: about -12 dB (and the DC blocker) */
        CHECK(run(lo, false) > 0.9);
        CHECK_NEAR(run(mid, true), 1.0, 0.03);
        CHECK_NEAR(run(at80, true), 0.707, 0.06); /* -3 dB at the cut-off */
    }
    /* mute: silence of exactly the length it replaces, across chunks and writes, then the sound again; no gap, no filter state carried */
    {
        Collect out;
        ProcessingSink p(mono(), &out, 512);
        p.set_soft_gain_db(6);
        p.set_limiter(true);
        p.set_highpass(true);
        const std::vector<std::int16_t> in = sine(1000, 6000, 3000);
        p.write(in.data(), in.size());
        const std::size_t before = out.s.size();
        p.set_mute(true);
        for (int i = 0; i < 5; ++i) p.write(in.data(), 1000 + static_cast<std::size_t>(i) * 77); /* odd sizes over chunk borders */
        std::size_t muted = 0;
        for (int i = 0; i < 5; ++i) muted += 1000 + static_cast<std::size_t>(i) * 77;
        CHECK_EQ(out.s.size(), before + muted);
        CHECK_NEAR(peak_of(out.s, before), 0.0, 0.5);
        CHECK_EQ(p.levels().ch[0].bar, 0); /* the meter reads the zeros: dark */
        p.set_mute(false);
        const std::size_t at = out.s.size();
        p.write(in.data(), in.size());
        CHECK_EQ(out.s.size(), at + in.size());
        CHECK(peak_of(out.s, at + 1000) > 3000); /* the sound is back */
    }
    /* the meter: a -20 dBFS tone lights 7 or 8 of the 15 bars, peak lamp off; a full-scale burst lights the PEAK lamp */
    {
        Collect out;
        ProcessingSink p(mono(), &out);
        const std::vector<std::int16_t> in = sine(440, 3277, 3200);
        p.write(in.data(), in.size());
        const MeterSnapshot m = p.levels();
        CHECK(m.ch[0].bar == 7 || m.ch[0].bar == 8);
        CHECK(!m.ch[0].peak_lamp);
        const std::vector<std::int16_t> loud = sine(440, 32000, 3200);
        p.write(loud.data(), loud.size());
        CHECK(p.levels().ch[0].peak_lamp);
        CHECK_EQ(p.levels().ch[0].bar, 14); /* -0.2 dBFS: the 14th of 15 steps (the 15th is 0 dBFS itself) */
    }
    /* a big block goes through in chunks without allocating more than once (all buffers belong to the constructor): the count and order hold */
    {
        Collect out;
        ProcessingSink p(mono(48000), &out, 2048);
        std::vector<std::int16_t> in(48000 * 3);
        for (std::size_t i = 0; i < in.size(); ++i) in[i] = static_cast<std::int16_t>(i % 2000);
        p.set_mute(false);
        CHECK_EQ(p.write(in.data(), in.size()), in.size());
        CHECK_EQ(out.s.size(), in.size());
    }
}

void silence()
{
    SoundLevel lv;
    lv.reset(16000, 1);
    const std::vector<std::int16_t> zeros(16000, 0);
    lv.feed(zeros.data(), zeros.size());
    lv.feed(zeros.data(), zeros.size());
    CHECK(!lv.silence_event()); /* 2 s */
    lv.feed(zeros.data(), zeros.size());
    CHECK(lv.silence_event()); /* 3 s of exact zeros: once */
    lv.feed(zeros.data(), zeros.size());
    CHECK(!lv.silence_event()); /* once per scene */
    /* muted: nothing counts, however long; unmuted, the count starts again */
    SoundLevel m;
    m.reset(16000, 1);
    m.set_muted(true);
    for (int i = 0; i < 6; ++i) m.feed(zeros.data(), zeros.size());
    CHECK(!m.silence_event() && !m.silence_seen());
    m.set_muted(false);
    m.feed(zeros.data(), zeros.size());
    m.feed(zeros.data(), zeros.size());
    CHECK(!m.silence_event());
    m.feed(zeros.data(), zeros.size());
    CHECK(m.silence_event());
    /* a quiet room is not silence */
    SoundLevel q;
    q.reset(16000, 1);
    std::vector<std::int16_t> noise(16000, 0);
    for (std::size_t i = 0; i < noise.size(); i += 100) noise[i] = 1;
    for (int i = 0; i < 6; ++i) q.feed(noise.data(), noise.size());
    CHECK(!q.silence_event() && !q.lamp());
}

void level_percent()
{
    CHECK_EQ(MicLevel::raw_to_percent(12, 0, 15), 80);
    CHECK_EQ(MicLevel::raw_to_percent(0, 0, 15), 0);
    CHECK_EQ(MicLevel::raw_to_percent(15, 0, 15), 100);
    CHECK_EQ(MicLevel::percent_to_raw(80, 0, 15, 1), 12);
    CHECK_EQ(MicLevel::percent_to_raw(100, 0, 15, 1), 15);
    CHECK_EQ(MicLevel::percent_to_raw(50, 0, 127, 1), 64);
    CHECK_EQ(MicLevel::percent_to_raw(50, 0, 100, 10), 50);
    CHECK_EQ(MicLevel::clamp_step(82), 80);
    CHECK_EQ(MicLevel::clamp_step(83), 85);
    CHECK_EQ(MicLevel::clamp_step(120), 100);
    CHECK_EQ(MicLevel::clamp_step(-5), 0);
    FakeMicOptions o = fake_mic_options("tone,level");
    FakeAlsa alsa(o);
    MicLevel lv(alsa, "hw:CARD=CM969");
    CHECK(lv.discover() && lv.has());
    CHECK_EQ(lv.control(), std::string("Mic Capture Volume"));
    CHECK_EQ(lv.percent(), 80);
    CHECK_EQ(alsa.mixer_writes(), 0); /* reading never writes (the level is left as found) */
    int applied = 0;
    CHECK_EQ(lv.set_percent(85, &applied), 0);
    CHECK_EQ(applied, 87); /* 13 of 15: the percent is the raw position, not rounded to 5 */
    CHECK_EQ(alsa.mixer_value(), 13);
    CHECK_EQ(lv.percent(), 87);
    CHECK_EQ(lv.set_percent(300, &applied), 0);
    CHECK_EQ(applied, 100);
    CHECK_EQ(alsa.mixer_value(), 15);
    /* a card without the control: nothing to set */
    FakeAlsa plain(fake_mic_options("tone"));
    MicLevel none(plain, "hw:CARD=CM969");
    CHECK(!none.discover() && !none.has());
    CHECK_EQ(none.percent(), -1);
    CHECK(none.set_percent(50) < 0);
    CHECK_EQ(plain.mixer_writes(), 0);
}

/* I1 (board test, seveninch 2026-12-04): a press moves by 5 % or one raw step, whichever is more, so it is never lost to rounding */
void level_steps()
{
    CHECK_EQ(MicLevel::press_delta(0, 15, 1), 1L);
    CHECK_EQ(MicLevel::press_delta(0, 31, 1), 2L);
    CHECK_EQ(MicLevel::press_delta(0, 99, 1), 5L);
    CHECK_EQ(MicLevel::press_delta(0, 255, 1), 13L);
    CHECK_EQ(MicLevel::press_delta(0, 1, 1), 1L);
    CHECK_EQ(MicLevel::press_delta(0, 100, 10), 10L);
    for (long mx : {1L, 15L, 31L, 99L, 255L}) {
        FakeMicOptions o = fake_mic_options("tone,level");
        o.mixer_max = mx;
        o.mixer_start = 0;
        FakeAlsa alsa(o);
        MicLevel lv(alsa, "hw:CARD=CM969");
        CHECK(lv.discover());
        CHECK_EQ(lv.percent(), 0);
        /* up from the bottom: strictly rising, the last press lands on the top, then plus does nothing */
        int prev = -1, ap = 0, presses = 0;
        long raw_prev = -1;
        while (alsa.mixer_value() < mx && presses < 400) {
            CHECK_EQ(lv.step_level(1, &ap), 0);
            ++presses;
            CHECK(ap > prev);
            CHECK(alsa.mixer_value() > raw_prev);
            CHECK_EQ(lv.percent(), ap); /* the shown percent is the card's, whatever was pressed */
            prev = ap;
            raw_prev = alsa.mixer_value();
        }
        CHECK(presses > 0 && presses < 400);
        CHECK_EQ(alsa.mixer_value(), mx);
        CHECK_EQ(ap, 100);
        const int w = alsa.mixer_writes();
        CHECK_EQ(lv.step_level(1, &ap), 0);
        CHECK_EQ(ap, 100);
        CHECK_EQ(alsa.mixer_writes(), w); /* at the top: nothing written */
        /* down from the top: strictly falling, reaches 0 */
        prev = 101;
        raw_prev = mx + 1;
        presses = 0;
        while (alsa.mixer_value() > 0 && presses < 400) {
            CHECK_EQ(lv.step_level(-1, &ap), 0);
            ++presses;
            CHECK(ap < prev);
            CHECK(alsa.mixer_value() < raw_prev);
            prev = ap;
            raw_prev = alsa.mixer_value();
        }
        CHECK(presses > 0 && presses < 400);
        CHECK_EQ(ap, 0);
        CHECK_EQ(alsa.mixer_value(), 0L);
        CHECK_EQ(lv.step_level(-1, &ap), 0);
        CHECK_EQ(ap, 0);
        /* the seveninch card's walk: 16 steps, 14 of 15 (93 %) pressed down leaves it at once, and so does 90 % */
        if (mx == 15) {
            lv.set_percent(93);
            CHECK_EQ(alsa.mixer_value(), 14L);
            lv.step_level(-1, &ap);
            CHECK_EQ(alsa.mixer_value(), 13L);
            CHECK_EQ(ap, 87);
        }
    }
    FakeAlsa plain(fake_mic_options("tone"));
    MicLevel none(plain, "hw:CARD=CM969");
    CHECK(!none.discover());
    CHECK(none.step_level(1) < 0);
    CHECK_EQ(plain.mixer_writes(), 0);
}

/* The key of a card's level: a card without an identity does not share "||" */
void level_keys()
{
    CardInfo a;
    a.id = "C270";
    CardInfo b;
    b.id = "Other";
    CHECK_EQ(sound_descriptor(a), std::string("||"));
    CHECK_EQ(level_key(a), std::string("||#C270"));
    CHECK(level_key(a) != level_key(b));
    CardInfo c; /* nothing to tell it by */
    CHECK(level_key(c).empty());
    CardInfo n;
    n.id = "PCH";
    n.name = "HDA Intel PCH";
    CHECK_EQ(level_key(n), std::string("HDA Intel PCH||#PCH"));
    CardInfo u; /* a USB card keeps the descriptor Cassette uses */
    u.id = "Device";
    u.name = "USB Audio Device";
    u.usb_by_id = "/dev/snd/by-id/usb-X";
    u.usb_id = "0d8c:0014";
    CHECK_EQ(level_key(u), sound_descriptor(u));
    /* two nameless cards keep two levels in the settings */
    Settings s;
    s.set_level(level_key(a), 40);
    s.set_level(level_key(b), 70);
    CHECK_EQ(s.level_of(level_key(a))->percent, 40);
    CHECK_EQ(s.level_of(level_key(b))->percent, 70);
    CHECK(s.level_of("||") == nullptr);
    const std::string text = settings_to_json(s, nullptr);
    Settings r;
    CHECK(settings_from_json(text, r, nullptr));
    CHECK(r == s);
}

void settings_keys()
{
    Settings s;
    s.mic_gain_db = 9;
    s.mic_mute = true;
    s.mic_low_cut = true;
    s.mic_limiter = true;
    s.set_level("CM969||", 75);
    s.set_level("Device|usb|0d8c:0014", 40);
    const std::string text = settings_to_json(s, nullptr);
    CHECK(text.find("\"mic_gain_db\": 9") != std::string::npos);
    Settings b;
    CHECK(settings_from_json(text, b, nullptr));
    CHECK(b == s);
    CHECK_EQ(b.level_of("CM969||")->percent, 75);
    CHECK(b.level_of("x") == nullptr);
    b.set_level("CM969||", -1); /* forgotten */
    CHECK(b.level_of("CM969||") == nullptr && b.mic_levels.size() == std::size_t(1));
    /* defaults write nothing; bad values are clamped or dropped */
    const std::string def = settings_to_json(Settings(), nullptr);
    CHECK(def.find("mic_") == std::string::npos);
    Settings c;
    CHECK(settings_from_json("{\"mic_gain_db\": 90, \"mic_mute\": \"yes\", \"mic_levels\": {\"A\": 250, \"B\": \"x\"}}", c, nullptr));
    CHECK_EQ(c.mic_gain_db, 24);
    CHECK(!c.mic_mute);
    CHECK_EQ(c.level_of("A")->percent, 100);
    CHECK(c.level_of("B") == nullptr);
    Settings o;
    apply_settings_overrides(o, "mic_mute=true,mic_gain_db=6,mic_low_cut=1");
    CHECK(o.mic_mute && o.mic_low_cut && o.mic_gain_db == 6 && !o.mic_limiter);
}

BtInput headset(const std::string &mac, const std::string &name, bool usable, std::uint32_t rate = 16000)
{
    BtInput b;
    b.mac = mac;
    b.id = "bt:" + mac;
    b.label = name;
    b.kind = "headset";
    b.rate = rate;
    b.connected = usable;
    b.usable = usable;
    if (usable) b.source = "bluez_input." + mac + ".0";
    else b.reason = "Not connected: connect it in Settings > Bluetooth";
    return b;
}

void source_list()
{
    FakeAlsa alsa(fake_mic_options("tone,usbaudio,builtin"));
    const MicCard cam = camera_mic_by_port(alsa, "1-1.2");
    CHECK(cam.found);
    const std::vector<BtInput> bt = {headset("70:BF:92:53:6B:8B", "Evolve 80", true), headset("70:BF:92:53:6B:8C", "Beats Fit Pro", false)};
    std::vector<SoundChoice> rows = sound_choices(alsa, "", cam, bt);
    /* the camera microphone first, the Default and chosen; the other cards by name; the headsets; No sound */
    CHECK_EQ(rows.size(), std::size_t(6));
    CHECK_EQ(rows[0].id, std::string("auto"));
    CHECK_EQ(rows[0].label, std::string("Camera microphone"));
    CHECK(rows[0].is_default && rows[0].chosen);
    CHECK_EQ(rows[1].label, std::string("USB Audio Device"));
    CHECK_EQ(rows[2].label, std::string("HDA Intel PCH"));
    CHECK(!rows[1].is_default && !rows[1].chosen && rows[1].id.find("USB Audio Device|") == 0); /* by name, never by index */
    CHECK_EQ(rows[3].id, std::string("bt:70:BF:92:53:6B:8B"));
    CHECK_EQ(rows[3].label, std::string("Evolve 80"));
    CHECK_EQ(rows[3].detail, std::string("Bluetooth headset - speech quality"));
    CHECK_EQ(rows[3].trail, std::string("16 kHz"));
    CHECK(!rows[3].dimmed);
    CHECK_EQ(rows[4].label, std::string("Beats Fit Pro"));
    CHECK_EQ(rows[4].detail, std::string("The headset microphone is off"));
    CHECK(rows[4].dimmed);
    CHECK_EQ(rows[5].id, std::string("none"));
    CHECK_EQ(rows[5].label, std::string("No sound"));
    int defaults = 0, chosen = 0;
    for (const SoundChoice &r : rows) defaults += r.is_default, chosen += r.chosen;
    CHECK_EQ(defaults, 1);
    CHECK_EQ(chosen, 1);
    /* a narrow-band headset says 8 kHz */
    CHECK_EQ(bt_choice_trail(headset("A", "x", true, 8000)), std::string("8 kHz"));
    /* each stored choice marks its row */
    rows = sound_choices(alsa, rows[1].id, cam, bt);
    CHECK(rows[1].chosen && !rows[0].chosen);
    rows = sound_choices(alsa, "bt:70:BF:92:53:6B:8B", cam, bt);
    CHECK(rows[3].chosen && !rows[0].chosen);
    rows = sound_choices(alsa, "none", cam, bt);
    CHECK(rows[5].chosen && !rows[0].chosen);
    /* a stored card or headset that is gone: the Default is in force */
    rows = sound_choices(alsa, "Gone card|usb|1234:5678", cam, bt);
    CHECK(rows[0].chosen);
    rows = sound_choices(alsa, "bt:70:BF:92:53:6B:99", cam, bt);
    CHECK(rows[0].chosen);
    /* no camera microphone: the first capture card is the Default, and the row is the card's own (no Camera microphone row) */
    FakeAlsa nocam(fake_mic_options("none,usbaudio,builtin"));
    const MicCard none = camera_mic_by_port(nocam, "1-1.2");
    CHECK(!none.found);
    rows = sound_choices(nocam, "", none, {});
    CHECK_EQ(rows.size(), std::size_t(3));
    CHECK_EQ(rows[0].label, std::string("USB Audio Device"));
    CHECK(rows[0].is_default && rows[0].chosen && rows[0].id == "auto");
    CHECK_EQ(rows[1].label, std::string("HDA Intel PCH"));
    CHECK_EQ(rows[2].label, std::string("No sound"));
    /* the plans */
    SoundPlan p = plan_sound_input(alsa, "", cam, &bt);
    CHECK(p.source == SoundSource::CameraMic && p.note.empty());
    p = plan_sound_input(alsa, "bt:70:BF:92:53:6B:8B", cam, &bt);
    CHECK(p.source == SoundSource::Bluetooth && p.chose_card && p.bt.usable && p.name == "Evolve 80");
    p = plan_sound_input(alsa, "bt:70:BF:92:53:6B:8C", cam, &bt);
    CHECK(p.source == SoundSource::Bluetooth && !p.bt.usable); /* refused later, with the reason */
    p = plan_sound_input(alsa, "bt:70:BF:92:53:6B:99", cam, &bt);
    CHECK(p.source == SoundSource::CameraMic);
    CHECK_EQ(p.note, std::string("Sound input 70:BF:92:53:6B:99 is not here: using Default."));
    p = plan_sound_input(alsa, "none", cam, &bt);
    CHECK(p.chose_none);
    p = plan_sound_input(alsa, "", cam, nullptr);
    CHECK(p.source == SoundSource::CameraMic);
    CHECK_EQ(p.name.empty(), false); /* the input's name for the silence toast */
}

void bluetooth()
{
    FakePulse pulse;
    pulse.sources.push_back(fake_bt_source("70:BF:92:53:6B:8B", 16000, 70));
    pulse.sinks.push_back(fake_bt_sink("70:BF:92:53:6B:8B", 70));
    pulse.cards.push_back(fake_bt_card("70:BF:92:53:6B:8B", 70, true, "headset-head-unit"));
    std::vector<PulseDevice> src, snk;
    std::vector<PulseCard> cards;
    CHECK_EQ(pulse.connect("vhs", 100), 0);
    pulse.list_sources(src);
    pulse.list_sinks(snk);
    pulse.list_cards(cards);
    const std::vector<BtInput> list = bt_inputs(pulse_probe(src, snk, cards));
    CHECK_EQ(list.size(), std::size_t(1));
    CHECK(list[0].usable);
    CHECK_EQ(list[0].rate, std::uint32_t(16000));
    /* the exact source, the call rate, mono, DONT_MOVE */
    BtOpenResult r = open_bt_input(pulse, list[0]);
    CHECK(r.ok && r.cap);
    CHECK_EQ(r.rate, std::uint32_t(16000));
    CHECK_EQ(r.channels, 1u);
    CHECK_EQ(pulse.streams.size(), std::size_t(1));
    CHECK_EQ(pulse.streams[0].requested, list[0].source);
    CHECK((pulse.streams[0].flags & 0x200u) != 0); /* PA_STREAM_DONT_MOVE */
    bool dont_move = false;
    for (const auto &kv : pulse.streams[0].props) dont_move = dont_move || (kv.first == "node.dont-move" && kv.second == "true");
    CHECK(dont_move);
    /* frames go to the sink; the recorder's clock gets pairs; the thread ends when the server kills the source */
    Collect sink;
    std::atomic<int> clocks{0};
    CaptureOptions co;
    co.clock_every_s = 0.05;
    co.on_clock = [&clocks](std::int64_t, std::uint64_t) { ++clocks; };
    BtInputCapture cap(std::move(r.cap), sink, co);
    CHECK(cap.start());
    std::vector<std::int16_t> tone = sine(440, 3000, 1600);
    for (int i = 0; i < 12; ++i) {
        pulse.deliver(0, tone.data(), tone.size());
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(wait_for(2000, [&] { return sink.count() >= 16000; }));
    CHECK(wait_for(2000, [&] { return clocks.load() > 0; }));
    CHECK(cap.running());
    pulse.remove_source(list[0].source); /* the headset leaves: the server kills the stream */
    CHECK(wait_for(3000, [&] { return !cap.running(); }));
    CHECK(cap.stats().stop_reason == CaptureError::Unplugged);
    CHECK(cap.stats().frames_captured >= 16000);
    cap.stop();
    /* a stream the server attached to another microphone: the identity guard ends it, nothing of the other is recorded */
    FakePulse p2;
    p2.sources.push_back(fake_bt_source("70:BF:92:53:6B:8B", 16000, 70));
    p2.sources.push_back(fake_usb_source("usb-Other", 48000, 1, 50));
    p2.sinks.push_back(fake_bt_sink("70:BF:92:53:6B:8B", 70));
    p2.cards.push_back(fake_bt_card("70:BF:92:53:6B:8B", 70, true, "headset-head-unit"));
    p2.attach_elsewhere = p2.sources[1].name;
    BtOpenResult moved = open_bt_input(p2, list[0]);
    CHECK(!moved.ok); /* kPulseMoved: refused at the open (the stream is closed again) */
    CHECK(!moved.why.empty());
    /* a device that is off, or no server: refused with a sentence */
    BtOpenResult off = open_bt_input(pulse, headset("70:BF:92:53:6B:8C", "Beats", false));
    CHECK(!off.ok && !off.why.empty());
    FakePulse down;
    down.server_down = true;
    BtOpenResult nod = open_bt_input(down, list[0]);
    CHECK(!nod.ok && !nod.why.empty());
}

ControllerConfig mcfg(const std::string &folder, const std::string &settings, const std::string &mic, const std::string &bt = "")
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = !settings.empty();
    c.settings_path = settings;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = folder;
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.fake_mic = mic;
    c.fake_bt = bt;
    return c;
}

void controller_page()
{
    const std::string dir = make_temp_dir("p2d");
    const std::string settings = dir + "/settings.json";
    {
        Controller ctl(mcfg(dir + "/f", settings, "tone,level"));
        ctl.start();
        CHECK(wait_for(5000, [&] { return ctl.step(mono_ms()).state == CamState::Streaming; }));
        CHECK(!ctl.mic_changed());
        ctl.mic_open();
        MicView v = ctl.mic_view();
        CHECK(v.open && v.level_ok && v.level == 80 && !v.bt && !v.problem);
        CHECK(wait_for(3000, [&] { return ctl.mic_view().meter.ch[0].bar >= 7; })); /* the tone lights the bars */
        ctl.mic_set_gain(6);
        CHECK(wait_for(3000, [&] { return ctl.mic_view().meter.ch[0].bar >= 9; }));
        ctl.mic_set_mute(true);
        CHECK(wait_for(3000, [&] { return ctl.mic_view().meter.ch[0].bar == 0; })); /* muted: a dark meter */
        ctl.mic_set_mute(false);
        CHECK(wait_for(3000, [&] { return ctl.mic_view().meter.ch[0].bar >= 7; }));
        ctl.mic_set_low_cut(true);
        ctl.mic_set_limiter(true);
        ctl.mic_set_level(85); /* the card has 16 steps: 85 % is 13 of 15, which reads 87 % */
        CHECK_EQ(ctl.mic_view().level, 87);
        CHECK(ctl.mic_changed());
        ctl.mic_close();
        CHECK(!ctl.mic_view().open);
        CHECK_EQ(ctl.settings().mic_gain_db, 6);
        CHECK(ctl.settings().mic_low_cut && ctl.settings().mic_limiter && !ctl.settings().mic_mute);
        ctl.stop();
    }
    {
        /* the settings come back at the next run, and the card's level is written again when it opens */
        Controller ctl(mcfg(dir + "/f", settings, "tone,level"));
        CHECK_EQ(ctl.settings().mic_gain_db, 6);
        CHECK(ctl.settings().mic_limiter && ctl.settings().mic_low_cut);
        CHECK(ctl.mic_changed());
        ctl.mic_open();
        CHECK(ctl.mic_view().open);
        CHECK_EQ(ctl.mic_view().level, 87);
        ctl.mic_close();
    }
    {
        /* hide and show with the Microphone page open (X-Background=run, design QA D-68): hide closes the input (no capture thread, no
         * card held), show opens it again and the meter runs; closing twice and opening twice are harmless */
        Controller ctl(mcfg(dir + "/i", "", "tone,level"));
        CHECK(!ctl.mic_is_open());
        ctl.mic_open();
        CHECK(ctl.mic_is_open() && ctl.mic_view().open);
        CHECK(wait_for(3000, [&] { return ctl.mic_view().meter.ch[0].bar >= 7; }));
        ctl.mic_close(); /* hidden */
        CHECK(!ctl.mic_is_open() && !ctl.mic_view().open);
        ctl.mic_close();
        CHECK(!ctl.mic_is_open());
        ctl.mic_open(); /* shown */
        CHECK(ctl.mic_is_open() && ctl.mic_view().open);
        CHECK(wait_for(3000, [&] { return ctl.mic_view().meter.ch[0].bar >= 7; }));
        ctl.mic_open();
        CHECK(ctl.mic_is_open() && ctl.mic_view().open);
        ctl.mic_close();
        CHECK(!ctl.mic_is_open());
    }
    {
        /* no level control (the CM969 as found): Not applicable, and nothing is written */
        Controller ctl(mcfg(dir + "/g", "", "tone"));
        ctl.mic_open();
        const MicView v = ctl.mic_view();
        CHECK(v.open && !v.level_ok);
        ctl.mic_set_level(50); /* ignored */
        CHECK(!ctl.mic_view().level_ok);
        ctl.mic_close();
    }
    {
        /* a headset: the meter runs on it and Input level is not applicable */
        ControllerConfig c = mcfg(dir + "/h", "", "tone,level", "Evolve 80,Beats Fit Pro:off");
        c.settings_overrides = "sound_input=bt:70:BF:92:53:6B:8B";
        Controller ctl(c);
        ctl.start(); /* the camera has been open: its USB port says which card is its microphone */
        CHECK(wait_for(5000, [&] { return ctl.step(mono_ms()).state == CamState::Streaming; }));
        ctl.stop();
        ctl.bt_refresh();
        CHECK(ctl.bt_listed());
        const std::vector<SoundChoice> rows = ctl.sound_choices();
        CHECK_EQ(rows[0].label, std::string("Camera microphone"));
        CHECK_EQ(rows[1].label, std::string("Evolve 80"));
        CHECK(rows[1].chosen && !rows[0].chosen);
        CHECK(rows[2].dimmed);
        CHECK_EQ(ctl.sound_value(), std::string("Evolve 80"));
        ctl.mic_open();
        CHECK(ctl.mic_view().open && ctl.mic_view().bt && !ctl.mic_view().level_ok);
        CHECK(wait_for(4000, [&] { return ctl.mic_view().meter.ch[0].bar > 0; }));
        ctl.mic_close();
        ctl.set_sound_input("none");
        CHECK_EQ(ctl.sound_value(), std::string("No sound"));
        ctl.mic_open();
        CHECK(ctl.mic_view().no_sound && !ctl.mic_view().open);
        ctl.mic_close();
        ctl.set_sound_input("auto");
        CHECK_EQ(ctl.sound_value(), std::string("Camera microphone"));
    }
    rm_tree(dir);
}

} // namespace

void test_p2d()
{
    dsp();
    silence();
    level_percent();
    level_steps();
    level_keys();
    settings_keys();
    source_list();
    bluetooth();
    controller_page();
}
