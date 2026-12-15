# BuzzAir 🐝 — Integration with Brian Cunningham's game system

> **Update Dec 4, 2026:** the integration route is now BuzzAirHive —
> it replaces the Buzz Pico on the Pi's USB and speaks
> its serial protocol, so no new adapter (`buzzairInput.ts`) is needed
> on Brian's side. See `docs/buzzair-hive.md`. The review of Brian's
> system below is still accurate. Superseded and kept for the record:
> "Recommended integration (v1)", item (3) of the "Top 3 for Dave",
> and the "Integration checklist" (they describe the dropped adapter
> design: `buzzairInput.ts`, a WS client, reachability from the VPS).

Source: code review of Brian Cunningham's public repo
`brianncunningham/game-show` (branch `master`, commit
`0dc27d3a12ec721a9940cc6b2106794d24ff8437`, 353 commits, reviewed
Dec 3, 2026). Only what was in that review is included here — no
invented details about Brian's code. Brian is the game-system
creator / customer: his system is the sophisticated client/server
software on tablet + TV web app that BuzzAir must plug into.

## What Brian's system is

A three-game live game-show app ("Name That Tune" is the main mode;
Survey Says and "TTOTO" are the other two), built for a friendly /
private live show, not a commercial product.

- **Stack:** React 18 + MUI + Vite 5 + TypeScript frontend; Express 4
  + `ws` 8 backend, single Node process on port 3001
  (`server/src/index.ts`). State is in-memory singletons persisted
  to JSON files — no database. Game content (playlists, questions)
  lives in Google Sheets, edited via Apps Script.
  Music playback is Spotify Web API from the host tablet (PKCE,
  token in `localStorage`).
- **Topology:** one server process serves the frontend and all APIs.
  It normally runs on a VPS reached over Tailscale. The host uses
  `/host` on a tablet; the audience board is `/show` on a TV
  (HDMI/screenshare); setup is `/gameadmin`.
- **Buzzers today are NOT RJ45 and NOT wireless.** They are wired
  push-buttons on GPIO pins GP0–GP19 of a Raspberry Pi Pico 2 WH
  ("Buzz Pico", `pico/buzz_pico/main.py`), which sends
  `{"controllerId":"1"}` JSON lines over USB serial to a Raspberry
  Pi running the server (`server/src/shared/buzzer/inputs/hardwareInput.ts`).
  The RJ45 cables are the customer's existing hand-controller
  housings — there is no RJ45 anywhere in Brian's repo. A second
  Pico ("LED Pico", `pico/led_pico/main.py`) drives 20 wand LEDs,
  and the Buzz Pico itself drives a separate 320-LED WS2812
  perimeter strip on GP20. That strip is a distinct show element
  BuzzAir does not replace.
- **Round, end-to-end (Name That Tune):** host tablet picks a song →
  frontend calls `POST /api/buzzer/open-window` then `/arm-window`
  (`src/features/buzzer/buzzerApi.ts`; window IDs look like
  `song-{questionId}-{songIndex}-steal-{n}`) → a player presses a
  wired button → Pico → USB serial → `judgeController.receiveBuzz(controllerId)`
  → judge emits `BUZZ_ACCEPTED` on `/ws/buzzer` → the **tablet
  frontend** (`src/features/buzzer/useBuzzerJudge.ts`) receives it
  and POSTs `/api/game-show/buzz/controller/:controllerId` → server
  maps controller → team and broadcasts full game state on
  `/ws/game-show` → TV board and tablet update; the host's Spotify
  pauses. Wrong answer → steal window opens with only the
  non-failed teams eligible and `earlyBuzzPenalty: true`.
- **Survey Says / TTOTO differ:** they don't use the tablet frontend
  as judge client. Their server routes subscribe to judge events
  directly, and when the judge lives on a remote Pi (`JUDGE_URL`
  set), a server-side "PiSniffer" WebSocket dispatches
  `BUZZ_ACCEPTED` into their game logic (`server/src/index.ts`).

## Strengths relevant to BuzzAir

- The judge is cleanly separated from game rules
  (`docs/buzzer-architecture.md`; `server/src/shared/buzzer/judgeController.ts`):
  the judge owns only window state and first-press-wins; the app
  owns eligibility, teams, scoring. That is exactly the seam
  BuzzAir needs.
- There is already a judge-remoting seam: `JUDGE_URL` env makes the
  VPS proxy `/api/buzzer` and `/ws/buzzer` to a remote judge over
  HTTP/WS, with a 5 s ping / 10 s pong zombie-connection killer and
  a PiSniffer that reconnects in 3 s. Someone already solved
  "judge lives on another box".
- The window protocol is documented and typed
  (`server/src/shared/buzzer/types.ts`, `docs/buzzer-protocol.md`):
  `OPEN_WINDOW / ARM_WINDOW / CLOSE_WINDOW / RESET` in,
  `READY / WINDOW_STATE / BUZZ_RECEIVED / BUZZ_EARLY / BUZZ_ACCEPTED /
  BUZZ_REJECTED / WINDOW_CLOSED / TEAM_FAILED / RESET` out, envelope
  `{type, timestamp, payload}`.

## What Brian's system already expects from a judge

- HTTP `POST /api/buzzer/open-window {windowId, eligibleControllers:
  string[], earlyBuzzPenalty: boolean, isSteal?}` → returns
  `{windowId, windowState}`; `/arm-window`, `/close-window`,
  `/reset`, `GET /state` (`server/src/shared/buzzer/buzzerRoutes.ts`).
  `eligibleControllers: []` means *all* controllers eligible.
- WS `/ws/buzzer` emitting the v2 events above; `BUZZ_ACCEPTED`
  payload is exactly `{windowId, controllerId, elapsedMs}`.
  Extra fields (rank, `delta_ms`) would be ignored by today's
  frontend, which reads only `controllerId` — so BuzzAir can
  attach ranking data without breaking Brian.
- **Player IDs are small strings `"1"`–`"20"`, not MACs.** They are
  assigned sequentially across teams in roster order by
  `buildControllerAssignments` in `server/src/modes/nameThatTune/store.ts`
  — i.e. they are rebuilt from the team roster at game setup, so a
  MAC→`"1"`–`"20"` mapping is **per-show, not permanent**. Survey
  Says in hardware-team mode instead uses
  `teams[Number(controllerId)-1]`.
- **Colors are per-team and per-state.** Wand LEDs: dim white idle,
  blue armed, green winner, orange not-winner, red penalty, purple
  team-failed. Team colors: team-a cyan `[0,255,100]`, team-b
  orange `[255,60,0]`, team-c purple `[80,0,255]`, team-d pink
  `[255,0,40]` (`hardwareInput.ts`). `BUZZ_ACCEPTED` also carries
  an injected `teamColor` to the Pico.
- **Window IDs are opaque strings the judge must echo back**
  (`song-…-steal-{n}` for NTT, `ss-faceoff` / `ss-wand-test` for
  Survey Says, `ttoto-*` for TTOTO — the PiSniffer routes on those
  prefixes).

## Recommended integration (v1, superseded Dec 4): BuzzAirHive as ordered input adapter

Brian's judge stays authoritative. New file
`server/src/shared/buzzer/inputs/buzzairInput.ts` (same pattern as
`hardwareInput.ts` / `simulationInput.ts`), enabled by env like
`HARDWARE_INPUT=1`, that receives presses from the BuzzAirHive
(WS or HTTP) and calls `judgeController.receiveBuzz(controllerId)` —
**after** running the same clock-vote routing
`hardwareInput.ts:199-231` does, and translating MAC→controllerId
via a per-show map. BuzzAirHive does its 15 ms collection and
delivers presses in ranked order (winner first); Brian's judge
locking on the first arrival then agrees with BuzzAir's ranking.
BuzzAirHive also subscribes to Brian's `/ws/buzzer` `WINDOW_STATE`
events to drive controller LEDs (armed→blue, winner→green, etc.).

**Do not do the apparently-clean alternative for v1** (point
`JUDGE_URL` at the BuzzAirHive so it *becomes* the judge): it
breaks the NTT clock feature, because clock-vote routing lives only
in `hardwareInput.ts` (presses during the guessing phase from
non-guessing teams are diverted to `gameShowStore.clockVote`
*before* reaching the judge). If presses go straight to a BuzzAir
judge, clock votes arrive as buzzes against a LOCKED window and are
rejected — the clock never fires. It also orphans the 320-LED
strip, which is driven by the Buzz Pico from judge events forwarded
over serial. A judge-swap is viable later only if Brian moves clock
routing out of the hardware adapter and someone takes over the strip.

**What changes on whose side:**

- *Dave's side:* BuzzAirHive needs a press-delivery channel to
  Brian's server (WS recommended, with reconnect), a per-show
  MAC→controllerId map (ideally ingested from Brian's
  `controllerAssignments`, not hand-typed), LED-color commands
  driven from `WINDOW_STATE` / `BUZZ_ACCEPTED` / `BUZZ_EARLY` /
  `TEAM_FAILED`, and it must forward **all** presses, not just the
  winner (clock votes are loser presses). No change to BuzzAir's
  ESP-NOW / fairness core.
- *Brian's side:* one new input adapter file (~100 lines, mirroring
  `hardwareInput.ts`), an env flag, and the per-show controller map
  export. No changes to the tablet frontend, the judge, or any game
  mode — provided Dave speaks the existing v2 protocol. LED effects
  (`POST /api/buzzer/led-effect`) are a separate question: their
  params are arbitrary and mostly perimeter-strip effects (marquee,
  rainbow, clock bar) that don't map to a single RGB LED — agree
  the inventory before promising them.

## Bugs / fragile spots in Brian's code (seen in the review)

> The current, checked list (with fixes and suggested PRs) is
> [game-show-findings.md](game-show-findings.md). This section is the
> Dec 3 review as written.

1. **Silent loss of buzzes.** `useBuzzerJudge.ts`: `socket.onerror`
   only logs "will not reconnect automatically". `buzzerApi.ts`:
   `openWindow` / `armWindow` never check `response.ok` — if open
   fails (Pi judge down → proxy 502), arm still fires against a
   stale/mismatched window, `armWindow` no-ops with a console
   warning, the round never arms, and the host sees no error.
2. **Accepted buzz can be recorded by the judge but lost by the
   game.** `useBuzzerJudge.ts`: on `BUZZ_ACCEPTED` it POSTs
   `/buzz/controller/:id`; on failure it only `console.warn`s and
   never calls `onBuzzAccepted` (Spotify keeps playing). The judge
   is already LOCKED, so there is no retry — the round is stuck
   with a winner the game doesn't know about.
3. **Early-buzz penalty misfires for the normal initial window.**
   `judgeController.ts`: the top eligibility check passes when
   `eligibleControllers` is empty (all eligible — the standard
   initial window), then the inner check rejects the early buzzer
   as `INELIGIBLE` — no `BUZZ_EARLY` is emitted, no penalty
   recorded. The penalty only works for steal windows.
4. **No auth on anything, network assumed friendly.**
   `app.use(cors({origin:'*'}))`; every POST is unauthenticated,
   including `POST /api/buzzer/simulate/:controllerId` (inject a
   winning buzz), `POST /api/buzzer/led-effect`, `PATCH
   /api/game-show/state`, and `/reset` / `/scores/reset` /
   `/game/end`. Fine on a private Tailscale network; dangerous the
   moment the VPS port is reachable any other way. No secrets were
   found hardcoded — Spotify uses PKCE — but `game-state.json`
   (real player names, incl. children) is committed to this public
   repo despite being in `.gitignore`.
5. **Spotify token refresh is broken** (dead, wrong code):
   `refreshToken()` posts `grant_type=client_credentials` with an
   `access_token` parameter — not a valid refresh flow — and the
   function is never called. The Spotify session silently dies
   after ~1 h and the host must re-login mid-show.
6. **Off-by-N controller caps.** The Pico watches 20 buttons
   (GP0–GP19) and `game-state.json` shows controllers up to `"17"`,
   but the failed-controllers computation hardcodes 15
   (`hardwareInput.ts:283`). Controllers 16–20 can never be marked
   failed/red. BuzzAir's 16-controller fleet fits, but a
   20-controller show would hit this.
7. **LED Pico wiring/protocol mismatch — confirm with Brian, likely
   legacy.** `pico/led_pico/main.py` says it receives judge events
   from the Buzz Pico over UART, "Buzz Pico GP20 TX" — but GP20 on
   the Buzz Pico is the WS2812 strip data pin, and `buzz_pico/main.py`
   contains no UART send.
8. **Blocking LED effects stall button polling.**
   `pico/buzz_pico/main.py`: `effect_flash` blocks on `sleep_ms`
   while flashing, so buttons aren't polled and serial isn't read
   during effects; a held button re-sends every >50 ms, flooding
   the judge with `BUZZ_RECEIVED` + rejects.
9. **No tests, no CI.** No test script or test files were seen;
   `package.json` scripts are dev/build only.

## Fairness gap vs BuzzAir (the selling point)

Brian's fairness is "first packet to arrive at the server wins",
full stop. `receiveBuzz` locks on the first ARMED press and
`elapsedMs` is `Date.now() - armedAt` — a server clock reading,
not a hardware timestamp. The Pico sends no timestamp at all, and
adds its own 10 ms poll loop + 50 ms debounce + USB-serial latency
before the server even sees the press. There is no collection
window, no ranking, no tie-break. Two presses 5 ms apart are
decided by Pico polling order and USB jitter.

Other weaknesses: one judge, one window, in memory only (a server
restart mid-show loses the window; game state survives in
`game-state.json`, judge state does not); the NTT buzz path depends
on the host tablet's browser staying connected (if that socket
drops, buzzes are silently lost); two sources of truth for buzzer
types (`server/src/shared/buzzer/types.ts` is a manual copy of
`shared/buzzer/types.ts`, "keep in sync manually", and the root
copy is still the stale v1); team colors are hardcoded in three
spots that "must match".

## Verdict (from the review)

A polished, working prototype — good enough for a friendly live
show with an operator in the room, not production-hardened. The
game logic, the judge/app split, and the docs are genuinely
thoughtful (353 commits, three game modes, steal/clock/penalty
rules, undo, saves). But fairness is arrival-order, the buzz path
can silently drop a round's deciding press with no UI signal,
there is no auth, and the judge doesn't survive a restart. For a
private party where Brian is standing next to the tablet with a
manual-buzzer fallback (`buzzerMode: 'manual'` exists precisely
for this), that's acceptable. For a paying audience where a wrong
winner is a dispute, it isn't — and that is exactly where BuzzAir's
ranked 15 ms window is the upgrade worth selling.

**Top 3 for Brian to fix first:** (1) reconnect + response checking
on the buzzer path and a visible "judge disconnected" state on the
host tablet; (2) fix the early-buzz penalty for empty eligible
lists and gate the dangerous endpoints; (3) make the judge survive
restarts and fix Spotify refresh.

**Top 3 for Dave to confirm with Brian before building against
it:** (1) controller-ID mapping — who owns the MAC→`"1"`–`"20"`
map, and is it rebuilt from the roster every show? Also confirm
max controller count (Pico does 20, failed-list caps at 15).
(2) Clock votes + LED strip — confirm BuzzAir must forward *all*
presses, and who drives the 320-LED perimeter strip if the Buzz
Pico goes away, plus which `led-effect`s are actually used in a
show vs diagnostics. (3) Integration shape + reachability — agree
the v1 shape (BuzzAirHive as ordered input adapter, Brian's judge
stays authoritative — *not* a `JUDGE_URL` judge swap), and confirm
the BuzzAirHive will be reachable from Brian's VPS over
Tailscale/LAN with a stable address.

## Integration checklist (superseded Dec 4)

- [ ] New `server/src/shared/buzzer/inputs/buzzairInput.ts`: WS client to BuzzAirHive, reconnect with backoff, calls `judgeController.receiveBuzz()` + clock-vote routing from `hardwareInput.ts:199-231`
- [ ] Per-show MAC→controllerId `"1"`–`"20"` map, sourced from Brian's `controllerAssignments` (rebuild per roster); verify against `ss-faceoff` / `ttoto-*` window handling
- [ ] BuzzAirHive delivers **all** presses in ranked order after its 15 ms window (winner first); losers must still arrive (clock votes, `BUZZ_RECEIVED` log)
- [ ] BuzzAirHive subscribes to Brian's `/ws/buzzer`; maps `WINDOW_STATE` / `BUZZ_ACCEPTED` / `BUZZ_EARLY` / `TEAM_FAILED` / `RESET` → controller RGB (blue armed / green winner / orange not-winner / red penalty / purple team-failed / dim-white idle) using team colors from `hardwareInput.ts:42-52`
- [ ] `BUZZ_ACCEPTED` emitted with `{windowId, controllerId, elapsedMs}` plus optional `rank` / `delta_ms` (backwards-compatible — Brian reads only `controllerId`)
- [ ] Window IDs treated as opaque strings and echoed verbatim (`song-…-steal-{n}`, `ss-*`, `ttoto-*`)
- [ ] Decide LED-effect inventory (`led-test` / `led-effect` / `led-pixel`) — most are strip effects, not wand effects
- [ ] Decide who drives the 320-LED perimeter strip if the Buzz Pico is retired; resolve the LED Pico UART/GP20 mismatch with Brian
- [ ] Bench test the failure modes, not just the happy path: kill the BuzzAirHive link mid-round, kill the tablet WS, early-buzz in an initial window, two presses <15 ms apart, clock vote during guessing phase
- [ ] Confirm network path: BuzzAirHive reachable from Brian's VPS (Tailscale), port/firewall, and what happens on `JUDGE_URL`-style proxy 502s
