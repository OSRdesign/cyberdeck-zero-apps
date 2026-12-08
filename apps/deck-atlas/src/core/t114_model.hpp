/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase B): what the T114 pages decide and say, as pure functions (unit tested; the pages in
 * src/ui/atlas_t114.cpp only draw them): the link card's words and tone for each state, the card's lines, the counts and the
 * groups of the send preview and of the receive preview exactly as navlink_plan.hpp counts them, the pick lines and button
 * labels, the results of a send, the backup file and its places. No LVGL, no Bluetooth, no file.
 */
#pragma once

#include "navlink_bt.hpp"
#include "navlink_client.hpp"
#include "navlink_plan.hpp"
#include "place.hpp"
#include "places_geo.hpp"
#include "places_text.hpp"
#include "t114_text.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace atlas {
namespace t114 {

enum class Tone { Normal, Ok, Warn, Bad, Muted };

/* ---- the link card ---- */
struct LinkWords {
    const char *label = "";
    const char *help = "";
    Tone tone = Tone::Normal;
};
LinkWords link_words(LinkState s);

/* What the card shows: the transport's state, except that a link that is up but has not answered HELLO yet is still Connecting. */
LinkState shown_state(LinkState bt, bool hello_ok);

std::string free_text(std::uint32_t bytes);             /* "3.4 KB" (1 KB = 1000 bytes), "1.2 MB", "850 B"; "" when HELLO did not say (0xFFFFFFFF) */
std::string wp_text(int count, int max_wp);             /* "8 of 128" */
std::string battery_text(int percent);                  /* "82 %"; "" when unknown (< 0) */

struct CardRow {
    std::string name, value;
    bool zero = false;                                  /* a zero count: drawn grey */
};
/* The connected card's lines: Firmware, Waypoints, Free space, and Battery only when percent >= 0 (the GPS session of the same device
 * gave it; the line is not shown otherwise). */
std::vector<CardRow> link_rows(const navlink::HelloResult &h, int battery_percent);

/* A counts card: a headline, the line under it, and the lines. */
struct Card {
    std::string head, sub;
    std::vector<CardRow> rows;
};
Card send_card(const navlink::SendPlan &p, int max_wp);
Card recv_card(const navlink::RecvPlan &p);

/* ---- the preview lists ---- */
struct Item {
    std::string label, value;
    Tone tone = Tone::Normal;
    int ref = -1;                                       /* receive: index into RecvPlan::items; send: into SendPlan::items */
    bool tick = false;                                  /* a row with a box */
    bool ticked = false;
};
struct Group {
    std::string title;
    std::vector<Item> items;
};
/* selection: the places as they were given to plan_send; distance: the text of a New row's value ("" none). */
std::vector<Group> send_groups(const navlink::SendPlan &p, const std::vector<Place> &selection, const std::function<std::string(const Place &)> &distance);
std::vector<Group> recv_groups(const navlink::RecvPlan &p);

std::string send_button(int n);                         /* "Send 12" */
std::string add_button(int n);                          /* "Add 5 to Places" */
std::string next_button(int n);                         /* "Next, 3" */
std::string pick_line(int picked, int total);           /* "3 picked of 47" */
std::string room_notice(const navlink::SendPlan &p);    /* "" when everything fits */
std::string old_send_notice(const std::string &fw);     /* the amber notice of firmware 0.10 (no time) */
std::string old_recv_notice(const std::string &fw);
std::string recv_room_notice(const navlink::RecvPlan &p);   /* "" when everything ticked fits Places */

/* ---- running ---- */
std::string count_of(std::size_t done, std::size_t total);   /* "7 of 12" */

struct Words {
    std::string title, text;
    bool again = false;                                 /* offer "Send again" (Close | Send again) */
};
/* The dialog a send ends with. there / noroom / skipped: the preview's counts (they are in the line of a finished send). */
Words send_outcome(const navlink::SendResult &r, int there, int noroom, int skipped, int max_wp, const std::string &fw);
Words read_failure(navlink::Outcome o, const std::string &fw);
std::string sent_text(int stored, int there, int noroom, int skipped);
std::string lost_text(int stored, int total);
std::string cancelled_text(int stored, int total);
std::string added_text(int added, int here, int nopos);
std::string waypoints_word(int n);                      /* "1 waypoint" / "8 waypoints" */
std::string backup_done_text(int count, const std::string &where_phrase, const std::string &file);

/* The words of a state that needs the user (a dimmed row was pressed): a notice (the help) or a dialog. */
struct StateAsk {
    bool dialog = false;
    std::string title, text;
    bool try_again = false;
};
StateAsk state_ask(LinkState s, const std::string &fw);

/* ---- back up ---- */
std::string backup_name(std::int64_t now);              /* "t114-2026-12-07.gpx" (UTC) */
std::string backup_note(int count);                     /* the page's note */
/* Every waypoint with a usable position as a Place (name, position, elevation, symbol text, time when the device keeps one). */
std::vector<Place> backup_places(const std::vector<navlink::Waypoint> &dev, bool device_has_time, int *left_out);

/* ---- keys and focus ---- */
/* The next stop of a ring of n stops (list and buttons): forward or back, wrapping; stops that are off are skipped. */
int ring_step(int cur, int n, bool forward, const std::vector<bool> &off);

} // namespace t114
} // namespace atlas
