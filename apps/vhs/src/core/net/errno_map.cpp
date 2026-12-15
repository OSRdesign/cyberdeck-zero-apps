/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the errno map of the network camera (see errno_map.hpp).
 */
#include "net/errno_map.hpp"

#include <cerrno>

namespace vhs {
namespace net {
namespace {

const NetErrnoRow kRows[kNetEventCount] = {
    {NetEvent::Unreachable, "Unreachable", "open", ENOENT, "NoCamera / Lost / NotBack", "/info: no answer (name, connect, timeout)"},
    {NetEvent::NotThisCamera, "NotThisCamera", "open", ENXIO, "NoCamera / Lost / NotBack", "/info answers another camera's id"},
    {NetEvent::Refused, "Refused", "open STREAMON", EACCES, "NoAccess (open) / Failed", "401, 403, 429: the token is not taken"},
    {NetEvent::Busy, "Busy", "STREAMON", EBUSY, "Busy", "409 busy, camera_busy, recording_too_large"},
    {NetEvent::BadOption, "BadOption", "STREAMON", EINVAL, "Failed (a held size: the next one)", "400 size, q, fps, size_unsupported"},
    {NetEvent::LowMemory, "LowMemory", "STREAMON", ENOMEM, "Failed (a held size: the next one)", "503 low_memory"},
    {NetEvent::NoSensor, "NoSensor", "STREAMON", EIO, "Failed", "503 no_camera"},
    {NetEvent::BadAnswer, "BadAnswer", "open STREAMON", EPROTO, "Failed", "another status, not an /av answer, a bad HELLO"},
    {NetEvent::StartTimeout, "StartTimeout", "STREAMON", ETIMEDOUT, "Failed", "no HELLO within hello_timeout_ms"},
    {NetEvent::StartUnreachable, "StartUnreachable", "STREAMON", ENODEV, "Failed (asleep: Lost)", "/av: no connection (it answered at open)"},
    {NetEvent::Held, "Held", "poll DQBUF", 0, "Streaming, no frames", "lost within hold_ms: poll_in 0, reconnecting"},
    {NetEvent::Gone, "Gone", "poll DQBUF", ENODEV, "Lost, then NotBack", "still lost after hold_ms"},
    {NetEvent::Restarted, "Restarted", "poll DQBUF", ENODEV, "Lost (back: Streaming, a replug)", "a new boot id, or the camera time went back"},
    {NetEvent::Ended, "Ended", "poll DQBUF", ENODEV, "Lost", "END record (stop, reboot, token_changed)"},
    {NetEvent::RefusedLater, "RefusedLater", "poll DQBUF", ENODEV, "Lost, then NoAccess at the open", "a reconnect answered 401, 403 or 429"},
    {NetEvent::ControlRange, "ControlRange", "S_CTRL", ERANGE, "(a write counted as failed)", "400 bad_value, or out of the listed range"},
    {NetEvent::ControlUnknown, "ControlUnknown", "QUERYCTRL QUERYMENU G_CTRL S_CTRL", EINVAL, "(the control is absent)", "an id the camera does not list"},
    {NetEvent::ControlFailed, "ControlFailed", "S_CTRL", EIO, "(a write counted as failed)", "POST /controls: no answer or another one"},
};

} // namespace

const NetErrnoRow *net_errno_rows() { return kRows; }

const NetErrnoRow &net_errno_row(NetEvent e)
{
    const std::size_t i = static_cast<std::size_t>(e);
    return kRows[i < kNetEventCount ? i : 0];
}

int net_errno(NetEvent e) { return net_errno_row(e).err; }

const char *net_event_name(NetEvent e) { return net_errno_row(e).name; }

NetEvent refusal_event(int status, const std::string &code)
{
    switch (status) {
    case 401:
    case 403:
    case 429: return NetEvent::Refused;
    case 409: return NetEvent::Busy;
    case 400: return NetEvent::BadOption;
    case 503:
        if (code == "no_camera") return NetEvent::NoSensor;
        if (code == "low_memory" || code == "no_memory") return NetEvent::LowMemory;
        return NetEvent::BadAnswer;
    default: return NetEvent::BadAnswer;
    }
}

NetEvent http_error_event(HttpError e, bool start)
{
    switch (e) {
    case HttpError::Resolve:
    case HttpError::Connect: return start ? NetEvent::StartUnreachable : NetEvent::Unreachable;
    case HttpError::Timeout: return start ? NetEvent::StartTimeout : NetEvent::Unreachable;
    case HttpError::Closed:
    case HttpError::Io: return start ? NetEvent::StartUnreachable : NetEvent::Unreachable;
    default: return NetEvent::BadAnswer;
    }
}

} // namespace net
} // namespace vhs
