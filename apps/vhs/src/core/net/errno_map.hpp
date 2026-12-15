/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the errno map of the network camera (report 066 7.1 and 11, task V3). NetCamera (net_camera.hpp) answers the
 * capture thread as a USB camera would, so everything the network does has to be said in errnos the capture thread
 * already understands. This file is the ONE table where that happens: every place in net_camera.cpp that fails a V4L2
 * call takes its errno from net_errno(event), and the unit test provokes every row against the fake camera.
 *
 *   event              call          errno      capture state (capture.hpp)        what happened
 *   Unreachable        open          ENOENT     NoCamera / Lost / NotBack          /info: no answer (name, connect, timeout)
 *   NotThisCamera      open          ENXIO      NoCamera / Lost / NotBack          /info answers another camera's id
 *   Refused            open STREAMON EACCES     NoAccess (open) / Failed           401, 403, 429: the token is not taken
 *   Busy               STREAMON      EBUSY      Busy                               409 busy, camera_busy, recording_too_large
 *   BadOption          STREAMON      EINVAL     Failed (a held size: the next one) 400 size, q, fps, size_unsupported
 *   LowMemory          STREAMON      ENOMEM     Failed (a held size: the next one) 503 low_memory
 *   NoSensor           STREAMON      EIO        Failed                             503 no_camera
 *   BadAnswer          open STREAMON EPROTO     Failed                             another status, not /av, a bad HELLO
 *   StartTimeout       STREAMON      ETIMEDOUT  Failed                             no HELLO within hello_timeout_ms
 *   StartUnreachable   STREAMON      ENODEV     Failed (asleep: Lost)              /av: no connection (it answered at open)
 *   Held               poll, DQBUF   0          Streaming, no frames               lost within hold_ms: poll_in 0, reconnecting
 *   Gone               poll, DQBUF   ENODEV     Lost, then NotBack                 still lost after hold_ms
 *   Restarted          poll, DQBUF   ENODEV     Lost (back: Streaming, a replug)   a new boot id, or the camera time went back
 *   Ended              poll, DQBUF   ENODEV     Lost                               END record (stop, reboot, token_changed)
 *   RefusedLater       poll, DQBUF   ENODEV     Lost, then NoAccess at the open    a reconnect answered 401, 403 or 429
 *   ControlRange       S_CTRL        ERANGE     (a write counted as failed)        400 bad_value, or out of the listed range
 *   ControlUnknown     QUERYCTRL...  EINVAL     (the control is absent)            an id the camera does not list
 *   ControlFailed      S_CTRL        EIO        (a write counted as failed)        POST /controls: no answer or another one
 *
 * Within the hold, a reconnect that answers 409 busy is tried again (the camera may not have noticed the old connection
 * yet); a connect that fails or times out is tried again; only a refusal of the token, a new boot or END end it early.
 * LVGL-free, pure.
 */
#pragma once

#include "net/http_client.hpp"

#include <cstddef>
#include <string>

namespace vhs {
namespace net {

enum class NetEvent {
    Unreachable,
    NotThisCamera,
    Refused,
    Busy,
    BadOption,
    LowMemory,
    NoSensor,
    BadAnswer,
    StartTimeout,
    StartUnreachable,
    Held,
    Gone,
    Restarted,
    Ended,
    RefusedLater,
    ControlRange,
    ControlUnknown,
    ControlFailed,
};
constexpr std::size_t kNetEventCount = 18;

struct NetErrnoRow {
    NetEvent event;
    const char *name;    /* "Unreachable" */
    const char *calls;   /* the V4L2 calls that answer it */
    int err;             /* 0: no error (the call answers "nothing yet") */
    const char *state;   /* what the capture thread makes of it */
    const char *meaning; /* the network's side */
};

/* The table, in NetEvent order (kNetEventCount rows). */
const NetErrnoRow *net_errno_rows();
const NetErrnoRow &net_errno_row(NetEvent e);
int net_errno(NetEvent e);
const char *net_event_name(NetEvent e);

/* A refusal of the camera (HTTP status and its JSON error code) as an event: 401 / 403 / 429 Refused, 409 Busy, 400
 * BadOption, 503 low_memory LowMemory, 503 no_camera NoSensor, anything else BadAnswer. */
NetEvent refusal_event(int status, const std::string &code);
/* A failed request as an event: Resolve, Connect and Timeout are Unreachable at open (`start` false); at STREAMON a
 * connect that fails is StartUnreachable and a timeout StartTimeout; the rest BadAnswer. */
NetEvent http_error_event(HttpError e, bool start);

} // namespace net
} // namespace vhs
