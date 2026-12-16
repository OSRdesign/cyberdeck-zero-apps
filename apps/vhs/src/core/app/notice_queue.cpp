/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the toast line (see notice_queue.hpp).
 */
#include "notice_queue.hpp"

namespace vhs {

Notice net_rec_notice(NetRecToast kind, const std::string &name, int hold_s)
{
    Notice n;
    n.name = name.empty() ? std::string("The camera") : name;
    switch (kind) {
    case NetRecToast::Back:
        n.id = kNoticeIdNetBack;
        n.text = n.name + " is back.";
        break;
    case NetRecToast::Away:
        n.id = kNoticeIdNetAway;
        n.text = n.name + " was away for " + std::to_string(hold_s) + (hold_s == 1 ? " second" : " seconds") + ". The scene is saved.";
        break;
    case NetRecToast::Restarted:
        n.id = kNoticeIdNetRestart;
        n.text = n.name + " restarted. The scene is saved.";
        break;
    }
    n.name = name;
    return n;
}

void NoticeQueue::push(const Notice &n)
{
    if (n.text.empty() || shown_.text == n.text) return;
    for (const Notice &q : queue_)
        if (q.text == n.text) return;
    queue_.push_back(n);
}

void NoticeQueue::set_standing(const Notice &n)
{
    if (n == standing_) return;
    standing_ = n;
    standing_hidden_ = false;
}

void NoticeQueue::dismiss(std::int64_t now_ms)
{
    if (!shown_.text.empty()) {
        shown_ = Notice();
        since_ = now_ms;
        return;
    }
    if (!standing_.text.empty()) standing_hidden_ = true;
}

Notice NoticeQueue::current(std::int64_t now_ms)
{
    if (!shown_.text.empty() && now_ms - since_ >= (shown_.ms > 0 ? shown_.ms : show_ms_)) shown_ = Notice();
    if (shown_.text.empty() && !queue_.empty()) {
        shown_ = queue_.front();
        queue_.pop_front();
        since_ = now_ms;
    }
    if (!shown_.text.empty()) return shown_;
    if (!standing_.text.empty() && !standing_hidden_) return standing_;
    return Notice();
}

} // namespace vhs
