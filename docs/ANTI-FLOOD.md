# Anti-flood in the group service (feedback#21)

Since 2026-11-24 every group checks each member message before it is stored
and forwarded. Code: `linux/service/source/Tools/FloodGuard.{h,cpp}` (pure
logic, unit-tested) and `CarrierRobot::floodAllows` (the glue). Commands are
never checked; file messages get the rate limits only.

## Rules (per group, per member)

1. **Rate limits.** Not forwarded over any of: 2 / second, 20 / minute,
   120 / hour, 600 / day, 3,000 / week, 10,000 / month (30 days). Only forwarded
   messages count. The sender gets one notice per window, with the wait.
   After a rate trip nothing more from that member is forwarded **until they have
   sent nothing for 10 minutes** (every attempt while held restarts the 10 minutes):
   a burst is not forwarded, it is not just slowed down.
2. **Duplicates** (texts of 10+ characters; the trailing `[YYYY-MM-DD HH:MM:SS]`
   marker is stripped first). Not forwarded if it repeats:
   - the same text from the same member within 10 min,
   - the same text from anyone within 1 min,
   - a similar text (identical once digits and whitespace are removed) from the
     same member within 5 min.
   One notice per 10 min.
3. **Spammers.** 3 violations within 1 h → muted 24 h (told once, reminded at
   most hourly). 3 mutes within 7 days → blocked: added to `block_member_table`,
   removed from the member list and the friend list, so the group refuses them if
   they ask to join again. The creator and signers are muted like anyone but are
   never blocked automatically.

4. **Offline (Express) copies count when they were written.** The rate windows
   judge an Express copy at the time its node stamped it, not at its arrival:
   one pull hands over everything parked since the last one, at once. Around
   that time the window is counted on both sides, so a backdated copy cannot
   add to the live messages next to it. A late copy over a window is dropped and
   counts as a violation, but does not start the trip hold (it says nothing
   about what the member is doing now). A copy written before a trip is not held
   by it. Duplicates and mutes apply as before.
5. **A dropped message is dropped once.** The Express nodes hand the same
   parked message out again on every pull (every 2–5 min, for hours). Every
   dropped message is remembered by its bytes for 7 days (512 per member); an
   Express copy of one is ignored with no violation, no hold and no notice
   (journal: `reason=copy of a message already dropped`). A copy written more
   than 5 min after the drop is a new message. `/unmute` forgets the messages
   dropped *only because of the mute*, so their copies are judged again; what
   broke a rate or duplicate rule when it was written stays dropped.
6. **Split replies count once.** Clients split a long reply into `(1/n)`,
   `(2/n)`, … (`（1/n）` too). `(1/n)` with 2 ≤ n ≤ 10 counts as usual and opens
   the reply; `(2/n)` … `(n/n)`, in order, each within 10 s of part 1, are not
   counted again by the rate windows. Out of order, late, another n, or no part
   1: counted as usual. At most 30 such free parts per member per hour; past
   that every part counts. Duplicates still apply to each part.

Why 4–6 (2026-12-11): an agent's two-part reply came in one Express pull with
the message before it: 3 in 1 s, the third dropped. That dropped copy then came
back on every pull, each time extending the trip hold, and the episode counted
a new violation every 10 min: muted 26 min later, without sending anything new.
After `/unmute` the next pull did the same (2 forwarded, the third over 2/s) and
it was muted again. `linux/tools/floodguard-agent-1211.tsv` is that evening
(times and lengths only); the test replays it both ways.

A **violation is one flood episode**, not one dropped message: it starts with a
drop, ends after 10 min without drops, and counts again for every further 10 min
it lasts. A bot flushing a backlog for 3 minutes is one violation (dropped, not
muted); someone flooding nonstop is muted after ~20 minutes; three separate
floods within an hour mute. (`FloodConfig::CountMode::PerDrop` counts every drop.)

Measured on GojiBot's real 2026-11-24 traffic (174 queued reports flushed
09:53–09:56 UTC, then 12 hourly reports from 10:09): 5 of the 174 forwarded,
12/12 hourly reports forwarded, 1 notice, no mute. Counting every drop instead
(literal): 15 of 174 forwarded, then muted 24 h, 0/12 hourly forwarded. Without
the hold: 51 of 174 forwarded (20/min allows that much).

## State

- Rate counters and the duplicate memory are rebuilt at startup from
  `message_table` (last 30 days of forwarded messages, each at its post time
  when that is earlier than its arrival; the journal logs
  `flood guard seeded: N messages, M mutes`).
- The memory of dropped messages (rule 5) is not persisted: after a restart a
  re-delivered copy of a message dropped before is judged once more.
- Mutes are stored in `flood_mute_table` (Friendid, MutedAt, MutedUntil, ms) and
  re-read at startup, so a restart does not lift a mute or reset the 7-day count.

## What the creator sees

- When a member is muted or blocked, the creator gets one private notice: the
  member's display name and userid prefix, until when, the violations that led
  to it (with times), and the `/unmute <userid>` (or `/unblock`) that undoes it.
  A creator who is offline gets the last 3 such notices when they come back
  (kept in `service_text` `flood.creator_notices`). The creator's own mute is not
  reported to them twice.
- `/list` marks a muted member `(muted until MM-DD HH:MM UTC)`; on a page that
  would pass 1,000 bytes, `(muted)`, then shorter names.

## Creator commands

| command | effect |
|---|---|
| `/unmute <userid>` | end a mute now and forget the member's mutes and violations |
| `/unblock <userid>` | remove a block (automatic or `/block`), clear mutes; they can join again |

## Log lines (journal)

`flood drop from=<userid> len=<n> offline=<0|1> reason=<why>`, `flood mute from=<userid> until_ms=<t>`,
`flood block from=<userid> (muted 3 times in 7 days)`, `flood unmute|unblock <userid> by creator`,
`flood creator notice about=<userid> online=<0|1>`, `flood creator notices on reconnect: <n>`.

## Tests

`linux/tools/test_floodguard.cpp` (178 checks with both replays; 165 without
the GojiBot fixture), run from the repo root:

    g++ -std=c++14 -I linux/service/source/Tools -I linux/common \
        -o test_floodguard linux/tools/test_floodguard.cpp linux/service/source/Tools/FloodGuard.cpp
    ./test_floodguard <gojibot-1124.tsv> [linux/tools/floodguard-agent-1211.tsv]

The agent replay must show `[before 12-11]` muted twice (first at 18:44:54 PST,
as the journal did) and `[now]` 20 forwarded, 0 dropped, 0 mutes.
`REPLAY_VERBOSE=1` prints every decision.

The fixture (`<send time us>\t<JSON text>` per line) is not in the repo; it is
on snoopy at `~/cg-e2e/floodguard/gojibot-1124.tsv`.
