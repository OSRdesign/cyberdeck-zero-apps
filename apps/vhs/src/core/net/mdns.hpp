/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: finding network cameras with mDNS (report 066 5.2 and 7.3, task V7). The camera (vhs-netcam's wifi.c) announces
 * the service "_vhs-cam._tcp" on port 80 with TXT id, name, fw, sensor, mode ("wifi" | "ap"), proto, and the host name
 * "vhs-cam-xxxx.local". VHS sends one-shot queries (RFC 6762 5.1) for the PTR "_vhs-cam._tcp.local" from an ephemeral
 * port: the camera's responder (ESP-IDF mdns) answers such a query by unicast to that port, so no socket on 5353 is
 * needed (avahi may hold it). No avahi, no nss-mdns, no library beyond libc.
 *
 * Pure parts first, tested with built packets: the query, the answer's records (names with compression, PTR, SRV, TXT,
 * A; the other types skipped; a bad packet gives nothing, never a crash), and the services they describe. Then
 * mdns_browse(): the query sent on every up IPv4 interface that does multicast (IP_MULTICAST_IF), sent again after
 * 0.5 s, and the answers gathered until the wait ends. A service without an A record takes the address the answer came
 * from. LVGL-free.
 */
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vhs {
namespace net {

constexpr const char *kVhsCamService = "_vhs-cam._tcp.local";

enum : std::uint16_t {
    kDnsA = 1,
    kDnsPtr = 12,
    kDnsTxt = 16,
    kDnsAaaa = 28,
    kDnsSrv = 33,
};

/* A query for the PTR of `service` ("_vhs-cam._tcp.local"); unicast_response sets the QU bit. */
std::vector<std::uint8_t> mdns_query(const std::string &service, bool unicast_response = true, std::uint16_t id = 0);

struct DnsRecord {
    std::string name;   /* dotted, as sent ("Garden cam._vhs-cam._tcp.local"); a dot inside a label stays a dot */
    std::vector<std::string> labels;
    std::uint16_t type = 0;
    std::uint32_t ttl = 0;
    /* by type */
    std::string target;          /* PTR: the instance; SRV: the host */
    std::vector<std::string> target_labels;
    std::uint16_t port = 0;      /* SRV */
    std::vector<std::string> txt; /* TXT: "key=value" strings */
    std::uint32_t ipv4 = 0;      /* A: host order */
};

/* The records of an mDNS answer (answers, authority and additional sections alike). False when the packet is not a
 * well-formed response (a query, a short header, a name past the packet or in a pointer loop, a record cut short): the
 * records read before the fault are still in out. */
bool parse_mdns_answer(const std::uint8_t *data, std::size_t n, std::vector<DnsRecord> &out);

/* A service instance found. */
struct MdnsService {
    std::string instance;   /* the instance label, "Garden cam" */
    std::string host;       /* the SRV target without ".local", "vhs-cam-b2c3" */
    int port = 0;
    std::string address;    /* dotted IPv4 ("192.168.1.50"): the A record of host, else the answer's sender */
    std::vector<std::pair<std::string, std::string>> txt; /* in order; a key without '=' has an empty value */
    std::string txt_value(const std::string &key) const;  /* "" when absent (keys compare case-insensitively) */
    bool operator==(const MdnsService &o) const;
};

/* The instances of `service` the records describe (PTR -> SRV / TXT -> A), merged into `out` by instance: a later packet
 * fills what an earlier one lacked. from_ipv4 (host order, 0: unknown) is the sender's address for an instance whose host
 * has no A record. Instances without an SRV (no port) are kept with port 80 when they have a TXT, else left out. */
void collect_services(const std::vector<DnsRecord> &records, const std::string &service, std::uint32_t from_ipv4,
                      std::vector<MdnsService> &out);

std::string ipv4_text(std::uint32_t host_order);
bool parse_ipv4(const std::string &text, std::uint32_t &host_order);

/* ---- the socket ------------------------------------------------------------------------------------------------- */

struct MdnsBrowseOptions {
    std::string service = kVhsCamService;
    int wait_ms = 1500;      /* answers are gathered this long (066 7.3) */
    int resend_ms = 500;     /* the query once more after this long (0: once) */
    /* Where the query goes: empty = 224.0.0.251:5353 on every up IPv4 interface with multicast. Tests send to a fake
     * responder on 127.0.0.1 instead ("127.0.0.1:port"). */
    std::vector<std::pair<std::string, int>> targets;
};

struct MdnsBrowseResult {
    std::vector<MdnsService> services;
    int sent = 0;            /* queries that left */
    int packets = 0;         /* answers read */
    int bad = 0;             /* of those, not well-formed */
    std::string error;       /* "" or why nothing could be sent ("no socket", "no interface") */
};

/* Blocks for wait_ms (run it off the LVGL thread). */
MdnsBrowseResult mdns_browse(const MdnsBrowseOptions &o = MdnsBrowseOptions());

} // namespace net
} // namespace vhs
