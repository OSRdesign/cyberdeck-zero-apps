/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2d): the Controller's part of the Sound input chooser and the Microphone page (see controller.hpp). The microphone
 * page opens the chosen input while it shows (an ALSA card through AudioCapture, a Bluetooth headset through the sound server's
 * stream), runs the sound through Cassette's processing chain (gain, low cut, limiter, mute) into a sink that discards it, and
 * lets the page read the meter. Recording uses the same chain in front of the recorder (controller.cpp start_recording).
 */
#include "app/controller.hpp"
#include "app/controller_rec.hpp"

#include "launcher/launcher_facts.hpp"
#include "live/clock.hpp"
#include "play/pulse/fake_pulse.hpp"
#include "play/pulse/pulse_probe.hpp"

#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>

namespace vhs {

namespace {

/* "Evolve 80,Beats Fit Pro:off" -> name, address, connected */
struct FakeBtDev {
    std::string name, mac;
    bool on = true;
};

std::vector<FakeBtDev> fake_bt_devs(const std::string &spec)
{
    std::vector<FakeBtDev> out;
    std::size_t i = 0;
    while (i <= spec.size()) {
        std::size_t j = spec.find(',', i);
        if (j == std::string::npos) j = spec.size();
        std::string w = spec.substr(i, j - i);
        i = j + 1;
        if (w.empty()) continue;
        FakeBtDev d;
        const std::size_t c = w.rfind(':');
        if (c != std::string::npos && w.substr(c + 1) == "off") {
            d.on = false;
            w = w.substr(0, c);
        }
        d.name = w;
        char mac[32];
        std::snprintf(mac, sizeof mac, "70:BF:92:53:6B:%02X", static_cast<unsigned>(0x8B + out.size()));
        d.mac = mac;
        out.push_back(d);
    }
    return out;
}

class FakeBtFacts : public FactsIo {
public:
    explicit FakeBtFacts(const std::string &spec)
    {
        std::string dev;
        for (const FakeBtDev &d : fake_bt_devs(spec)) {
            std::string m = d.mac;
            for (char &c : m)
                if (c == ':') c = '_';
            dev += (dev.empty() ? "" : ";") + m + ":headset:" + (d.on ? "1:hfp" : "0");
        }
        status_ = "v=1\npid=" + std::to_string(static_cast<long>(getpid())) + "\nvolume=50\nmute=0\nbt_audio_dev=" + dev + "\n";
        board_ = "v=1\npid=" + std::to_string(static_cast<long>(getpid())) + "\nbt_audio=pipewire\nbt_hfp=1\n";
    }
    bool stat(const std::string &path, std::string &stamp) override
    {
        if (path.find("status.state") == std::string::npos && path.find("board.state") == std::string::npos) return false;
        stamp = "1";
        return true;
    }
    bool read(const std::string &path, std::string &text, size_t) override
    {
        if (path.find("status.state") != std::string::npos) text = status_;
        else if (path.find("board.state") != std::string::npos) text = board_;
        else return false;
        return true;
    }
    bool pid_alive(long) override { return true; }

private:
    std::string status_, board_;
};

} // namespace

std::unique_ptr<FactsIo> make_fake_bt_facts(const std::string &spec)
{
    return std::make_unique<FakeBtFacts>(spec);
}

PulseApi *Controller::pulse_api()
{
    if (pulse_) return pulse_.get();
    if (cfg_.pulse) {
        pulse_ = cfg_.pulse;
    } else if (cfg_.fake) {
        if (cfg_.fake_bt.empty()) return nullptr; /* the other scenes have no sound server */
        auto fp = std::make_shared<FakePulse>();
        fp->server.server_name = "PulseAudio (on PipeWire 1.4.2)";
        fp->server.on_pipewire = true;
        std::uint32_t card = 70;
        for (const FakeBtDev &d : fake_bt_devs(cfg_.fake_bt)) {
            bt_names_[d.mac] = d.name;
            if (!d.on) continue;
            PulseDevice src = fake_bt_source(d.mac, 16000, card);
            src.description = d.name;
            PulseDevice snk = fake_bt_sink(d.mac, card);
            snk.description = d.name;
            fp->sources.push_back(src);
            fp->sinks.push_back(snk);
            fp->cards.push_back(fake_bt_card(d.mac, card, true, "headset-head-unit"));
            ++card;
        }
        pulse_ = fp;
        bt_feeder_ = std::make_unique<BtFeeder>(fp);
    } else {
        pulse_ = std::shared_ptr<PulseApi>(make_real_pulse().release()); /* libpulse is mapped at the first connect */
    }
    return pulse_.get();
}

std::vector<BtInput> Controller::bt_scan()
{
    std::vector<BtInput> out;
    LauncherStatusReader &rd = status_reader();
    rd.poll(static_cast<std::uint64_t>(mono_ms()));
    const LauncherFacts &facts = rd.status().facts;
    if (facts.stack_none()) return out; /* the launcher says no sound stack carries Bluetooth audio here */
    PulseApi *pa = pulse_api();
    if (pa) {
        if (!pa->connected() && pa->connect("vhs", 1500) != 0) {
            std::fprintf(stderr, "[vhs] bluetooth: the sound server is not available (%s)\n", pa->last_error().c_str());
        } else {
            std::vector<PulseDevice> src, snk;
            std::vector<PulseCard> cards;
            PulseServerInfo info;
            pa->list_sources(src);
            pa->list_sinks(snk);
            pa->list_cards(cards);
            pa->server_info(info);
            out = bt_inputs(pulse_probe(src, snk, cards, &info));
            bt_facts_apply_inputs(out, facts);
            for (const BtInput &b : out) bt_names_[b.mac] = b.label;
        }
    }
    if (facts.have_status) {
        const std::vector<BtInput> off = bt_paired_inputs(out, facts, bt_names_);
        out.insert(out.end(), off.begin(), off.end());
    }
    std::fprintf(stderr, "[vhs] bluetooth: %zu microphone(s) listed\n", out.size());
    return out;
}

void Controller::bt_refresh()
{
    bt_list_ = bt_scan();
}

std::vector<SoundChoice> Controller::sound_choices() const
{
    const CaptureStatus cam = pipe_->camera();
    const NetMic nm = net_mic_of(cam);
    return vhs::sound_choices(*alsa_, store_.get().sound_input, camera_mic_card(cam), bt_list_, &nm);
}

std::string Controller::sound_value() const
{
    std::string first;
    for (const SoundChoice &c : sound_choices()) {
        if (first.empty()) first = c.label;
        if (c.chosen) return c.label;
    }
    return first.empty() ? std::string("No sound") : first;
}

void Controller::set_sound_input(const std::string &id)
{
    Settings s = store_.get();
    s.sound_input = id == "auto" ? std::string() : id;
    settings_apply(s);
}

void Controller::apply_mic_settings(ProcessingSink &p, SoundLevel &lv, const Settings &s) const
{
    p.set_soft_gain_db(s.mic_gain_db);
    p.set_highpass(s.mic_low_cut);
    p.set_limiter(s.mic_limiter);
    p.set_mute(s.mic_mute);
    lv.set_muted(s.mic_mute);
}

bool Controller::mic_changed() const
{
    const Settings &s = store_.get();
    return s.mic_gain_db != 0 || s.mic_mute || s.mic_low_cut || s.mic_limiter || !s.mic_levels.empty();
}

void Controller::mic_open()
{
    mic_close();
    if (rec_) return;
    auto m = std::make_unique<MicProbe>();
    const Settings st = store_.get();
    if (!bt_mac_of_id(st.sound_input).empty()) bt_list_ = bt_scan();
    const CaptureStatus cam = pipe_->camera();
    const NetMic nm = net_mic_of(cam);
    m->plan = plan_sound_input(*alsa_, st.sound_input, camera_mic_card(cam), &bt_list_, &nm);
    const SoundPlan &plan = m->plan;
    m->none = plan.chose_none || plan.source == SoundSource::None;
    AudioFormat af;
    af.bits = 16;
    OpenResult oa;
    BtOpenResult ob;
    if (plan.source == SoundSource::Network) {
        /* 0.9.0 (066 V5): the camera is released while Settings shows: the page asks it for its sound alone (/av?video=0) */
        m->net_cam = net_camera_of(cam);
        if (!m->net_cam) {
            m->problem = true;
            notices_.push(Notice{kNoticeMicFailed, false});
        } else {
            net::NetCamConfig cc = m->net_cam->link_config();
            m->link = std::make_unique<net::NetMicLink>(net::mic_link_config(cc));
            net::wipe(cc.token);
            af.rate = static_cast<std::uint32_t>(plan.net.rate);
            af.channels = 1;
        }
    } else if (plan.source == SoundSource::Bluetooth) {
        PulseApi *pa = pulse_api();
        if (pa && plan.bt.usable) ob = open_bt_input(*pa, plan.bt);
        else ob.why = plan.bt.usable ? "the sound server is not running" : plan.bt.reason;
        if (!ob.ok) {
            m->problem = true;
            std::string why = ob.why;
            if (!why.empty() && why.back() == '.') why.pop_back();
            notices_.push(Notice{"Sound input " + plan.name + " failed: " + (why.empty() ? std::string("it cannot be opened") : why) + ".", false});
        } else {
            af.rate = ob.rate;
            af.channels = static_cast<std::uint16_t>(ob.channels);
        }
    } else if (plan.source == SoundSource::Card || plan.source == SoundSource::CameraMic) {
        m->desc = level_key(plan.card);
        m->lvl = std::make_unique<MicLevel>(*alsa_, mixer_device(plan.card));
        if (m->lvl->discover()) {
            if (const Settings::MicLevel *ml = m->desc.empty() ? nullptr : st.level_of(m->desc)) m->lvl->set_percent(ml->percent); /* the user's level again */
            m->pct = m->lvl->percent();
        }
        oa = open_sound(*alsa_, plan);
        if (!oa.ok() || oa.format.bits != 16) {
            m->problem = true;
            const bool camera_mic = plan.source == SoundSource::CameraMic;
            notices_.push(Notice{oa.ok() ? std::string(camera_mic ? kNoticeMicFailed : kNoticeInputFailed)
                                         : (oa.status == OpenStatus::Busy ? std::string(camera_mic ? kNoticeMicBusy : kNoticeInputBusy)
                                                                          : sound_failure_text(plan, oa)),
                                  false});
        } else {
            af.rate = oa.format.rate;
            af.channels = oa.format.channels;
        }
    }
    if (!m->problem && !m->none && af.rate > 0) {
        m->level.reset(static_cast<int>(af.rate), af.channels);
        m->proc = std::make_unique<ProcessingSink>(af, &m->sink);
        apply_mic_settings(*m->proc, m->level, st);
        MicProbe *p = m.get();
        CaptureOptions co;
        co.on_period = [p](const void *f, size_t n, const AudioFormat &) { p->level.feed(static_cast<const std::int16_t *>(f), n); };
        bool ok = false;
        if (m->link) {
            m->net = std::make_unique<NetAudioCapture>(m->link->queue(), *m->proc, co, static_cast<int>(af.rate), m->link.get());
            ok = m->net->start() && m->link->start();
        } else if (ob.ok) {
            m->bt = std::make_unique<BtInputCapture>(std::move(ob.cap), *m->proc, co);
            ok = m->bt->start();
        } else {
            m->audio = std::make_unique<AudioCapture>(std::move(oa), *m->proc, co);
            ok = m->audio->start();
        }
        if (!ok) m->problem = true;
    }
    std::fprintf(stderr, "[vhs] microphone page: %s%s\n", m->none ? "no sound input" : (m->problem ? "the input did not open" : "the input is open"),
                 m->lvl && m->lvl->has() ? (", level " + std::to_string(m->pct) + " %").c_str() : "");
    mic_ = std::move(m);
}

void Controller::mic_close()
{
    if (!mic_) return;
    if (mic_->audio) mic_->audio->stop();
    if (mic_->bt) mic_->bt->stop();
    if (mic_->net) mic_->net->stop();
    if (mic_->link) {
        const bool was_up = mic_->link->connections() > 0;
        mic_->link->stop();
        if (was_up && mic_->net_cam) mic_->net_cam->note_own_close(); /* the camera's next STREAMON may meet "busy" a moment */
    }
    mic_.reset();
}

MicView Controller::mic_view()
{
    MicView v;
    const Settings &s = store_.get();
    v.gain_db = s.mic_gain_db;
    v.mute = s.mic_mute;
    v.low_cut = s.mic_low_cut;
    v.limiter = s.mic_limiter;
    if (!mic_) return v;
    v.open = !mic_->problem && !mic_->none && mic_->proc != nullptr;
    v.problem = mic_->problem;
    v.no_sound = mic_->none;
    v.input = mic_->plan.name;
    v.bt = mic_->plan.source == SoundSource::Bluetooth;
    v.network = mic_->plan.source == SoundSource::Network;
    if (mic_->link) {
        const net::NetMicState ls = mic_->link->state();
        v.waiting = ls != net::NetMicState::Streaming && ls != net::NetMicState::Refused;
        if (ls == net::NetMicState::Refused && !mic_->problem) { /* the camera no longer takes VHS's token */
            mic_->problem = true;
            /* 066 V8: the owner's words for a refusal, as the capture page's ("Garden cam refused VHS. Pair it again.") */
            const std::string cam_name = mic_->plan.net.name.empty() ? std::string("The camera") : mic_->plan.net.name;
            notices_.push(Notice{cam_name + " refused VHS. Pair it again.", false});
        }
        v.open = !mic_->problem && mic_->proc != nullptr;
        v.problem = mic_->problem;
    }
    v.level_ok = mic_->lvl && mic_->lvl->has() && mic_->pct >= 0;
    v.level = mic_->pct;
    if (mic_->proc) v.meter = mic_->proc->levels();
    return v;
}

void Controller::mic_set_level(int percent)
{
    if (!mic_ || !mic_->lvl || !mic_->lvl->has() || mic_->desc.empty()) return;
    int applied = -1;
    if (mic_->lvl->set_percent(percent, &applied) != 0 || applied < 0) return;
    mic_->pct = applied;
    Settings s = store_.get();
    s.set_level(mic_->desc, applied); /* saved only for a card whose level the user changed */
    settings_apply(s);
}

void Controller::mic_step_level(int dir)
{
    if (!mic_ || !mic_->lvl || !mic_->lvl->has() || mic_->desc.empty()) return;
    int applied = -1;
    if (mic_->lvl->step_level(dir, &applied) != 0 || applied < 0) return;
    if (applied == mic_->pct) return;
    mic_->pct = applied;
    Settings s = store_.get();
    s.set_level(mic_->desc, applied);
    settings_apply(s);
}

void Controller::mic_set_gain(int db)
{
    Settings s = store_.get();
    s.mic_gain_db = std::max(0, std::min(24, db));
    if (mic_ && mic_->proc) mic_->proc->set_soft_gain_db(s.mic_gain_db);
    if (rec_ && rec_->proc) rec_->proc->set_soft_gain_db(s.mic_gain_db);
    settings_apply(s);
}

void Controller::mic_set_mute(bool on)
{
    Settings s = store_.get();
    s.mic_mute = on;
    if (mic_ && mic_->proc) {
        mic_->proc->set_mute(on);
        mic_->level.set_muted(on);
    }
    if (rec_ && rec_->proc) {
        rec_->proc->set_mute(on);
        rec_->level.set_muted(on);
    }
    settings_apply(s);
}

void Controller::mic_set_low_cut(bool on)
{
    Settings s = store_.get();
    s.mic_low_cut = on;
    if (mic_ && mic_->proc) mic_->proc->set_highpass(on);
    if (rec_ && rec_->proc) rec_->proc->set_highpass(on);
    settings_apply(s);
}

void Controller::mic_set_limiter(bool on)
{
    Settings s = store_.get();
    s.mic_limiter = on;
    if (mic_ && mic_->proc) mic_->proc->set_limiter(on);
    if (rec_ && rec_->proc) rec_->proc->set_limiter(on);
    settings_apply(s);
}

bool Controller::rec_meter(MeterSnapshot &m, bool &muted) const
{
    if (!rec_ || !rec_->proc || rec_->audio_ended) return false;
    m = rec_->proc->levels();
    muted = rec_->proc->mute();
    return true;
}

void Controller::rec_mute_toggle()
{
    if (!rec_ || !rec_->proc) return;
    mic_set_mute(!rec_->proc->mute());
}

} // namespace vhs
