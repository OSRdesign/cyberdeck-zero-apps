/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places (0.4.0): the place model (the P3 subset of the data model of launcher report 063 section C3) and the
 * text rules every place goes through: control characters out, names of 1 to 100 characters, a default name "Place n",
 * the cut a T114 would make (24 bytes). Pure, no LVGL, no engine.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

constexpr int kPlacesMax = 2000;          /* the engine's tested marker count; the store, the markers and the import stop here */
constexpr int kNameMaxChars = 100;        /* characters of a name */
constexpr std::size_t kNoteMaxBytes = 2000;
constexpr std::size_t kSymMaxBytes = 64;
constexpr std::size_t kT114NameBytes = 24; /* what a T114 keeps of a name (a note only: Atlas never cuts a stored name) */
constexpr double kSamePlaceM = 5.0;       /* the duplicate rule: the same name within this distance */

struct Place {
    std::uint32_t id = 0;                 /* local, for this run only (the file has none); 0 = not stored yet */
    std::string name;                     /* UTF-8, 1 to kNameMaxChars characters, no control characters */
    double lat = 0, lon = 0;              /* degrees, within +-90 and +-180 */
    bool has_ele = false;
    double ele = 0;                       /* metres */
    bool has_time = false;
    std::int64_t time = 0;                /* created, seconds since the Unix epoch (UTC) */
    std::string sym;                      /* the GPX <sym> text, kept as it is */
    std::string note;                     /* the GPX <desc> (or <cmt>) */
};

bool valid_lat(double v);
bool valid_lon(double v);

/* Well formed UTF-8 only: a stray byte, a cut sequence, an overlong form, a surrogate or a code point above U+10FFFF is dropped. */
std::string utf8_sanitize(const std::string &s);
/* Control characters (C0, DEL, C1, line and paragraph separators, bidirectional overrides) become a blank, runs of blanks one
 * blank, the ends are trimmed, at most max_chars characters (cut at a character). The text of a name. */
std::string clean_name(const std::string &s, int max_chars = kNameMaxChars);
/* The text of a note: control characters out except a line feed (a carriage return pair becomes one), the ends trimmed, at most
 * max_bytes bytes (cut at a character). */
std::string clean_note(const std::string &s, std::size_t max_bytes = kNoteMaxBytes);
/* The GPX symbol text: one line, at most kSymMaxBytes bytes. */
std::string clean_sym(const std::string &s);

/* The text cut at a character so that it fits max_bytes with "..." at its end (unchanged when it fits). Marker labels (32 bytes
 * with the 0) and long names on the map. */
std::string cut_dots(const std::string &s, std::size_t max_bytes);
/* The first characters of a name that fit kT114NameBytes, cut at a character. */
std::string t114_name(const std::string &name);
bool exceeds_t114(const std::string &name);

/* "Place 7": the next number after the highest stored "Place <n>" (exactly that form; n up to 9 digits), 1 for none. */
int next_default_number(const std::vector<Place> &places);
/* n of "Place <n>" (exactly that form, no leading zero, up to 9 digits), 0 for any other name. */
int default_name_number(const std::string &name);
std::string default_name(int n);

/* Lower case for ASCII only (names are compared "ignoring case" in that sense; other scripts compare as they are). */
std::string fold_case(const std::string &s);

} // namespace atlas
