/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.1.2: the sound input chooser (see sound_input.hpp).
 */
#include "sound_input.hpp"

#include <cerrno>

namespace vhs {

std::string sound_descriptor(const CardInfo &c)
{
    const bool no_id = !usb_id_is_useful(c.usb_id);
    return c.name + "|" + c.usb_by_id + "|" + (no_id ? std::string() : c.usb_id);
}

std::string level_key(const CardInfo &c)
{
    std::string k = sound_descriptor(c);
    if (c.usb_by_id.empty() && !usb_id_is_useful(c.usb_id)) {
        if (c.id.empty() && c.name.empty()) return std::string();
        k += "#" + c.id;
    }
    return k;
}

CardDescriptor parse_sound_descriptor(const std::string &text)
{
    CardDescriptor d;
    const std::size_t a = text.find('|');
    if (a == std::string::npos) {
        d.name = text;
        return d;
    }
    const std::size_t b = text.find('|', a + 1);
    d.name = text.substr(0, a);
    d.usb_by_id = text.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
    if (b != std::string::npos) d.usb_id = text.substr(b + 1);
    return d;
}

namespace {

std::string kind_of(const CardInfo &c)
{
    return c.usb_id.empty() && c.usb_port.empty() && c.usb_by_id.empty() ? "Built-in" : "USB";
}

} // namespace

std::string net_mic_label(const NetMic &m)
{
    return (m.name.empty() ? std::string("Camera") : m.name) + " microphone";
}

std::string net_mic_trail(const NetMic &m)
{
    const int r = m.rate > 0 ? m.rate : 16000;
    return r % 1000 == 0 ? std::to_string(r / 1000) + " kHz" : std::to_string(r / 1000) + "." + std::to_string(r % 1000 / 100) + " kHz";
}

SoundPlan plan_sound_input(AlsaApi &api, const std::string &setting, const MicCard &cam_mic, const std::vector<BtInput> *bt,
                           const NetMic *net)
{
    SoundPlan p;
    if (setting == "none") {
        p.chose_none = true;
        return p;
    }
    if (!bt_mac_of_id(setting).empty()) { /* a Bluetooth headset (never by index: by its address) */
        const std::string mac = bt_mac_of_id(setting);
        if (bt)
            for (const BtInput &b : *bt)
                if (b.mac == mac) {
                    p.source = SoundSource::Bluetooth;
                    p.chose_card = true;
                    p.bt = b;
                    p.name = p.label = b.label;
                    return p;
                }
        p.note = "Sound input " + mac + " is not here: using Default.";
    }
    const std::vector<CaptureCard> cards = list_capture_cards(api, false);
    if (!setting.empty() && bt_mac_of_id(setting).empty()) {
        std::vector<CardInfo> infos;
        for (const CaptureCard &c : cards) infos.push_back(c.info);
        const CardSelection sel = select_card(infos, parse_sound_descriptor(setting));
        if (sel.found()) {
            p.source = SoundSource::Card;
            p.chose_card = true;
            p.card = cards[static_cast<std::size_t>(sel.pos)].info;
            p.label = cards[static_cast<std::size_t>(sel.pos)].label;
            p.name = p.label;
            return p;
        }
        p.note = "Sound input " + parse_sound_descriptor(setting).name + " is not here: using Default.";
    }
    p.automatic = true;
    if (net && net->found) { /* 0.9.0: the network camera's own microphone */
        p.source = SoundSource::Network;
        p.net = *net;
        p.label = net_mic_label(*net);
        p.name = p.label;
        return p;
    }
    if (cam_mic.found) {
        p.source = SoundSource::CameraMic;
        p.card = cam_mic.card;
        p.label = "camera microphone";
        for (const CaptureCard &c : cards)
            if (c.info.id == cam_mic.card.id) p.label = c.label;
        p.name = p.label;
        return p;
    }
    if (!cards.empty()) {
        p.source = SoundSource::Card;
        p.card = cards.front().info;
        p.label = cards.front().label;
        p.name = p.label;
    }
    return p;
}

std::vector<SoundRow> sound_rows(AlsaApi &api, const std::string &setting, const MicCard &cam_mic)
{
    std::vector<SoundRow> out;
    const std::vector<CaptureCard> cards = list_capture_cards(api, false);
    std::vector<CardInfo> infos;
    for (const CaptureCard &c : cards) infos.push_back(c.info);
    int chosen = -1;
    if (!setting.empty() && setting != "none") chosen = select_card(infos, parse_sound_descriptor(setting)).pos;
    const SoundPlan now = plan_sound_input(api, "", cam_mic);
    SoundRow a;
    a.id = "auto";
    a.label = "Automatic";
    a.value = now.source == SoundSource::CameraMic ? "Camera microphone"
              : now.source == SoundSource::Card   ? now.label
                                                  : "No sound card";
    a.chosen = setting.empty() || (setting != "none" && chosen < 0); /* a card that is gone: Automatic is in force */
    out.push_back(a);
    for (std::size_t i = 0; i < cards.size(); ++i) {
        SoundRow r;
        r.id = sound_descriptor(cards[i].info);
        r.label = cards[i].label;
        r.value = kind_of(cards[i].info);
        r.chosen = static_cast<int>(i) == chosen;
        out.push_back(r);
    }
    SoundRow n;
    n.id = "none";
    n.label = "No sound";
    n.chosen = setting == "none";
    out.push_back(n);
    return out;
}

std::string bt_choice_detail(const BtInput &b)
{
    /* the hyphen: the font has no middle dot (decisions 2026-11-17). A paired headset that is off says the canvas's line (Cassette's own
     * reason for a paired row is the longer "Not connected: connect it in Settings > Bluetooth", which the canvas does not draw) */
    return b.usable ? "Bluetooth headset - speech quality" : "The headset microphone is off";
}

std::string bt_choice_trail(const BtInput &b)
{
    return b.usable ? std::to_string((b.rate ? b.rate : kBtRateWide) / 1000) + " kHz" : std::string();
}

std::vector<SoundChoice> sound_choices(AlsaApi &api, const std::string &setting, const MicCard &cam_mic, const std::vector<BtInput> &bt,
                                       const NetMic *net)
{
    std::vector<SoundChoice> out;
    const std::vector<CaptureCard> cards = list_capture_cards(api, false);
    std::vector<CardInfo> infos;
    for (const CaptureCard &c : cards) infos.push_back(c.info);
    int chosen = -1;
    const bool is_bt = !bt_mac_of_id(setting).empty();
    if (!setting.empty() && setting != "none" && !is_bt) chosen = select_card(infos, parse_sound_descriptor(setting)).pos;
    bool bt_chosen = false;
    for (const BtInput &b : bt) bt_chosen = bt_chosen || (is_bt && b.id == setting);
    const bool gone = !setting.empty() && setting != "none" && chosen < 0 && !bt_chosen; /* the default is in force */
    const bool deflt = setting.empty() || gone;
    const bool net_mic = net && net->found; /* 0.9.0: the network camera's microphone takes the camera card's place */
    int cam_pos = -1; /* the camera's own card in the list */
    if (cam_mic.found && !net_mic)
        for (std::size_t i = 0; i < cards.size(); ++i)
            if (cards[i].info.id == cam_mic.card.id) cam_pos = static_cast<int>(i);
    bool default_given = false;
    if (net_mic) {
        SoundChoice c;
        c.id = "auto";
        c.label = net_mic_label(*net);
        /* 066 V8 (owner's mockup, screen 8): the source after the rate; 0.9.1: "16 kHz - link" on the camera's own network (orchestrator ruling: the
         * short word fits every size class, 320x480 included) */
        c.trail = net_mic_trail(*net) + (net->camera_network ? " - link" : " - Wi-Fi");
        c.network = true;
        c.is_default = true;
        c.chosen = deflt;
        default_given = true;
        out.push_back(c);
    } else if (cam_mic.found) {
        SoundChoice c;
        c.id = "auto";
        c.label = "Camera microphone";
        c.is_default = true;
        c.chosen = deflt || (cam_pos >= 0 && chosen == cam_pos);
        default_given = true;
        out.push_back(c);
    }
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (static_cast<int>(i) == cam_pos) continue;
        SoundChoice c;
        c.label = cards[i].label;
        if (!default_given) { /* no camera microphone: the first capture card is the Default */
            c.id = "auto";
            c.is_default = true;
            c.chosen = deflt || chosen == static_cast<int>(i);
            default_given = true;
        } else {
            c.id = sound_descriptor(cards[i].info);
            c.chosen = chosen == static_cast<int>(i);
        }
        out.push_back(c);
    }
    for (const BtInput &b : bt) {
        SoundChoice c;
        c.id = b.id;
        c.label = b.label;
        c.detail = bt_choice_detail(b);
        c.trail = bt_choice_trail(b);
        c.dimmed = !b.usable;
        c.chosen = is_bt && b.id == setting;
        out.push_back(c);
    }
    SoundChoice n;
    n.id = "none";
    n.label = "No sound";
    n.chosen = setting == "none";
    out.push_back(n);
    return out;
}

OpenResult open_sound(AlsaApi &api, const SoundPlan &plan)
{
    OpenResult r;
    if (plan.source == SoundSource::None || plan.source == SoundSource::Bluetooth || plan.source == SoundSource::Network) {
        r.status = OpenStatus::Failed;
        r.message = "No sound input";
        return r;
    }
    OpenOptions oo;
    oo.want_bits = 16; /* the recorder takes 16-bit sound */
    CaptureOffer hint;
    hint.min_channels = 1;
    hint.max_channels = 2;
    if (plan.source == SoundSource::CameraMic) {
        oo.allow_server = false; /* as 0.1.1: busy means video only */
        return open_capture(api, plan.card, oo);
    }
    oo.allow_server = true; /* a card a sound server holds is reached through the server's default device */
    oo.server_hint = &hint;
    r = open_capture(api, plan.card, oo);
    if (r.ok() || (r.status != OpenStatus::Unsupported && r.status != OpenStatus::Failed)) return r;
    /* hw: refused what it lists (or lists nothing usable): plughw: converts (ALSA's plug plugin), 48 kHz stereo */
    OpenResult p;
    HwRequest req;
    req.rate = 48000;
    req.channels = 2;
    req.format = SampleFormat::S16_LE;
    req.period_frames = oo.period_frames;
    req.buffer_frames = ((req.rate * oo.min_buffer_ms / 1000 + oo.period_frames - 1) / oo.period_frames) * oo.period_frames;
    p.device = "plughw:CARD=" + plan.card.id + ",DEV=0";
    const int err = api.open_capture(p.device, req, p.pcm, p.hw);
    if (err != 0) return r; /* the first failure's message is the better one */
    p.status = OpenStatus::Ok;
    p.format.rate = p.hw.rate ? p.hw.rate : req.rate;
    p.format.channels = static_cast<uint16_t>(p.hw.channels ? p.hw.channels : req.channels);
    p.format.bits = 16;
    p.message = "Converted by ALSA (plughw)";
    return p;
}

std::string sound_failure_text(const SoundPlan &plan, const OpenResult &r)
{
    std::string why = r.status == OpenStatus::Busy ? "the card is in use by another program" : r.message;
    if (why.empty()) why = "it cannot be opened";
    if (!why.empty() && why.back() == '.') why.pop_back();
    return "Sound input " + (plan.label.empty() ? plan.card.name : plan.label) + " failed: " + why + ".";
}

} // namespace vhs
