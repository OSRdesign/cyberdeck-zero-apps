/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: mDNS browsing for the network camera (see mdns.hpp).
 */
#include "net/mdns.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>

namespace vhs {
namespace net {
namespace {

std::string lower(std::string s)
{
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> split_name(const std::string &dotted)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : dotted) {
        if (c == '.') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string join(const std::vector<std::string> &labels)
{
    std::string s;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (i) s += '.';
        s += labels[i];
    }
    return s;
}

bool same_labels(const std::vector<std::string> &a, std::size_t a_from, const std::vector<std::string> &b)
{
    if (a.size() < a_from || a.size() - a_from != b.size()) return false;
    for (std::size_t i = 0; i < b.size(); ++i)
        if (lower(a[a_from + i]) != lower(b[i])) return false;
    return true;
}

std::uint16_t be16(const std::uint8_t *p) { return static_cast<std::uint16_t>((p[0] << 8) | p[1]); }
std::uint32_t be32(const std::uint8_t *p)
{
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
}

/* A name at off: its labels, and the offset just past it (in the record, not where a pointer led). */
bool read_name(const std::uint8_t *d, std::size_t n, std::size_t off, std::vector<std::string> &labels, std::size_t &end)
{
    labels.clear();
    std::size_t pos = off, total = 0;
    bool jumped = false;
    int jumps = 0;
    for (;;) {
        if (pos >= n) return false;
        const std::uint8_t len = d[pos];
        if ((len & 0xc0) == 0xc0) {
            if (pos + 1 >= n) return false;
            const std::size_t to = static_cast<std::size_t>(((len & 0x3f) << 8) | d[pos + 1]);
            if (!jumped) end = pos + 2;
            jumped = true;
            if (to >= pos || ++jumps > 16) return false; /* only backwards, and never round in circles */
            pos = to;
            continue;
        }
        if ((len & 0xc0) != 0) return false; /* the extended label types are not used by mDNS */
        if (len == 0) {
            if (!jumped) end = pos + 1;
            return true;
        }
        if (pos + 1 + len > n) return false;
        total += len + 1u;
        if (total > 255) return false;
        labels.emplace_back(reinterpret_cast<const char *>(d + pos + 1), len);
        pos += 1u + len;
    }
}

void put_name(std::vector<std::uint8_t> &out, const std::string &dotted)
{
    for (const std::string &l : split_name(dotted)) {
        const std::size_t len = std::min<std::size_t>(l.size(), 63);
        out.push_back(static_cast<std::uint8_t>(len));
        out.insert(out.end(), l.begin(), l.begin() + static_cast<std::ptrdiff_t>(len));
    }
    out.push_back(0);
}

std::int64_t now_ms()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<std::int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

} // namespace

std::vector<std::uint8_t> mdns_query(const std::string &service, bool unicast_response, std::uint16_t id)
{
    std::vector<std::uint8_t> q = {static_cast<std::uint8_t>(id >> 8), static_cast<std::uint8_t>(id & 0xff), 0, 0, 0, 1,
                                   0, 0, 0, 0, 0, 0};
    put_name(q, service);
    q.push_back(0);
    q.push_back(kDnsPtr);
    q.push_back(unicast_response ? 0x80 : 0x00); /* QU */
    q.push_back(0x01);                           /* IN */
    return q;
}

bool parse_mdns_answer(const std::uint8_t *d, std::size_t n, std::vector<DnsRecord> &out)
{
    if (!d || n < 12) return false;
    if (!(d[2] & 0x80)) return false; /* a query, not an answer */
    const unsigned qd = be16(d + 4);
    const unsigned rr = static_cast<unsigned>(be16(d + 6)) + be16(d + 8) + be16(d + 10);
    std::size_t pos = 12;
    std::vector<std::string> labels;
    for (unsigned i = 0; i < qd; ++i) {
        std::size_t end = 0;
        if (!read_name(d, n, pos, labels, end) || end + 4 > n) return false;
        pos = end + 4;
    }
    for (unsigned i = 0; i < rr; ++i) {
        DnsRecord r;
        std::size_t end = 0;
        if (!read_name(d, n, pos, r.labels, end) || end + 10 > n) return false;
        r.name = join(r.labels);
        r.type = be16(d + end);
        r.ttl = be32(d + end + 4);
        const std::size_t rdlen = be16(d + end + 8);
        const std::size_t rd = end + 10;
        if (rd + rdlen > n) return false;
        bool keep = true;
        switch (r.type) {
        case kDnsPtr: {
            std::size_t e2 = 0; /* a pointer may lead before rd; the name's own bytes end within the record */
            if (!read_name(d, n, rd, r.target_labels, e2) || e2 > rd + rdlen) keep = false;
            r.target = join(r.target_labels);
            break;
        }
        case kDnsSrv: {
            if (rdlen < 7) {
                keep = false;
                break;
            }
            r.port = be16(d + rd + 4);
            std::size_t e2 = 0;
            if (!read_name(d, n, rd + 6, r.target_labels, e2) || e2 > rd + rdlen) keep = false;
            r.target = join(r.target_labels);
            break;
        }
        case kDnsTxt: {
            std::size_t p = rd;
            while (p < rd + rdlen) {
                const std::size_t len = d[p];
                if (p + 1 + len > rd + rdlen) {
                    keep = false;
                    break;
                }
                if (len) r.txt.emplace_back(reinterpret_cast<const char *>(d + p + 1), len);
                p += 1 + len;
            }
            break;
        }
        case kDnsA:
            if (rdlen != 4) keep = false;
            else r.ipv4 = be32(d + rd);
            break;
        default:
            break; /* AAAA, NSEC and the rest: their name is enough */
        }
        if (!keep) return false;
        out.push_back(std::move(r));
        pos = rd + rdlen;
    }
    return true;
}

std::string MdnsService::txt_value(const std::string &key) const
{
    const std::string k = lower(key);
    for (const auto &kv : txt)
        if (lower(kv.first) == k) return kv.second;
    return std::string();
}

bool MdnsService::operator==(const MdnsService &o) const
{
    return instance == o.instance && host == o.host && port == o.port && address == o.address && txt == o.txt;
}

std::string ipv4_text(std::uint32_t a)
{
    char b[20];
    std::snprintf(b, sizeof(b), "%u.%u.%u.%u", (a >> 24) & 0xff, (a >> 16) & 0xff, (a >> 8) & 0xff, a & 0xff);
    return b;
}

bool parse_ipv4(const std::string &text, std::uint32_t &out)
{
    struct in_addr a;
    if (inet_pton(AF_INET, text.c_str(), &a) != 1) return false;
    out = ntohl(a.s_addr);
    return true;
}

void collect_services(const std::vector<DnsRecord> &records, const std::string &service, std::uint32_t from_ipv4,
                      std::vector<MdnsService> &out)
{
    const std::vector<std::string> svc = split_name(service);
    struct Inst {
        std::vector<std::string> labels;
        MdnsService s;
        bool srv = false, txt = false, from_a = false;
        std::vector<std::string> host_labels;
    };
    std::vector<Inst> found;
    auto inst_of = [&](const std::vector<std::string> &labels) -> Inst * {
        if (labels.size() != svc.size() + 1 || !same_labels(labels, 1, svc)) return nullptr;
        for (Inst &i : found)
            if (lower(i.labels[0]) == lower(labels[0])) return &i;
        Inst i;
        i.labels = labels;
        i.s.instance = labels[0];
        found.push_back(i);
        return &found.back();
    };
    for (const DnsRecord &r : records)
        if (r.type == kDnsPtr && same_labels(r.labels, 0, svc)) inst_of(r.target_labels);
    for (const DnsRecord &r : records) {
        if (r.type != kDnsSrv && r.type != kDnsTxt) continue;
        Inst *i = inst_of(r.labels);
        if (!i) continue;
        if (r.type == kDnsSrv) {
            i->srv = true;
            i->s.port = r.port;
            i->host_labels = r.target_labels;
            std::vector<std::string> h = r.target_labels;
            if (!h.empty() && lower(h.back()) == "local") h.pop_back();
            i->s.host = join(h);
        } else {
            i->txt = true;
            i->s.txt.clear();
            for (const std::string &t : r.txt) {
                const std::size_t eq = t.find('=');
                if (eq == std::string::npos) i->s.txt.emplace_back(t, std::string());
                else i->s.txt.emplace_back(t.substr(0, eq), t.substr(eq + 1));
            }
        }
    }
    for (Inst &i : found) {
        for (const DnsRecord &r : records)
            if (r.type == kDnsA && !i.host_labels.empty() && same_labels(r.labels, 0, i.host_labels) && r.ipv4) {
                i.s.address = ipv4_text(r.ipv4);
                i.from_a = true;
            }
        if (i.s.address.empty() && from_ipv4) i.s.address = ipv4_text(from_ipv4);
        if (!i.srv) {
            if (!i.txt) continue;
            i.s.port = 80;
        }
        bool merged = false;
        for (MdnsService &o : out) {
            if (lower(o.instance) != lower(i.s.instance)) continue;
            merged = true;
            if (i.srv) {
                o.port = i.s.port;
                if (!i.s.host.empty()) o.host = i.s.host;
            }
            if (i.txt) o.txt = i.s.txt;
            if (!i.s.address.empty() && (i.from_a || o.address.empty())) o.address = i.s.address;
        }
        if (!merged) out.push_back(i.s);
    }
}

MdnsBrowseResult mdns_browse(const MdnsBrowseOptions &o)
{
    MdnsBrowseResult res;
    const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) {
        res.error = "no socket";
        return res;
    }
    struct sockaddr_in any;
    std::memset(&any, 0, sizeof(any));
    any.sin_family = AF_INET;
    any.sin_addr.s_addr = htonl(INADDR_ANY);
    any.sin_port = 0; /* an ephemeral port: a one-shot query, answered by unicast (RFC 6762 5.1) */
    if (::bind(fd, reinterpret_cast<struct sockaddr *>(&any), sizeof(any)) != 0) {
        ::close(fd);
        res.error = "no socket";
        return res;
    }
    const unsigned char ttl = 255, loop = 1;
    ::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    ::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
    const std::vector<std::uint8_t> q = mdns_query(o.service, true, 0);

    auto send_all = [&]() {
        if (!o.targets.empty()) {
            for (const auto &t : o.targets) {
                struct sockaddr_in to;
                std::memset(&to, 0, sizeof(to));
                to.sin_family = AF_INET;
                to.sin_port = htons(static_cast<std::uint16_t>(t.second));
                if (inet_pton(AF_INET, t.first.c_str(), &to.sin_addr) != 1) continue;
                if (::sendto(fd, q.data(), q.size(), MSG_NOSIGNAL, reinterpret_cast<struct sockaddr *>(&to), sizeof(to)) ==
                    static_cast<ssize_t>(q.size()))
                    ++res.sent;
            }
            return;
        }
        struct ifaddrs *ifs = nullptr;
        if (::getifaddrs(&ifs) != 0) return;
        for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
            if (!(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_MULTICAST) || (i->ifa_flags & IFF_LOOPBACK)) continue;
            const struct in_addr ifa = reinterpret_cast<struct sockaddr_in *>(i->ifa_addr)->sin_addr;
            if (::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &ifa, sizeof(ifa)) != 0) continue;
            struct sockaddr_in to;
            std::memset(&to, 0, sizeof(to));
            to.sin_family = AF_INET;
            to.sin_port = htons(5353);
            inet_pton(AF_INET, "224.0.0.251", &to.sin_addr);
            if (::sendto(fd, q.data(), q.size(), MSG_NOSIGNAL, reinterpret_cast<struct sockaddr *>(&to), sizeof(to)) ==
                static_cast<ssize_t>(q.size()))
                ++res.sent;
        }
        ::freeifaddrs(ifs);
    };

    send_all();
    if (res.sent == 0) {
        ::close(fd);
        res.error = o.targets.empty() ? "no interface" : "not sent";
        return res;
    }
    const std::int64_t t0 = now_ms();
    bool resent = o.resend_ms <= 0;
    std::vector<std::uint8_t> buf(9000);
    for (;;) {
        const std::int64_t t = now_ms();
        if (t - t0 >= o.wait_ms) break;
        if (!resent && t - t0 >= o.resend_ms) {
            send_all();
            resent = true;
        }
        std::int64_t wait = o.wait_ms - (t - t0);
        if (!resent) wait = std::min<std::int64_t>(wait, o.resend_ms - (t - t0));
        struct pollfd p = {fd, POLLIN, 0};
        const int k = ::poll(&p, 1, static_cast<int>(std::max<std::int64_t>(wait, 1)));
        if (k < 0 && errno != EINTR) break;
        if (k <= 0) continue;
        for (;;) {
            struct sockaddr_in from;
            socklen_t fl = sizeof(from);
            const ssize_t got = ::recvfrom(fd, buf.data(), buf.size(), 0, reinterpret_cast<struct sockaddr *>(&from), &fl);
            if (got < 0) break;
            ++res.packets;
            std::vector<DnsRecord> recs;
            if (!parse_mdns_answer(buf.data(), static_cast<std::size_t>(got), recs)) ++res.bad;
            collect_services(recs, o.service, fl >= sizeof(from) ? ntohl(from.sin_addr.s_addr) : 0, res.services);
        }
    }
    ::close(fd);
    return res;
}

} // namespace net
} // namespace vhs
