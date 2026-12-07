/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Places: the place text rules and the GPX reader and writer: the sample file (made-up places), a golden file
 * written byte for byte, a round trip with CJK, entities and CDATA, GPX 1.0, namespaces, everything unknown dropped, broken
 * XML (every truncation of the sample, mismatched tags, no root, binary), hostile XML (entity bombs, deep nesting, huge names,
 * a hundred thousand waypoints, a file over the limit) and a deterministic mutation run (the sanitizers find anything unsafe).
 */
#include "check.hpp"
#include "place.hpp"
#include "places_geo.hpp"
#include "places_gpx.hpp"

#include <cmath>
#include <cstdint>

using namespace atlas;

namespace {

std::string sample() { return test_read_file(test_app_dir() + "/tests/fixtures/places/sample.gpx"); }

Place P(const char *name, double lat, double lon)
{
    Place p;
    p.name = name;
    p.lat = lat;
    p.lon = lon;
    return p;
}

std::string wrap(const std::string &inner) { return "<?xml version=\"1.0\"?><gpx version=\"1.1\">" + inner + "</gpx>"; }

std::uint32_t g_seed = 12345;
std::uint32_t rnd()
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 17;
    g_seed ^= g_seed << 5;
    return g_seed;
}

void text_rules()
{
    CHECK_EQ(clean_name("  Cafe  "), "Cafe");
    CHECK_EQ(clean_name("A\tB\nC\r\nD"), "A B C D");
    CHECK_EQ(clean_name("a  \t  b"), "a b");
    CHECK_EQ(clean_name(std::string("x\x01y\x7Fz")), "xyz");                   /* C0 and DEL out */
    CHECK_EQ(clean_name("a\xC2\x85" "b"), "a b");                              /* NEL is a blank */
    CHECK_EQ(clean_name("a\xC2\x9F" "b"), "ab");                               /* C1 out */
    CHECK_EQ(clean_name("a\xE2\x80\xAE" "b"), "ab");                           /* right-to-left override out */
    CHECK_EQ(clean_name("a\xE2\x80\xA8" "b"), "ab");                           /* line separator out */
    CHECK_EQ(clean_name("a\xEF\xBB\xBF" "b"), "ab");                           /* byte order mark out */
    CHECK_EQ(clean_name(std::string("ok\xFF\xFE" "ok")), "okok");              /* invalid UTF-8 dropped */
    CHECK_EQ(clean_name("a\xC3"), "a");                                        /* a cut sequence */
    CHECK_EQ(clean_name("\xC0\xAF"), "");                                      /* overlong */
    CHECK_EQ(clean_name("\xED\xA0\x80"), "");                                  /* a surrogate */
    CHECK_EQ(clean_name("\xF4\x90\x80\x80"), "");                              /* above U+10FFFF */
    CHECK_EQ(clean_name("   "), "");
    CHECK_EQ(clean_name(""), "");
    std::string cjk;
    for (int i = 0; i < 150; ++i) cjk += "\xE5\x92\x96";                       /* 150 CJK characters */
    const std::string cut = clean_name(cjk);
    CHECK_EQ(static_cast<int>(cut.size()), 300);                               /* 100 characters, 3 bytes each */
    CHECK_EQ(clean_name(std::string(150, 'a')), std::string(100, 'a'));
    CHECK_EQ(clean_name(std::string(99, 'a') + " b"), std::string(99, 'a'));  /* the cut leaves a blank: trimmed */
    CHECK_EQ(clean_name("Cafe", 3), "Caf");

    CHECK_EQ(clean_note("one\r\ntwo\rthree\tfour"), "one\ntwo\nthree four");
    CHECK_EQ(clean_note("\n\n  hi  \n"), "hi");
    CHECK_EQ(clean_note(std::string("a\x01" "b")), "ab");
    CHECK_EQ(static_cast<int>(clean_note(std::string(5000, 'x')).size()), 2000);
    CHECK_EQ(clean_note("\xE5\x92\x96\xE5\x92\x96", 4), "\xE5\x92\x96");        /* cut at a character, not in one */
    CHECK_EQ(clean_sym(" Flag,\tBlue "), "Flag, Blue");
    CHECK_EQ(static_cast<int>(clean_sym(std::string(200, 's')).size()), 64);

    CHECK_EQ(cut_dots("short", 31), "short");
    CHECK_EQ(cut_dots(std::string(40, 'a'), 31), std::string(28, 'a') + "...");
    CHECK_EQ(static_cast<int>(cut_dots(std::string(40, 'a'), 31).size()), 31);
    const std::string c = cut_dots("\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96\xE5\x92\x96", 31);
    CHECK(c.size() <= 31);
    CHECK_EQ(c.substr(c.size() - 3), "...");
    CHECK_EQ(utf8_sanitize(c), c);                                             /* the cut is on a character */
    CHECK_EQ(cut_dots("abcdef", 3), "...");
    CHECK_EQ(cut_dots("abcdef", 2), "..");
    CHECK_EQ(cut_dots("abcdef", 0), "");

    CHECK_EQ(t114_name("Cafe"), "Cafe");
    CHECK_EQ(t114_name(std::string(30, 'a')), std::string(24, 'a'));
    CHECK(!exceeds_t114(std::string(24, 'a')));
    CHECK(exceeds_t114(std::string(25, 'a')));
    const std::string t = t114_name("\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86\xE5\x8C\x97\xE9\x97\xA8\xE8\x80\x81\xE5\x9F\x8E\xE5\x8C\xBA\xE5\x81\x9C\xE8\xBD\xA6\xE5\x9C\xBA");
    CHECK_EQ(static_cast<int>(t.size()), 24);                                  /* 8 characters of 3 bytes */
    CHECK_EQ(utf8_sanitize(t), t);
    const std::string t2 = t114_name("a\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86\xE5\x8C\x97\xE9\x97\xA8\xE8\x80\x81\xE5\x9F\x8E\xE5\x8C\xBA\xE5\x81\x9C");
    CHECK_EQ(utf8_sanitize(t2), t2);                                           /* cut before the character that would not fit */
    CHECK(t2.size() <= 24);

    std::vector<Place> v;
    CHECK_EQ(next_default_number(v), 1);
    v.push_back(P("Place 3", 0, 0));
    v.push_back(P("Place 7", 0, 0));
    v.push_back(P("Place 07", 0, 0));            /* not the form */
    v.push_back(P("place 9", 0, 0));             /* not the form */
    v.push_back(P("Place 8x", 0, 0));
    v.push_back(P("Place 1234567890", 0, 0));    /* too many digits */
    v.push_back(P("Cafe", 0, 0));
    CHECK_EQ(next_default_number(v), 8);
    CHECK_EQ(default_name(8), "Place 8");
    CHECK_EQ(default_name_number("Place 12"), 12);
    CHECK_EQ(default_name_number("Place 0"), 0);
    CHECK_EQ(default_name_number("Place"), 0);
    CHECK_EQ(fold_case("CaFé カ"), "café カ");                                  /* ASCII only */

    CHECK(valid_lat(90) && valid_lat(-90) && !valid_lat(90.0001) && !valid_lat(NAN) && !valid_lat(INFINITY));
    CHECK(valid_lon(180) && valid_lon(-180) && !valid_lon(180.1) && !valid_lon(NAN));
}

void geodesy()
{
    CHECK_NEAR(distance_m(0, 0, 0, 1), 111195.0, 50.0);
    CHECK_NEAR(distance_m(12.3456, 65.4321, 12.3456, 65.4321), 0.0, 0.001);
    CHECK_NEAR(distance_m(0, 179.5, 0, -179.5), 111195.0, 50.0);               /* across the date line */
    CHECK_NEAR(distance_m(90, 0, -90, 0), 20015086.0, 100.0);
    CHECK_NEAR(distance_m(12.0, 65.0, 12.0 + 0.001, 65.0), 111.2, 0.5);
    CHECK_NEAR(bearing_deg(0, 0, 1, 0), 0.0, 0.01);
    CHECK_NEAR(bearing_deg(0, 0, 0, 1), 90.0, 0.01);
    CHECK_NEAR(bearing_deg(0, 0, -1, 0), 180.0, 0.01);
    CHECK_NEAR(bearing_deg(0, 0, 0, -1), 270.0, 0.01);
    CHECK_EQ(std::string(direction_word(0)), "north");
    CHECK_EQ(std::string(direction_word(44)), "north-east");
    CHECK_EQ(std::string(direction_word(90)), "east");
    CHECK_EQ(std::string(direction_word(135)), "south-east");
    CHECK_EQ(std::string(direction_word(180)), "south");
    CHECK_EQ(std::string(direction_word(225)), "south-west");
    CHECK_EQ(std::string(direction_word(270)), "west");
    CHECK_EQ(std::string(direction_word(315)), "north-west");
    CHECK_EQ(std::string(direction_word(359)), "north");
    CHECK_EQ(std::string(direction_word(-90)), "west");
    CHECK_EQ(distance_label(0, Units::Km), "0 m");
    CHECK_EQ(distance_label(42, Units::Km), "42 m");
    CHECK_EQ(distance_label(124, Units::Km), "120 m");
    CHECK_EQ(distance_label(999, Units::Km), "1000 m");
    CHECK_EQ(distance_label(1000, Units::Km), "1.0 km");
    CHECK_EQ(distance_label(3300, Units::Km), "3.3 km");
    CHECK_EQ(distance_label(12400, Units::Km), "12 km");
    CHECK_EQ(distance_label(-1, Units::Km), "");
    CHECK_EQ(distance_label(100, Units::Mi), "330 ft");
    CHECK_EQ(distance_label(20, Units::Mi), "66 ft");
    CHECK_EQ(distance_label(800, Units::Mi), "0.5 mi");
    CHECK_EQ(distance_label(30000, Units::Mi), "19 mi");
    CHECK_EQ(distance_dir_label(120, 270, Units::Km), "120 m, west");
    CHECK_EQ(elevation_label(412, Units::Km), "412 m");
    CHECK_EQ(elevation_label(-12.4, Units::Km), "-12 m");
    CHECK_EQ(elevation_label(412, Units::Mi), "1,352 ft");
}

void time_text()
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time("2026-12-05T21:56:03Z", t));
    CHECK_EQ(t, 1796507763);
    CHECK(parse_gpx_time("2026-12-05T21:56:03.250Z", t));
    CHECK_EQ(t, 1796507763);
    CHECK(parse_gpx_time("2026-12-05T21:56:03", t));                           /* no zone: UTC */
    CHECK_EQ(t, 1796507763);
    CHECK(parse_gpx_time("2026-12-05T23:56:03+02:00", t));
    CHECK_EQ(t, 1796507763);
    CHECK(parse_gpx_time("2026-12-05T16:26:03-0530", t));
    CHECK_EQ(t, 1796507763);
    CHECK(parse_gpx_time("  1970-01-01T00:00:00Z \n", t));
    CHECK_EQ(t, 0);
    CHECK(parse_gpx_time("2024-02-29T12:00:00Z", t));                          /* a leap day */
    CHECK_EQ(t, 1709208000);
    CHECK(!parse_gpx_time("2025-02-29T12:00:00Z", t));
    CHECK(!parse_gpx_time("2026-13-01T00:00:00Z", t));
    CHECK(!parse_gpx_time("2026-12-05T24:00:00Z", t));
    CHECK(!parse_gpx_time("2026-12-05T21:60:00Z", t));
    CHECK(!parse_gpx_time("2026-12-05", t));
    CHECK(!parse_gpx_time("yesterday", t));
    CHECK(!parse_gpx_time("", t));
    CHECK(!parse_gpx_time("2026-12-05T21:56:03Zjunk", t));
    CHECK(!parse_gpx_time("1969-12-31T23:59:59Z", t));
    CHECK(!parse_gpx_time("2026-12-05T21:56:03.Z", t));
    CHECK_EQ(format_gpx_time(1796507763), "2026-12-05T21:56:03Z");
    CHECK_EQ(format_gpx_time(0), "1970-01-01T00:00:00Z");
    CHECK_EQ(format_gpx_time(-1), "");
    CHECK_EQ(format_gpx_time(253402300800LL), "");
    for (std::int64_t v : {0LL, 1LL, 86399LL, 951782400LL, 1709208000LL, 1796507763LL, 4102444800LL, 253402300799LL}) {
        std::int64_t back = -1;
        CHECK(parse_gpx_time(format_gpx_time(v), back));
        CHECK_EQ(back, v);
    }
}

void the_sample()
{
    const std::string text = sample();
    CHECK(text.size() > 1000);
    const GpxResult r = parse_gpx(text);
    CHECK(r.ok());
    CHECK_EQ(r.wpt_total, 14);
    CHECK_EQ(r.no_position, 3);
    CHECK_EQ(r.not_kept, 0);
    CHECK(r.has_tracks);
    CHECK_EQ(static_cast<int>(r.places.size()), 11);
    if (r.places.size() != 11) return;
    const Place &cafe = r.places[0];
    CHECK_EQ(cafe.name, "Cafe");
    CHECK_NEAR(cafe.lat, 12.3456, 1e-9);
    CHECK_NEAR(cafe.lon, 65.4321, 1e-9);
    CHECK(cafe.has_ele);
    CHECK_NEAR(cafe.ele, 412.0, 1e-9);
    CHECK(cafe.has_time);
    CHECK_EQ(cafe.time, 1796507763);
    CHECK_EQ(cafe.note, "Meet here at six.");
    CHECK_EQ(cafe.sym, "Restaurant");
    const Place &car = r.places[1];
    CHECK_EQ(car.name, "Car park");
    CHECK(!car.has_ele);
    CHECK(car.has_time);
    CHECK_EQ(car.time, 1796507763 - (21 * 3600 + 56 * 60 + 3) + 10 * 3600 - 2 * 3600 - 86400);  /* 2026-12-04 08:00 UTC */
    CHECK_EQ(car.sym, "Parking Area");
    CHECK_EQ(car.note, "");                                                    /* the extension's text is not the note */
    CHECK_EQ(r.places[2].note, "Quiet in the morning.");                       /* cmt when there is no desc */
    CHECK_NEAR(r.places[2].ele, 8.5, 1e-9);
    CHECK_EQ(r.places[3].name, "Camp & fire <site>");                          /* entities */
    CHECK_EQ(r.places[3].note, "Water <tap> near the gate.\nSecond line.");    /* CDATA */
    CHECK_EQ(r.places[4].sym, "Flag, Blue");
    CHECK_EQ(r.places[5].name, "Old mill");                                    /* blanks and the line break collapsed */
    CHECK_EQ(r.places[6].name, "\xE3\x82\xAB\xE3\x83\x95\xE3\x82\xA7 \xE6\x9D\xB1\xE5\x8F\xA3");
    CHECK_EQ(r.places[7].note, "\xE5\x85\xAC\xE5\x9C\x92\xE3\x81\xAE\xE3\x83\x99\xE3\x83\xB3\xE3\x83\x81\xE3\x81\xAE\xE9\x9A\xA3");
    CHECK(r.places[8].name.size() > 80);
    CHECK_EQ(r.places[9].name, "");                                            /* nameless stays nameless here */
    CHECK_EQ(r.places[10].name, "cafe");
    /* nothing of the unknown tags survives a write */
    const std::string out = write_gpx(r.places);
    CHECK(out.find("colour") == std::string::npos);
    CHECK(out.find("extensions") == std::string::npos);
    CHECK(out.find("A route") == std::string::npos);
    CHECK(out.find("Not a place") == std::string::npos);
    CHECK(out.find("metadata") == std::string::npos);
}

void golden_and_round_trip()
{
    std::vector<Place> v;
    Place a = P("Cafe", 12.3456, 65.4321);
    a.has_ele = true;
    a.ele = 412;
    a.has_time = true;
    a.time = 1796507763;
    a.note = "Meet here at six.";
    a.sym = "Restaurant";
    v.push_back(a);
    Place b = P("Camp & <fire> \"x\" 'y'", -3.5, -170.25);
    b.note = "Line1\nLine2";
    v.push_back(b);
    Place c = P("\xE3\x82\xAB\xE3\x83\x95\xE3\x82\xA7 \xE6\x9D\xB1\xE5\x8F\xA3", 0, 0);
    c.has_ele = true;
    c.ele = -12.5;
    c.has_time = true;
    c.time = 0;
    v.push_back(c);
    const std::string golden = test_read_file(test_app_dir() + "/tests/fixtures/places/golden-write.gpx");
    CHECK(golden.size() > 300);
    CHECK_EQ(write_gpx(v), golden);
    const GpxResult back = parse_gpx(golden);
    CHECK(back.ok());
    CHECK_EQ(static_cast<int>(back.places.size()), 3);
    if (back.places.size() != 3) return;
    for (int i = 0; i < 3; ++i) {
        const Place &x = v[static_cast<std::size_t>(i)], &y = back.places[static_cast<std::size_t>(i)];
        CHECK_EQ(y.name, x.name);
        CHECK_NEAR(y.lat, x.lat, 1e-6);
        CHECK_NEAR(y.lon, x.lon, 1e-6);
        CHECK_EQ(y.has_ele, x.has_ele);
        CHECK_EQ(y.has_time, x.has_time);
        if (x.has_time) CHECK_EQ(y.time, x.time);
        CHECK_EQ(y.note, x.note);
        CHECK_EQ(y.sym, x.sym);
    }
    /* write -> read -> write is stable */
    CHECK_EQ(write_gpx(back.places), golden);
    /* the sample too */
    const GpxResult s = parse_gpx(sample());
    const std::string w1 = write_gpx(s.places);
    const GpxResult s2 = parse_gpx(w1);
    CHECK(s2.ok());
    CHECK_EQ(write_gpx(s2.places), w1);
    CHECK_EQ(static_cast<int>(s2.places.size()), 11);
    CHECK_EQ(write_gpx({}), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<gpx version=\"1.1\" creator=\"Deck Atlas\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n</gpx>\n");
    CHECK_EQ(xml_escape("a&b<c>\"d'\x01\x7F\n"), "a&amp;b&lt;c&gt;&quot;d&apos;\n");
    /* a control character in a stored name never reaches the file */
    Place d = P("x", 1, 2);
    d.name = std::string("bad\x02name");
    CHECK(write_gpx({d}).find('\x02') == std::string::npos);
}

void dialects()
{
    /* GPX 1.0 */
    GpxResult r = parse_gpx("<?xml version=\"1.0\"?><gpx version=\"1.0\" creator=\"x\" xmlns=\"http://www.topografix.com/GPX/1/0\"><time>2026-01-01T00:00:00Z</time>"
                            "<wpt lat=\"1.5\" lon=\"2.5\"><ele>3</ele><name>One</name><desc>d</desc><url>http://example.invalid</url></wpt></gpx>");
    CHECK(r.ok());
    CHECK_EQ(static_cast<int>(r.places.size()), 1);
    CHECK_EQ(r.places[0].name, "One");
    /* a namespace prefix */
    r = parse_gpx("<g:gpx xmlns:g=\"http://www.topografix.com/GPX/1/1\"><g:wpt lat=\"1\" lon=\"2\"><g:name>Pre</g:name></g:wpt></g:gpx>");
    CHECK(r.ok());
    CHECK_EQ(static_cast<int>(r.places.size()), 1);
    CHECK_EQ(r.places[0].name, "Pre");
    /* single quotes, spaces around =, a byte order mark, comments and a processing instruction in odd places */
    r = parse_gpx("\xEF\xBB\xBF<?xml version='1.0'?>\n<!-- c --><gpx><?pi x?><!-- c --><wpt lat = '1' lon ='2' ><name>Q</name><!-- c --></wpt></gpx>\n<!-- end -->\n");
    CHECK(r.ok());
    CHECK_EQ(static_cast<int>(r.places.size()), 1);
    CHECK_EQ(r.places[0].name, "Q");
    /* no waypoints: ok, empty */
    r = parse_gpx("<gpx/>");
    CHECK(r.ok());
    CHECK_EQ(r.wpt_total, 0);
    r = parse_gpx(wrap("<trk><trkseg><trkpt lat=\"1\" lon=\"2\"/></trkseg></trk>"));
    CHECK(r.ok());
    CHECK(r.has_tracks);
    CHECK_EQ(static_cast<int>(r.places.size()), 0);
    /* a <wpt> deeper in the tree is not a place */
    r = parse_gpx(wrap("<metadata><wpt lat=\"1\" lon=\"2\"><name>Deep</name></wpt></metadata><rte><wpt lat=\"1\" lon=\"2\"/></rte>"));
    CHECK(r.ok());
    CHECK_EQ(r.wpt_total, 0);
    /* a <name> inside <extensions> is not the name */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\"><extensions><name>Wrong</name></extensions><name>Right</name></wpt>"));
    CHECK_EQ(r.places[0].name, "Right");
    /* the first of two names wins */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\"><name>First</name><name>Second</name></wpt>"));
    CHECK_EQ(r.places[0].name, "First");
    /* numbers: whole range, C locale only, no hex, no nan */
    r = parse_gpx(wrap("<wpt lat=\"90\" lon=\"180\"/><wpt lat=\"-90\" lon=\"-180\"/><wpt lat=\"90.0000001\" lon=\"0\"/><wpt lat=\"0\" lon=\"180.5\"/>"
                       "<wpt lat=\"0x10\" lon=\"0\"/><wpt lat=\"nan\" lon=\"0\"/><wpt lat=\"inf\" lon=\"0\"/><wpt lat=\"1e400\" lon=\"0\"/><wpt lat=\"1,5\" lon=\"2\"/>"
                       "<wpt lat=\"\" lon=\"\"/><wpt lat=\" 1.5 \" lon=\"+2.5\"/><wpt lat=\"1e1\" lon=\"2\"/>"));
    CHECK(r.ok());
    CHECK_EQ(r.wpt_total, 12);
    CHECK_EQ(static_cast<int>(r.places.size()), 4);                            /* 90/180, -90/-180, " 1.5 "/+2.5, 1e1/2 */
    CHECK_EQ(r.no_position, 8);
    /* elevation and time that are no numbers are just absent */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\"><ele>high</ele><time>noon</time></wpt><wpt lat=\"1\" lon=\"2\"><ele>1e9</ele></wpt>"));
    CHECK(!r.places[0].has_ele && !r.places[0].has_time);
    CHECK(!r.places[1].has_ele);                                               /* absurd */
    /* entities: numeric, hex, unknown stays as written, controls dropped */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\"><name>&#65;&#x42;&#x1F600;&foo;&#0;&#1;&#xD800;&#x110000;&amp;amp;</name></wpt>"));
    CHECK_EQ(r.places[0].name, "AB\xF0\x9F\x98\x80&foo;&amp;");
    /* an entity as an attribute value */
    r = parse_gpx(wrap("<wpt lat=\"&#49;\" lon=\"2\"/>"));
    CHECK_EQ(static_cast<int>(r.places.size()), 1);
    /* a "greater than" inside an attribute value */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\" x=\"a>b\"><name>G</name></wpt>"));
    CHECK_EQ(r.places[0].name, "G");
    /* many wpt */
    std::string many;
    for (int i = 0; i < 500; ++i) many += "<wpt lat=\"1\" lon=\"2\"><name>n" + std::to_string(i) + "</name></wpt>";
    std::atomic<int> progress{0};
    r = parse_gpx(wrap(many), &progress);
    CHECK_EQ(static_cast<int>(r.places.size()), 500);
    CHECK_EQ(progress.load(), 500);
}

void broken()
{
    const char *bad[] = {
        "",                                                  /* nothing */
        "   \n  ",
        "hello",
        "plain text with < in it",
        "\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR",                /* a picture */
        "<?xml version=\"1.0\"?>",                           /* no root */
        "<html><body>no</body></html>",                      /* another root */
        "<gpx>",                                             /* cut */
        "<gpx><wpt lat=\"1\" lon=\"2\"><name>x</name>",
        "<gpx><wpt lat=\"1\" lon=\"2\"></name></wpt></gpx>",  /* mismatched */
        "<gpx><wpt lat=\"1\" lon=\"2\"></gpx></wpt>",
        "<gpx></gpx></gpx>",                                 /* an end tag too many */
        "<gpx></gpx><gpx></gpx>",                            /* two roots */
        "<gpx><wpt lat=1 lon=2/></gpx>",                     /* attributes without quotes */
        "<gpx><wpt lat=\"1 lon=\"2\"/></gpx>",
        "<gpx><wpt lat></gpx>",
        "<gpx><!-- never closed </gpx>",
        "<gpx><![CDATA[ never closed </gpx>",
        "<gpx><? never closed </gpx>",
        "<gpx><wpt",
        "<gpx><wpt lat=\"1\"",
        "<gpx/ >",
        "<>",
        "<gpx><</gpx>",
    };
    for (const char *b : bad) {
        const GpxResult r = parse_gpx(b);
        CHECK(!r.ok());
        CHECK(r.places.empty());
    }
    CHECK(parse_gpx("hello").error == GpxError::NotXml);
    CHECK(parse_gpx("<html/>").error == GpxError::NotGpx);
    CHECK(parse_gpx("<gpx><wpt lat=\"1\" lon=\"2\">").error == GpxError::Damaged);
    /* the sample cut at every length: never a crash, an error unless the cut is after the last tag */
    const std::string full = sample();
    const std::size_t end = full.rfind("</gpx>") + 6;
    int ok_count = 0;
    for (std::size_t n = 0; n < full.size(); n += 1) {
        const GpxResult r = parse_gpx(full.substr(0, n));
        if (r.ok()) {
            ++ok_count;
            CHECK(n >= end);
        }
    }
    CHECK(ok_count > 0 && ok_count <= static_cast<int>(full.size() - end) + 1);
}

void hostile()
{
    /* entity bomb: nothing is expanded */
    std::string bomb = "<?xml version=\"1.0\"?><!DOCTYPE lolz [<!ENTITY lol \"lol\">";
    for (int i = 1; i < 10; ++i) {
        bomb += "<!ENTITY lol" + std::to_string(i) + " \"";
        for (int k = 0; k < 10; ++k) bomb += "&lol" + std::to_string(i - 1) + ";";
        bomb += "\">";
    }
    bomb += "]><gpx><wpt lat=\"1\" lon=\"2\"><name>&lol9;</name></wpt></gpx>";
    GpxResult r = parse_gpx(bomb);
    CHECK(r.ok());
    CHECK_EQ(r.places[0].name, "&lol9;");                                      /* kept as written, never expanded */
    /* external entity and a DOCTYPE with a quoted ">" and brackets */
    r = parse_gpx("<!DOCTYPE x SYSTEM \"file:///etc/passwd\" [ <!ENTITY e SYSTEM \"file:///etc/passwd\"> <!-- ] --> ]><gpx><wpt lat=\"1\" lon=\"2\"><name>&e;</name></wpt></gpx>");
    CHECK(r.ok());
    CHECK_EQ(r.places[0].name, "&e;");
    CHECK(!parse_gpx("<!DOCTYPE x [<gpx/>").ok());                             /* never closed */
    /* depth: 63 open elements inside the root is fine, more is not */
    std::string deep = "<gpx>";
    for (int i = 0; i < 62; ++i) deep += "<a>";
    for (int i = 0; i < 62; ++i) deep += "</a>";
    CHECK(parse_gpx(deep + "</gpx>").ok());
    std::string deeper = "<gpx>";
    for (int i = 0; i < 200; ++i) deeper += "<a>";
    CHECK(!parse_gpx(deeper).ok());
    for (int i = 0; i < 200; ++i) deeper += "</a>";
    CHECK(!parse_gpx(deeper + "</gpx>").ok());
    std::string wide = "<gpx>";
    for (int i = 0; i < 100000; ++i) wide += "<a/>";
    CHECK(parse_gpx(wide + "</gpx>").ok());                                    /* flat is fine */
    /* a huge name and note: cut by the rules, no blow up */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\"><name>" + std::string(3 * 1024 * 1024, 'n') + "</name><desc>" + std::string(3 * 1024 * 1024, 'd') + "</desc></wpt>"));
    CHECK(r.ok());
    CHECK_EQ(static_cast<int>(r.places[0].name.size()), 100);
    CHECK_EQ(static_cast<int>(r.places[0].note.size()), 2000);
    /* a huge attribute value, a huge tag name, many attributes */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\" x=\"" + std::string(1000000, 'x') + "\"><name>A</name></wpt>"));
    CHECK(r.ok());
    CHECK(!parse_gpx(wrap("<" + std::string(1000, 'a') + "/>")).ok());         /* a tag name over 200 bytes */
    std::string attrs = "<wpt lat=\"1\" lon=\"2\"";
    for (int i = 0; i < 1000; ++i) attrs += " a" + std::to_string(i) + "=\"v\"";
    r = parse_gpx(wrap(attrs + "><name>A</name></wpt>"));
    CHECK(r.ok());
    CHECK_EQ(static_cast<int>(r.places.size()), 1);
    /* a hundred thousand waypoints: 20,000 held, the rest only counted */
    std::string flood;
    for (int i = 0; i < 100000; ++i) flood += "<wpt lat=\"1\" lon=\"2\"/>";
    r = parse_gpx(wrap(flood));
    CHECK(r.ok());
    CHECK_EQ(r.wpt_total, 100000);
    CHECK_EQ(static_cast<int>(r.places.size()), kGpxKeepMax);
    CHECK_EQ(r.not_kept, 100000 - kGpxKeepMax);
    /* the size limit */
    r = parse_gpx(std::string(2000, ' '), nullptr, 1000);
    CHECK(r.error == GpxError::TooBig);
    CHECK(parse_gpx("<gpx/>", nullptr, 6).ok());
    CHECK(parse_gpx("<gpx/>", nullptr, 5).error == GpxError::TooBig);
    /* control characters and bidirectional tricks in a name */
    r = parse_gpx(wrap("<wpt lat=\"1\" lon=\"2\"><name>a&#x202E;b&#8;c&#x85;d&#x7F;e</name></wpt>"));
    CHECK_EQ(r.places[0].name, "abc d" "e");
    /* NUL bytes in the text */
    std::string nul_inner = "<wpt lat=\"1\" lon=\"2\"><name>a";
    nul_inner.push_back(static_cast<char>(0));
    nul_inner += "b</name></wpt>";
    r = parse_gpx(wrap(nul_inner));
    CHECK(r.ok());
    CHECK_EQ(static_cast<int>(r.places.size()), 1);
    if (!r.places.empty()) CHECK_EQ(r.places[0].name, "ab");
    /* mutations of the sample: bytes flipped, inserted, cut; the sanitizers watch */
    const std::string full = sample();
    int parsed = 0;
    for (int i = 0; i < 4000; ++i) {
        std::string m = full;
        const int n = 1 + static_cast<int>(rnd() % 6);
        for (int k = 0; k < n; ++k) {
            const std::size_t at = rnd() % m.size();
            switch (rnd() % 4) {
            case 0: m[at] = static_cast<char>(rnd()); break;
            case 1: m.insert(at, 1, "<>&\"'/=;"[rnd() % 8]); break;
            case 2: m.erase(at, 1 + rnd() % 20); break;
            default: m.resize(at); break;
            }
            if (m.empty()) m = "<";
        }
        const GpxResult r2 = parse_gpx(m);
        ++parsed;
        if (r2.ok()) {
            for (const Place &p : r2.places) {
                CHECK(valid_lat(p.lat) && valid_lon(p.lon));
                CHECK(p.name == clean_name(p.name));
            }
        } else {
            CHECK(r2.places.empty());
        }
    }
    CHECK_EQ(parsed, 4000);
}

} // namespace

void test_places_gpx()
{
    text_rules();
    geodesy();
    time_text();
    the_sample();
    golden_and_round_trip();
    dialects();
    broken();
    hostile();
}
