# Reticulum: decisions recorded with the code

The owner's decisions and the worker's calls that the code follows, newest first. The study and the earlier decisions are
in the launcher repository's report 057.

## 0.3.7 first publish: board test outcomes (2026-12-02)

The package that is published (arm64 `86e9630130703fc40966d7ef50ec8a5d7aa3288045e2f74ec9a1b78a44cc90fa`, amd64
`8c4fc71f5c6639be7f524a2e35adae8b3a615c0a4c02cfedfdb29e7221fda28e`, as in `SHA256SUMS`) was tested on three boards, all **PASS**:

| Board | Screen | How | Result |
|---|---|---|---|
| Raspberry Pi deck (seveninch) | 800x480 | physical keyboard only; touch was not tested here | PASS (the final build was checked again) |
| Orange Pi Zero 2 W | 480x320 | keyboard and touch; C8 (small screens and the keyboard) run here | PASS |
| HackBerry | 720x720 | keyboard rule forced; C8 run here | PASS |

Two findings of the board rounds were fixed before the publish: Retry unreachable by Tab (Tab now moves along the key chain)
and the focus staying on Send after a send (it returns to the field). The Orange Pi's one-time sight of the focus ring on
*Delete* in the *Delete conversation* question could not be reproduced by keys (the scene `dialogs` checks that every question
opens on Cancel).

Limits that stay documented: a LoRa radio (RNode) is not tested over the air; nothing was measured on a Pi Zero 2 W; the first
message after a connection is switched off and on can arrive late or need Retry; another program that runs the connections can
refuse a change; a connection stored as on whose error the start-up check cannot know is left off at the next start; the
restart path (exit status 75) was tested only with a stand-in; touch was not tested on the 800x480 deck.

## Icon: the placeholder triangle stays for the first version (owner, 2026-12-01)

The owner was asked: "The Reticulum icon is a placeholder triangle that the QA warns is small and close in colour to
other tiles. This is a warning, not a blocker. Keep it for the first version?" The owner chose **"Keep for now"**. The
design QA reports the icon's warning as accepted.

## Layout drafts for the 0.3.7 design QA fixes approved (owner, 2026-12-01)

The owner approved the layout drafts for what the design QA of 0.3.7 found: the conversation's options button moves out of
the header to a round three-dots button left of the message field (the titles get the whole header), shorter page titles,
row labels and connection kind names, *Failed, no answer*, the *Connections* row of a blocked conversation drawn with the
toolkit's chevron, *Nothing plugged in*, the shorter name hint, a latest-message line of exactly one line, and contact rows
that keep the name readable by shortening the state first.

Worker's calls inside that approval, open for the owner to change: a contact row's shorter state words are *5 min ago*,
*just now* and *not heard* (the state is left out when even these leave no room for the name; a count of new messages
always stays); the form label *Group address type* is now *Group*.

## Shorter words for the design QA's cut labels (worker's calls under the owner's approval of shorter wording, 2026-12-01)

The owner approved shorter wording where a label was cut at a supported size. These are the words I chose; each is open for
the owner to change.

- Option labels: *Airtime limit, short* -> **Airtime limit** (and *Airtime limit, long* -> **Long airtime limit**, so that the two
  stay apart), *Use only these devices* -> **Only devices**, *Let others connect* -> **Connectable**, *Block fast
  flapping* -> **Block flapping**, *Bootstrap only* -> **Bootstrap**, *Listen address* -> **Listen at**, *Command* ->
  **Program**, *Transmit power* -> **Power** (its value, *10 dBm*, was cut to *10 ...*).
- Page titles: *New message* (the page that chooses who to write to) -> **Message**; the kind *Program pipe* -> **Pipe**
  (also the name a new one is suggested with); the default name of an incoming server is **My server** (it was *Internet
  server* in the scenes).
- *Failed, sending was off* in the Messages list -> **Failed, sending off**.
- Rows with little room: a state shortens in three steps and is never left out (see "Short words" below); Home's *Status* row says *N this hour* and *Settings*
  says *on* / *off*; the *Keyboard* row says *when you type* / *connected*; *My address* shows its short form only where it fits.
- The counter in the message field (*287 left*) is not shown while the field is empty and its room would cut the placeholder
  *Message* (it comes with the first character).

## Connection rows keep a state word: "Short words" (owner, 2026-12-02)

After the design QA's third run, a connection row at 480x480 and 480x640 dropped its state word entirely, so *problem* looked
like nothing. The owner chose **Short words**: a short fixed vocabulary that fits even on narrow rows, and the **name**
shortens with dots instead, so a row never shows a state-less status.

How it is done (connection rows, Home's *Connections* row, the Status page, the *Connections* row of a blocked conversation
and of the blocked Announce page): full state, then the same without "on, ", then the short word, and only then the name
shortens with dots. Worker's calls inside that choice, open to change: the short words are *listen* (listening only), *send*
(sending allowed), *offline* (on but not connected), *on*, *off* and *problem*; *set by hand* becomes *on* / *off*; Home's
*Connections* row says *listen*, *send* or *off*. Where even the short word leaves the fixed word *Connections* no room, the
word still shows and the label gives way.

## Questions open on Cancel (owner, phase 2, late November 2026)

A question that deletes something or lets the deck send opens with the focus on **Cancel**: Enter alone cancels. It is the
documented exception to "Enter is the primary button" in the apps repository's
[`docs/APP-GUIDELINES.md`](../../../docs/APP-GUIDELINES.md) (the *Dialogs* row of "Touch and keyboard: both complete",
about line 211), decided by the owner during phase 2.
