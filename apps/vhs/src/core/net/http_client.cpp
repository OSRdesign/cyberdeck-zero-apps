/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a small HTTP/1.1 client for the network camera (see http_client.hpp). Nothing here logs.
 */
#include "net/http_client.hpp"

#include "live/clock.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace vhs {
namespace net {

namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool iequal(const std::string &a, const std::string &b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

bool icontains(const std::string &hay, const char *needle)
{
    const std::size_t n = std::strlen(needle);
    for (std::size_t i = 0; i + n <= hay.size(); ++i) {
        std::size_t k = 0;
        while (k < n && lower(hay[i + k]) == lower(needle[k])) ++k;
        if (k == n) return true;
    }
    return false;
}

std::string trim(const std::string &s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
    return s.substr(a, b - a);
}

bool has_crlf(const std::string &s) { return s.find_first_of("\r\n") != std::string::npos; }

int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int remaining_ms(std::int64_t deadline_us)
{
    const std::int64_t left = deadline_us - mono_us();
    return left <= 0 ? 0 : static_cast<int>((left + 999) / 1000);
}

} // namespace

std::string header_value(const HttpHeaders &h, const std::string &name)
{
    for (const auto &kv : h)
        if (iequal(kv.first, name)) return kv.second;
    return std::string();
}

bool has_header(const HttpHeaders &h, const std::string &name)
{
    for (const auto &kv : h)
        if (iequal(kv.first, name)) return true;
    return false;
}

const char *http_error_text(HttpError e)
{
    switch (e) {
    case HttpError::None: return "ok";
    case HttpError::Resolve: return "the address did not resolve";
    case HttpError::Connect: return "no connection";
    case HttpError::Timeout: return "timed out";
    case HttpError::Closed: return "the connection closed";
    case HttpError::Protocol: return "not an HTTP answer";
    case HttpError::TooLarge: return "the answer is too large";
    case HttpError::Cancelled: return "cancelled";
    case HttpError::Io: return "network error";
    }
    return "?";
}

void wipe(std::string &s)
{
    volatile char *p = s.empty() ? nullptr : &s[0];
    for (std::size_t i = 0; i < s.size(); ++i) p[i] = 0;
    s.clear();
}

/* ---- pure parts ------------------------------------------------------------------------------------------------- */

int parse_http_head(const char *data, std::size_t n, HttpHead &out, std::size_t &head_len)
{
    static const char kProto[] = "HTTP/1.";
    const std::size_t pre = std::min<std::size_t>(n, 7);
    if (std::memcmp(data, kProto, pre) != 0) return -1;
    const std::size_t lim = std::min(n, kHttpMaxHead);
    std::size_t end = std::string::npos, skip = 0;
    for (std::size_t i = 0; i + 1 < lim; ++i) {
        if (data[i] != '\n') continue;
        if (data[i + 1] == '\n') {
            end = i;
            skip = 2;
            break;
        }
        if (i + 2 < lim && data[i + 1] == '\r' && data[i + 2] == '\n') {
            end = i;
            skip = 3;
            break;
        }
    }
    if (end == std::string::npos) return n >= kHttpMaxHead ? -1 : 0;
    head_len = end + skip;
    out = HttpHead();
    const std::string head(data, end);
    std::size_t pos = 0;
    bool first = true;
    while (pos <= head.size()) {
        std::size_t nl = head.find('\n', pos);
        if (nl == std::string::npos) nl = head.size();
        std::string line = head.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = nl + 1;
        if (first) {
            first = false;
            /* "HTTP/1.1 200 OK" */
            const std::size_t sp = line.find(' ');
            if (sp == std::string::npos || sp + 4 > line.size()) return -1;
            int st = 0;
            for (std::size_t k = sp + 1; k < sp + 4; ++k) {
                if (line[k] < '0' || line[k] > '9') return -1;
                st = st * 10 + (line[k] - '0');
            }
            if (sp + 4 < line.size() && line[sp + 4] != ' ') return -1;
            out.status = st;
            out.reason = sp + 5 <= line.size() ? trim(line.substr(sp + 4)) : std::string();
            continue;
        }
        if (line.empty()) continue;
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos || colon == 0) return -1;
        out.headers.emplace_back(trim(line.substr(0, colon)), trim(line.substr(colon + 1)));
    }
    if (first) return -1;
    out.chunked = icontains(header_value(out.headers, "Transfer-Encoding"), "chunked");
    if (!out.chunked && has_header(out.headers, "Content-Length")) {
        const std::string v = header_value(out.headers, "Content-Length");
        if (v.empty() || v.size() > 15) return -1;
        long long len = 0;
        for (char c : v) {
            if (c < '0' || c > '9') return -1;
            len = len * 10 + (c - '0');
        }
        out.content_length = len;
    }
    return 1;
}

ChunkedDecoder::State ChunkedDecoder::feed(const char *in, std::size_t n, std::string &out, std::size_t &used)
{
    std::size_t i = 0;
    auto size_end = [this]() {
        st_ = left_ == 0 ? St::LineStart : St::Data;
        digits_ = 0;
    };
    while (i < n && st_ != St::Done && st_ != St::Bad) {
        const char c = in[i];
        switch (st_) {
        case St::Size: {
            const int d = hex_digit(c);
            if (d >= 0) {
                if (++digits_ > 15) {
                    st_ = St::Bad;
                    break;
                }
                left_ = left_ * 16 + static_cast<std::uint64_t>(d);
            } else if (digits_ > 0 && (c == ';' || c == ' ' || c == '\t')) {
                st_ = St::Ext;
            } else if (digits_ > 0 && c == '\r') {
                st_ = St::SizeLf;
            } else if (digits_ > 0 && c == '\n') {
                size_end();
            } else {
                st_ = St::Bad;
            }
            ++i;
            break;
        }
        case St::Ext:
            if (c == '\r') st_ = St::SizeLf;
            else if (c == '\n') size_end();
            ++i;
            break;
        case St::SizeLf:
            if (c == '\n') size_end();
            else st_ = St::Bad;
            ++i;
            break;
        case St::Data: {
            const std::size_t k = static_cast<std::size_t>(std::min<std::uint64_t>(left_, n - i));
            out.append(in + i, k);
            i += k;
            left_ -= k;
            if (left_ == 0) st_ = St::DataCr;
            break;
        }
        case St::DataCr:
            if (c == '\r') st_ = St::DataLf;
            else if (c == '\n') st_ = St::Size;
            else st_ = St::Bad;
            ++i;
            break;
        case St::DataLf:
            if (c == '\n') st_ = St::Size;
            else st_ = St::Bad;
            ++i;
            break;
        case St::LineStart: /* after the last chunk: trailer lines, then an empty line */
            if (c == '\r') st_ = St::TrailerLf;
            else if (c == '\n') st_ = St::Done;
            else st_ = St::Trailer;
            ++i;
            break;
        case St::Trailer:
            if (c == '\n') st_ = St::LineStart;
            ++i;
            break;
        case St::TrailerLf:
            if (c == '\n') st_ = St::Done;
            else st_ = St::Bad;
            ++i;
            break;
        case St::Done:
        case St::Bad: break;
        }
    }
    used = i;
    if (st_ == St::Done) return State::Done;
    if (st_ == St::Bad) return State::Bad;
    return State::More;
}

std::string redact(const std::string &text, const std::string &secret)
{
    std::string s = text;
    if (!secret.empty()) {
        std::size_t p = 0;
        while ((p = s.find(secret, p)) != std::string::npos) {
            s.replace(p, secret.size(), "***");
            p += 3;
        }
    }
    /* t=<value> in a query */
    for (std::size_t p = 0; (p = s.find("t=", p)) != std::string::npos;) {
        if (p > 0 && s[p - 1] != '?' && s[p - 1] != '&') {
            p += 2;
            continue;
        }
        std::size_t e = p + 2;
        while (e < s.size() && s[e] != '&' && s[e] != ' ' && s[e] != '#' && s[e] != '\r' && s[e] != '\n' &&
               s[e] != '"')
            ++e;
        s.replace(p + 2, e - p - 2, "***");
        p += 5;
    }
    /* Bearer <value> */
    for (std::size_t p = 0; p + 7 <= s.size(); ++p) {
        if (!(lower(s[p]) == 'b' && iequal(s.substr(p, 7), "bearer "))) continue;
        std::size_t a = p + 7;
        while (a < s.size() && s[a] == ' ') ++a;
        std::size_t e = a;
        while (e < s.size() && s[e] != ' ' && s[e] != '\r' && s[e] != '\n' && s[e] != '"' && s[e] != ',') ++e;
        if (e > a) s.replace(a, e - a, "***");
        p = a + 2;
    }
    return s;
}

std::string HttpRequest::describe() const
{
    return method + " " + host + ":" + std::to_string(port) + " " + redact(path, token) +
           (token.empty() ? "" : " (token)");
}

/* ---- HttpStream ------------------------------------------------------------------------------------------------- */

HttpStream::HttpStream()
{
    if (::pipe2(wake_, O_CLOEXEC | O_NONBLOCK) != 0) wake_[0] = wake_[1] = -1;
}

HttpStream::~HttpStream()
{
    drop_socket();
    for (int &f : wake_) {
        if (f >= 0) ::close(f);
        f = -1;
    }
}

void HttpStream::cancel()
{
    cancelled_.store(true);
    if (wake_[1] >= 0) {
        const char b = 1;
        if (::write(wake_[1], &b, 1) < 0) { /* full: a wake is pending anyway */
        }
    }
}

void HttpStream::drop_socket()
{
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    head_ = HttpHead();
    raw_.clear();
    raw_off_ = 0;
    chunks_ = ChunkedDecoder();
    dec_.clear();
    dec_off_ = 0;
    left_ = -1;
    body_done_ = peer_closed_ = false;
    body_bytes_ = 0;
}

void HttpStream::close()
{
    drop_socket();
    if (wake_[0] >= 0) {
        char b[64];
        while (::read(wake_[0], b, sizeof(b)) > 0) {
        }
    }
    cancelled_.store(false);
    err_ = HttpError::None;
    errno_ = 0;
}

HttpStream::Wait HttpStream::wait_fd(short events, int timeout_ms)
{
    const std::int64_t deadline = timeout_ms < 0 ? 0 : mono_us() + static_cast<std::int64_t>(timeout_ms) * 1000;
    for (;;) {
        if (cancelled_.load()) return Wait::Cancelled;
        pollfd p[2] = {{fd_, events, 0}, {wake_[0], POLLIN, 0}};
        const int nfds = wake_[0] >= 0 ? 2 : 1;
        const int ms = timeout_ms < 0 ? -1 : remaining_ms(deadline);
        const int r = ::poll(p, static_cast<nfds_t>(nfds), ms);
        if (r < 0) {
            if (errno == EINTR) continue;
            errno_ = errno;
            return Wait::Error;
        }
        if (cancelled_.load()) return Wait::Cancelled;
        if (r == 0) return Wait::Timeout;
        if (p[0].revents) return Wait::Ready; /* POLLERR / POLLHUP too: the next call tells */
        if (timeout_ms >= 0 && remaining_ms(deadline) == 0) return Wait::Timeout;
    }
}

HttpStream::Io HttpStream::fail(HttpError e)
{
    if (err_ == HttpError::None) err_ = e;
    return Io::Fail;
}

bool HttpStream::connect_to(const HttpRequest &req)
{
    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV;
    addrinfo *res = nullptr;
    const std::string port = std::to_string(req.port);
    if (req.host.empty() || req.port <= 0 || req.port > 65535 ||
        ::getaddrinfo(req.host.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
        if (res) ::freeaddrinfo(res);
        fail(HttpError::Resolve);
        return false;
    }
    const std::int64_t deadline = mono_us() + static_cast<std::int64_t>(std::max(1, req.connect_timeout_ms)) * 1000;
    HttpError last = HttpError::Connect;
    for (addrinfo *a = res; a; a = a->ai_next) {
        fd_ = ::socket(a->ai_family, a->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, a->ai_protocol);
        if (fd_ < 0) {
            errno_ = errno;
            continue;
        }
        bool ok = ::connect(fd_, a->ai_addr, a->ai_addrlen) == 0;
        if (!ok && errno == EINPROGRESS) {
            const Wait w = wait_fd(POLLOUT, remaining_ms(deadline));
            if (w == Wait::Ready) {
                int so = 0;
                socklen_t len = sizeof(so);
                if (::getsockopt(fd_, SOL_SOCKET, SO_ERROR, &so, &len) == 0 && so == 0) ok = true;
                else errno_ = so;
            } else if (w == Wait::Cancelled) {
                last = HttpError::Cancelled;
            } else if (w == Wait::Timeout) {
                last = HttpError::Timeout;
            }
        } else if (!ok) {
            errno_ = errno;
        }
        if (ok) {
            const int one = 1;
            ::setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
            ::freeaddrinfo(res);
            return true;
        }
        ::close(fd_);
        fd_ = -1;
        if (last == HttpError::Cancelled || mono_us() >= deadline) break;
    }
    ::freeaddrinfo(res);
    if (last == HttpError::Connect && mono_us() >= deadline) last = HttpError::Timeout;
    fail(last);
    return false;
}

bool HttpStream::send_all(const char *p, std::size_t n, int timeout_ms)
{
    const std::int64_t deadline = mono_us() + static_cast<std::int64_t>(std::max(1, timeout_ms)) * 1000;
    while (n > 0) {
        const ssize_t w = ::send(fd_, p, n, MSG_NOSIGNAL);
        if (w > 0) {
            p += w;
            n -= static_cast<std::size_t>(w);
            continue;
        }
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            const Wait r = wait_fd(POLLOUT, remaining_ms(deadline));
            if (r == Wait::Ready) continue;
            fail(r == Wait::Cancelled ? HttpError::Cancelled : r == Wait::Timeout ? HttpError::Timeout : HttpError::Io);
            return false;
        }
        errno_ = errno;
        fail(errno == EPIPE || errno == ECONNRESET ? HttpError::Closed : HttpError::Io);
        return false;
    }
    return true;
}

bool HttpStream::open(const HttpRequest &req)
{
    drop_socket();
    err_ = HttpError::None;
    errno_ = 0;
    if (cancelled_.load()) {
        fail(HttpError::Cancelled);
        return false;
    }
    /* no header injection: one line per field, the token one word */
    bool bad = has_crlf(req.method) || req.method.empty() || has_crlf(req.path) || req.path.empty() ||
               req.path[0] != '/' || has_crlf(req.host) || has_crlf(req.token) ||
               req.token.find(' ') != std::string::npos;
    for (const auto &kv : req.headers)
        bad = bad || has_crlf(kv.first) || has_crlf(kv.second) || kv.first.find(':') != std::string::npos;
    if (bad) {
        fail(HttpError::Protocol);
        return false;
    }
    if (!connect_to(req)) return false;

    std::string msg;
    msg.reserve(256 + req.body.size());
    msg += req.method + " " + req.path + " HTTP/1.1\r\nHost: ";
    msg += req.host.find(':') != std::string::npos ? "[" + req.host + "]" : req.host;
    if (req.port != 80) msg += ":" + std::to_string(req.port);
    msg += "\r\nUser-Agent: VHS\r\nAccept: */*\r\nConnection: close\r\n";
    if (!req.token.empty()) msg += "Authorization: Bearer " + req.token + "\r\n";
    for (const auto &kv : req.headers) msg += kv.first + ": " + kv.second + "\r\n";
    if (!req.body.empty() || req.method == "POST" || req.method == "PUT")
        msg += "Content-Length: " + std::to_string(req.body.size()) + "\r\n";
    msg += "\r\n";
    msg += req.body;
    const bool sent = send_all(msg.data(), msg.size(), req.io_timeout_ms);
    wipe(msg); /* the token's copy */
    if (!sent) {
        drop_socket();
        return false;
    }

    /* the head */
    const std::int64_t deadline = mono_us() + static_cast<std::int64_t>(std::max(1, req.io_timeout_ms)) * 1000;
    for (;;) {
        std::size_t hl = 0;
        if (!raw_.empty()) {
            const int r = parse_http_head(raw_.data(), raw_.size(), head_, hl);
            if (r < 0) {
                drop_socket();
                fail(HttpError::Protocol);
                return false;
            }
            if (r > 0) {
                raw_off_ = hl;
                break;
            }
        }
        if (peer_closed_) {
            drop_socket();
            fail(HttpError::Closed);
            return false;
        }
        const int ms = remaining_ms(deadline);
        const Io io = fill(ms);
        if (io == Io::Fail) {
            const HttpError e = err_;
            drop_socket();
            err_ = e;
            return false;
        }
        if (io == Io::Again) {
            drop_socket();
            fail(HttpError::Timeout);
            return false;
        }
        if (io == Io::End) peer_closed_ = true;
    }
    const int st = head_.status;
    if (req.method == "HEAD" || (st >= 100 && st < 200) || st == 204 || st == 304) body_done_ = true;
    else if (!head_.chunked && head_.content_length >= 0) left_ = head_.content_length;
    if (left_ == 0) body_done_ = true;
    return true;
}

HttpStream::Io HttpStream::fill(int wait_ms)
{
    if (fd_ < 0) return fail(HttpError::Closed);
    if (raw_off_ >= raw_.size()) {
        raw_.clear();
        raw_off_ = 0;
    } else if (raw_off_ > 65536) {
        raw_.erase(0, raw_off_);
        raw_off_ = 0;
    }
    bool waited = false;
    for (;;) {
        if (cancelled_.load()) return fail(HttpError::Cancelled);
        const std::size_t old = raw_.size();
        raw_.resize(old + 65536);
        const ssize_t n = ::recv(fd_, &raw_[old], 65536, 0);
        raw_.resize(old + (n > 0 ? static_cast<std::size_t>(n) : 0));
        if (n > 0) return Io::Data;
        if (n == 0) return Io::End;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (waited || wait_ms == 0) return Io::Again;
            const Wait w = wait_fd(POLLIN, wait_ms);
            if (w == Wait::Timeout) return Io::Again;
            if (w == Wait::Cancelled) return fail(HttpError::Cancelled);
            if (w == Wait::Error) return fail(HttpError::Io);
            waited = true;
            continue;
        }
        errno_ = errno;
        return fail(errno == ECONNRESET || errno == EPIPE ? HttpError::Closed : HttpError::Io);
    }
}

HttpStream::Io HttpStream::read(void *buf, std::size_t cap, int wait_ms, std::size_t &got)
{
    got = 0;
    if (err_ != HttpError::None) return Io::Fail;
    if (cancelled_.load()) return fail(HttpError::Cancelled);
    if (fd_ < 0 && raw_.empty()) return fail(HttpError::Closed);
    const std::int64_t deadline = wait_ms > 0 ? mono_us() + static_cast<std::int64_t>(wait_ms) * 1000 : 0;
    auto *out = static_cast<char *>(buf);
    for (;;) {
        if (head_.chunked) {
            if (dec_off_ < dec_.size()) {
                got = std::min(cap, dec_.size() - dec_off_);
                std::memcpy(out, dec_.data() + dec_off_, got);
                dec_off_ += got;
                if (dec_off_ >= dec_.size()) {
                    dec_.clear();
                    dec_off_ = 0;
                }
                body_bytes_ += got;
                return Io::Data;
            }
            if (body_done_) return Io::End;
            if (raw_off_ < raw_.size()) {
                std::size_t used = 0;
                const ChunkedDecoder::State s =
                    chunks_.feed(raw_.data() + raw_off_, raw_.size() - raw_off_, dec_, used);
                raw_off_ += used;
                if (s == ChunkedDecoder::State::Bad) return fail(HttpError::Protocol);
                if (s == ChunkedDecoder::State::Done) body_done_ = true;
                continue;
            }
        } else {
            if (body_done_) return Io::End;
            if (raw_off_ < raw_.size()) {
                std::size_t n = std::min(cap, raw_.size() - raw_off_);
                if (left_ >= 0) n = std::min<std::size_t>(n, static_cast<std::size_t>(left_));
                std::memcpy(out, raw_.data() + raw_off_, n);
                raw_off_ += n;
                if (left_ >= 0) {
                    left_ -= static_cast<long long>(n);
                    if (left_ == 0) body_done_ = true;
                }
                got = n;
                body_bytes_ += n;
                return Io::Data;
            }
        }
        if (peer_closed_) {
            if (head_.chunked || left_ > 0) return fail(HttpError::Closed);
            body_done_ = true;
            return Io::End;
        }
        const int ms = wait_ms < 0 ? -1 : wait_ms == 0 ? 0 : remaining_ms(deadline);
        const Io io = fill(ms);
        if (io == Io::Fail) return io;
        if (io == Io::Again) return Io::Again;
        if (io == Io::End) peer_closed_ = true;
    }
}

HttpError HttpStream::read_all(std::string &out, std::size_t max, int wait_ms, std::int64_t deadline_us)
{
    char buf[16384];
    for (;;) {
        int ms = wait_ms;
        if (deadline_us > 0) {
            const int left = remaining_ms(deadline_us);
            if (left == 0) break; /* the total deadline */
            ms = ms < 0 ? left : std::min(ms, left);
        }
        std::size_t got = 0;
        const Io io = read(buf, sizeof(buf), ms, got);
        if (io == Io::End) return HttpError::None;
        if (io == Io::Fail) return err_;
        if (io == Io::Again) break; /* nothing within one wait */
        if (out.size() + got > max) {
            fail(HttpError::TooLarge);
            return err_;
        }
        out.append(buf, got);
    }
    fail(HttpError::Timeout);
    return err_;
}

HttpError http_fetch(const HttpRequest &req, HttpResponse &out, std::size_t max_body)
{
    out = HttpResponse();
    const std::int64_t deadline =
        req.total_timeout_ms > 0 ? mono_us() + static_cast<std::int64_t>(req.total_timeout_ms) * 1000 : 0;
    HttpStream s;
    if (!s.open(req)) return s.error();
    out.head = s.head();
    return s.read_all(out.body, max_body, std::max(1, req.io_timeout_ms), deadline);
}

} // namespace net
} // namespace vhs
