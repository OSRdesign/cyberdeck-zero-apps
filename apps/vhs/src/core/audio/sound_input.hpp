/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.1.2: the sound input chooser (plan 062 "Cassette-style sound input chooser", pulled forward from P2). The list is
 * Automatic, every ALSA capture card (USB, HDA, built-in: the cards Cassette lists), then "No sound". A choice is stored as
 * Cassette's card descriptor "name|usb by-id|vid:pid" (never the card's index), "" for Automatic and "none" for No sound.
 *
 *   Automatic   the camera's own microphone when it has one (matched by USB ancestry, hw: only, as 0.1.1), else the first
 *               ALSA capture card, else no sound
 *   a card      opened hw: first (Cassette's policy: its own rate, mono or stereo, S16 or a 24 / 32-bit format cut to 16 bits);
 *               a card that refuses what it lists is opened as plughw: at 48 kHz stereo (ALSA converts); a card a sound server
 *               holds is opened through the server's "default" device
 *   No sound    nothing is opened
 * A stored card that is not there falls back to Automatic and the plan says so. LVGL-free.
 */
#pragma once

#include "alsa/alsa_api.hpp"
#include "alsa/card.hpp"
#include "alsa/open_policy.hpp"
#include "mic_match.hpp"
#include "play/pulse/bt_input.hpp"

#include <string>
#include <vector>

namespace vhs {

/* Cassette's descriptor text of a card: name|by-id|vid:pid (0000:0000 left out). */
std::string sound_descriptor(const CardInfo &c);
CardDescriptor parse_sound_descriptor(const std::string &text);
/* The key under which a card's Input level is saved (Settings mic_levels): the descriptor, and when the card has neither a by-id path
 * nor a useful vid:pid (the C270's microphone has not even a name) its ALSA card id as well ("name||#id"), so that cards without an
 * identity never share one level. Empty when the card has nothing to tell it by: its level is then neither saved nor restored. */
std::string level_key(const CardInfo &c);

struct SoundRow {
    std::string id;     /* "auto", "none" or the descriptor */
    std::string label;  /* "Automatic", "HDA Intel PCH", "No sound" */
    std::string value;  /* Automatic: what it uses now; a card: "Built-in" or "USB" */
    bool chosen = false;
};

/* 0.9.0 (066 V5): SoundSource::Network, the microphone of the network camera in use (its own /av while recording; a
 * connection of its own on the Microphone page). It takes the place of the camera's own card: the Default when the camera in
 * use is a network camera that has a microphone (/info's audio). A USB camera with a network camera's microphone (a
 * wireless microphone) is later (N16). */
enum class SoundSource { None, CameraMic, Card, Bluetooth, Network };

/* The network camera in use as a sound input (found = it is a network camera with a microphone). */
struct NetMic {
    bool found = false;
    std::string name;  /* the camera's name in the chooser ("Garden cam") */
    std::string path;  /* its "net:<host>:<port>" (the router's camera) */
    int rate = 16000;  /* /info's audio rate */
    bool camera_network = false; /* 0.9.1: it runs its own network (/info active_mode "ap"): the trail says "camera network" */
};
/* The chooser row's name and grey rate: "Garden cam microphone", "16 kHz". */
std::string net_mic_label(const NetMic &m);
std::string net_mic_trail(const NetMic &m);

struct SoundPlan {
    SoundSource source = SoundSource::None;
    bool chose_none = false;   /* the stored choice is "No sound" */
    bool chose_card = false;   /* the stored choice is a card that is present (a failure must be shown, never hidden) */
    bool automatic = false;    /* no stored choice (or one that is gone) */
    CardInfo card;             /* CameraMic, Card */
    std::string label;         /* the card's distinct label, for the log and the toasts */
    std::string note;          /* "Sound input X is not here: using Default." */
    BtInput bt;                /* Bluetooth: the headset (its source and call rate; usable false: its microphone is off) */
    std::string name;          /* the input's name for the toasts: the card's label, the headset's alias */
    NetMic net;                /* Network: the camera */
};

/* The card the setting names, with Default as the fallback. cam_mic: the camera's own card (found = false when it has none). `bt`:
 * the Bluetooth microphones the sound server lists now plus the paired ones that are off (a "bt:AA:BB:.." setting finds its headset
 * there; absent: Default and the note). 0.9.0: `net` (may be null): the network camera in use; found, it is the Default
 * (SoundSource::Network, named "<camera> microphone") in place of cam_mic. */
SoundPlan plan_sound_input(AlsaApi &api, const std::string &setting, const MicCard &cam_mic, const std::vector<BtInput> *bt = nullptr,
                           const NetMic *net = nullptr);

/* 0.4.0 (P2d): one row of the Sound input chooser, in the order of the canvas: "Camera microphone" first (the Default; absent when the
 * camera has no microphone, then the first capture card is the Default), the other capture cards, the Bluetooth headsets, "No
 * sound". id: "auto" (the Default), a card's descriptor, "bt:AA:BB:CC:DD:EE:FF", "none". */
struct SoundChoice {
    std::string id;
    std::string label;
    std::string detail;     /* a grey line under the name ("Bluetooth headset - speech quality", "The headset microphone is off") */
    std::string trail;      /* the grey word at the right ("16 kHz"; a network camera's "16 kHz - Wi-Fi", "16 kHz - camera network") */
    bool chosen = false, is_default = false, dimmed = false;
    bool network = false;   /* 0.9.0 (066 V8): a network camera's microphone (the page's note says how its sound comes) */
};
/* 0.9.0: `net` (may be null) found: its row is the first, the Default ("Garden cam microphone", trail "16 kHz - Wi-Fi"), in place of the
 * camera's own card. */
std::vector<SoundChoice> sound_choices(AlsaApi &api, const std::string &setting, const MicCard &cam_mic, const std::vector<BtInput> &bt,
                                       const NetMic *net = nullptr);
/* The detail line of a Bluetooth row; the trailing rate ("16 kHz", "8 kHz"). */
std::string bt_choice_detail(const BtInput &b);
std::string bt_choice_trail(const BtInput &b);

/* The rows of the chooser; `setting` marks the chosen one. */
std::vector<SoundRow> sound_rows(AlsaApi &api, const std::string &setting, const MicCard &cam_mic);

/* Opens the plan's input for recording (16-bit samples at the card's rate; the status says why not). None (and Bluetooth,
 * Network: not ALSA): status Failed with an empty device. */
OpenResult open_sound(AlsaApi &api, const SoundPlan &plan);

/* "Sound input X failed: <reason>." text for a toast. */
std::string sound_failure_text(const SoundPlan &plan, const OpenResult &r);

} // namespace vhs
