/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a small HTTP/1.1 client for the network camera (report 066 4.3 and 4.5, task V1). LVGL-free; POSIX sockets, no
 * new library. The pure parts (the answer's head, chunked bodies, the redaction) are apart from the socket and tested
 * byte by byte.
 *
 *   HttpStream  one request on its own connection (Connection: close): open() connects (connect timeout), sends, reads
 *               the answer's head (io timeout); read() then gives the body as it comes, de-chunked when the camera sends
 *               it chunked, to Content-Length, or to the close (/av and /stream have neither). read() takes a wait in ms
 *               (0: never blocks), so one thread can poll it. cancel() from any thread ends a connect, a send or a
 *               wait at once (a pipe in every poll).
 *   http_fetch  a whole answer (/info, /status, /snapshot.jpg, POST /pair) with a body limit and a total deadline.
 *
 * The token. HttpRequest::token goes into an "Authorization: Bearer" header and nowhere else: the request bytes are
 * wiped after the send, nothing in this file logs, and describe() / error texts never carry it; redact() masks a
 * token in a path (?t=) or a header for anyone who must print one.
 */
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vhs {
namespace net {

using HttpHeaders = std::vector<std::pair<std::string, std::string>>;

/* The value of a header (case-insensitive name), or "" (has_header tells "absent" from "empty"). */
std::string header_value(const HttpHeaders &h, const std::string &name);
bool has_header(const HttpHeaders &h, const std::string &name);

enum class HttpError {
    None,
    Resolve,   /* the host name did not resolve */
    Connect,   /* refused, unreachable */
    Timeout,   /* connect, the head or the body took too long */
    Closed,    /* the camera closed before the head ended, or inside a chunked / sized body */
    Protocol,  /* not an HTTP answer, a bad chunk, a head over 16 KB */
    TooLarge,  /* the body passed the caller's limit */
    Cancelled, /* cancel() */
    Io,        /* another socket error */
};
const char *http_error_text(HttpError e);

/* ---- pure parts ------------------------------------------------------------------------------------------------- */

struct HttpHead {
    int status = 0;
    std::string reason;
    HttpHeaders headers;
    bool chunked = false;
    long long content_length = -1; /* -1: none */
};
constexpr std::size_t kHttpMaxHead = 16384;
/* Looks for the end of the head in data[0..n): 1 parsed (head_len = its bytes, the blank line included), 0 more bytes
 * needed, -1 not an HTTP/1.x answer or over kHttpMaxHead. */
int parse_http_head(const char *data, std::size_t n, HttpHead &out, std::size_t &head_len);

class ChunkedDecoder {
public:
    enum class State { More, Done, Bad };
    /* Decodes in[0..n) into out (appended); used = bytes of in taken (less than n only at Done or Bad). */
    State feed(const char *in, std::size_t n, std::string &out, std::size_t &used);
    bool done() const { return st_ == St::Done; }

private:
    enum class St { Size, Ext, SizeLf, Data, DataCr, DataLf, LineStart, Trailer, TrailerLf, Done, Bad } st_ = St::Size;
    std::uint64_t left_ = 0;
    int digits_ = 0;
};

/* A text with every token in it masked: "t=<value>" in a query, "Bearer <value>" in a header, and the given secret
 * wherever it stands. */
std::string redact(const std::string &text, const std::string &secret = std::string());

/* ---- the socket ------------------------------------------------------------------------------------------------- */

struct HttpRequest {
    std::string method = "GET";
    std::string host = "127.0.0.1"; /* an address or a name (getaddrinfo: a name may block past the timeout) */
    int port = 80;
    std::string path = "/";
    HttpHeaders headers;           /* more headers; Host, Connection and Content-Length are written by the client */
    std::string body;              /* POST bodies (Content-Length) */
    std::string token;             /* "Authorization: Bearer <token>" when not empty */
    int connect_timeout_ms = 2000; /* 4.5 */
    int io_timeout_ms = 3000;      /* the head, and each wait of http_fetch's body */
    int total_timeout_ms = 0;      /* http_fetch: the whole answer (0: none) */
    /* "GET 127.0.0.1:80 /info (token)": for logs, never with the token or a ?t= value */
    std::string describe() const;
};

class HttpStream {
public:
    enum class Io { Data, Again, End, Fail };

    HttpStream();
    ~HttpStream();
    HttpStream(const HttpStream &) = delete;
    HttpStream &operator=(const HttpStream &) = delete;

    /* Connects, sends the request and reads the head. False: error() says why (a non-2xx status is still true). */
    bool open(const HttpRequest &req);
    const HttpHead &head() const { return head_; }
    int status() const { return head_.status; }

    /* Up to cap body bytes into buf, waiting at most wait_ms (0: no wait, -1: as long as it takes). Data: got > 0;
     * Again: nothing within wait_ms (the stream is still good); End: the body is complete (or the camera closed a
     * body that runs to the close); Fail: error() (Closed for a cut chunked or sized body). */
    Io read(void *buf, std::size_t cap, int wait_ms, std::size_t &got);
    /* The rest of the body (at most max bytes, each wait at most wait_ms): None, or the error. */
    HttpError read_all(std::string &out, std::size_t max, int wait_ms, std::int64_t deadline_us = 0);

    /* From any thread: the next (or current) connect, send or wait ends with Cancelled. Lasts until close(). */
    void cancel();
    bool cancelled() const { return cancelled_.load(); }
    /* Closes the connection (open() may be called again afterwards). */
    void close();
    bool is_open() const { return fd_ >= 0; }

    HttpError error() const { return err_; }
    int sys_errno() const { return errno_; }
    std::uint64_t body_bytes() const { return body_bytes_; } /* given out by read() */

private:
    enum class Wait { Ready, Timeout, Cancelled, Error };
    Wait wait_fd(short events, int timeout_ms);
    bool connect_to(const HttpRequest &req);
    bool send_all(const char *p, std::size_t n, int timeout_ms);
    Io fail(HttpError e);
    /* raw socket bytes into raw_ (at most once); Data / Again / End (peer closed) / Fail */
    Io fill(int wait_ms);

    int fd_ = -1;
    int wake_[2] = {-1, -1};
    std::atomic<bool> cancelled_{false};
    HttpHead head_;
    HttpError err_ = HttpError::None;
    int errno_ = 0;
    void drop_socket();

    std::string raw_;     /* socket bytes not yet handed out (after the head) */
    std::size_t raw_off_ = 0;
    ChunkedDecoder chunks_;
    std::string dec_;     /* de-chunked bytes not yet handed out */
    std::size_t dec_off_ = 0;
    long long left_ = -1; /* Content-Length bytes still to come (-1: to the close) */
    bool body_done_ = false, peer_closed_ = false;
    std::uint64_t body_bytes_ = 0;
};

struct HttpResponse {
    HttpHead head;
    std::string body;
    int status() const { return head.status; }
};

/* One whole request (Connection: close): None with the answer (any status), or the error. A caller that must cancel
 * one from another thread uses HttpStream (open, read_all, cancel). */
HttpError http_fetch(const HttpRequest &req, HttpResponse &out, std::size_t max_body = 8u * 1024u * 1024u);

/* Overwrites a string's bytes (a token's copy) before it is freed. */
void wipe(std::string &s);

} // namespace net
} // namespace vhs
