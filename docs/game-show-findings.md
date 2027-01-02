# Findings and recommendations for Brian's game-show code

This is the single list of everything BuzzAir has found in
`brianncunningham/game-show`: bugs, quirks, risks and suggested fixes.
Each item was checked against his `master` at `a7c91f3` (Dec 15, 2026).
His code has not changed since the Dec 3 review (`0dc27d3`) apart from
our `buzzair/relay` folder, so every earlier finding still applies.

Sources:

- the Dec 3 code review ([brian-integration.md](brian-integration.md));
- the Bridge judge port ([hive-bridge.md](hive-bridge.md));
- the Dec 14–15 VPS tests
  ([2026-12-14](test-reports/2026-12-14-vps-relay.md),
  [2026-12-15](test-reports/2026-12-15-vps-e2e-suite.md)).

New findings go here. Other docs link here and don't keep their own
copies.

**The Bridge copies his judge exactly.** `src/hive_bridge/judge.cpp`
ports `server/src/shared/buzzer/judgeController.ts`, quirks included, and
parity tests check that they agree. A change to his judge (items 2 and 3)
therefore needs the same change in BuzzAir, and a parity rerun
(`tools/judge_relay/parity_test.mjs`, no board needed, and `chain_test.mjs`
for the whole chain).

## Summary

| # | Finding | Where | Severity | PR to Brian? |
| --- | --- | --- | --- | --- |
| 1 | Proxy hangs on a buzzer POST with an empty `{}` body, and has no timeout | `server/src/index.ts` | Medium | **Merged** ([game-show #8](https://github.com/brianncunningham/game-show/pull/8)) |
| 2 | Early-buzz penalty never fires when everyone is eligible | `judgeController.ts` | Medium | **Opened** ([game-show #10](https://github.com/brianncunningham/game-show/pull/10), draft) + Bridge fw 1.2.5 + buzzer hub |
| 3 | If every listed player buzzes early, the list empties, which means "everyone" | `judgeController.ts` | Low–medium | **Opened**, same PR as 2 |
| 4 | Buzzer socket never reconnects; failed calls are ignored, so a round can silently not arm | `src/features/buzzer/useBuzzerJudge.ts`, `buzzerApi.ts` | High (show day) | **Merged** ([game-show #9](https://github.com/brianncunningham/game-show/pull/9)) |
| 5 | A winning buzz can be lost if the game's `/buzz/controller` call fails | `useBuzzerJudge.ts` | High (show day) | **Merged**, same PR as 4 |
| 6 | No auth, CORS `*`, and port 3001 is now on the public internet | `server/src/index.ts`, all routes | High (exposure) | Discuss first |
| 7 | `game-state.json` with real player names (including children) is committed in a public repo | repo root | Privacy | Suggest; Brian's call |
| 8 | Failed-controller list hardcoded to 15 | `server/src/shared/buzzer/inputs/hardwareInput.ts:150` | Low | Optional, tiny |
| 9 | Spotify token refresh is broken and never called | `src/features/spotify/useSpotify.ts:65` | Medium (long shows) | Optional, needs Spotify testing |
| 10 | Judge state is in memory only: a server restart mid-round loses the window | `judgeController.ts` | Low | No: design choice |
| 11 | Buzz Pico effects block button polling; LED Pico UART wiring doesn't match | `pico/` | Low | No: retired by BuzzAir |
| 12 | No tests, no CI | repo | Low | No: suggest only |
| 13 | VPS setup is temporary: relay in tmux, `JUDGE_URL` not `pm2 save`d, plain `ws://` | VPS operations | Medium | No: handoff sent (TLS deferred) |

## Details

### 1. Proxy hangs on an empty JSON body, and has no timeout

`server/src/index.ts`, the `/api/buzzer` proxy when `JUDGE_URL` is set.
`express.json()` has already read the request stream. If the parsed body
is empty (`{}`), the proxy falls through to `req.pipe(proxy)`. That stream
is finished, so nothing is written and `proxy.end()` is never called.
The original `content-length` header is forwarded too, so the judge (Pi
or relay) waits for a body that never comes. The request hangs, and there
is no timeout on `httpRequest`.

His pages send no body for those calls, so it hasn't bitten. But any
client that sends `{}` (curl, a tool, a future page) hangs the request.

**Fix:** when Express parsed a JSON body, always forward
`JSON.stringify(req.body)` with its own `content-length`, even for `{}`.
Pipe only when nothing was parsed. Add `proxy.setTimeout(5000, …)` that
answers 504.

### 2. Early-buzz penalty never fires when everyone is eligible

`judgeController.ts` `receiveBuzz`. In `WAITING` with
`earlyBuzzPenalty`, it checks `eligibleControllers.includes(id)`. When the
list is empty (meaning everyone, the normal first window), that check
fails, so the press is rejected `INELIGIBLE`. No `BUZZ_EARLY` is sent and
no penalty is recorded. The penalty only works when a list is given,
e.g. steal windows.

**Seen on real hardware (Dec 15, round B):** controller 4 buzzed early
into an everyone-eligible window with the penalty on. His VPS game logged
`BUZZ_REJECTED INELIGIBLE`. With a list (rounds C and D),
`BUZZ_EARLY` fired as designed.

**Fix:** when the penalty is on and the list is empty, expand it to the
full roster at `open-window` (or the first early buzz), then remove the
early buzzer.

### 3. Everyone buzzing early re-opens the round to everyone

Same code. Each early buzzer is removed from `eligibleControllers`. If
every listed player buzzes early, the list becomes empty, and empty means
"everyone". Arming then accepts anyone, including the penalised players.

**Fix:** keep "everyone" and "no one left" apart, e.g. an explicit
`allEligible` flag, or a separate `lockedOut` set checked before the list.
Fix together with 2.

### 4. Buzzer socket never reconnects; failed calls are ignored

`useBuzzerJudge.ts`: `socket.onerror` logs "will not reconnect
automatically", and there is no reconnect. `buzzerApi.ts`: `openWindow` /
`armWindow` don't check `response.ok`. If the judge is down (Pi off,
Bridge offline: the relay answers 503), open fails, arm still fires, the
round never arms, and the host sees nothing.

This matters more now. The judge is at the end of Wi-Fi + internet + a
relay, so short drops will happen. In the Dec 15 drop test the game's
buzzer socket was closed by the relay each time.

**Fix:**
- reconnect with backoff;
- check `response.ok` and show it in the UI;
- a visible "judge disconnected" state on the host tablet.

### 5. A winning buzz can be lost by the game

`useBuzzerJudge.ts`: on `BUZZ_ACCEPTED` it POSTs
`/buzz/controller/:id`. If that fails it only `console.warn`s, and
`onBuzzAccepted` is not called. The judge is already `LOCKED`, so the
round is stuck with a winner the game doesn't know. The host's tablet
browser is part of the path, so a sleeping or reloaded tablet drops it.

**Fix:** retry the POST a few times. On final failure, show the winner
and a "record it" button. Longer term, let the server take
`BUZZ_ACCEPTED` straight from the judge rather than via the tablet.

### 6. No auth, and port 3001 is public

`app.use(cors({ origin: '*' }))`, and no POST is authenticated. Port 3001
on the VPS answers from the internet (checked Dec 15). Anyone who finds it
can:

- `POST /api/buzzer/simulate/:id` to inject a winning buzz;
- reset the game or scores;
- fire LED effects;
- `PATCH /api/game-show/state`.

This was already true before BuzzAir. The relay (port 3003) has a token;
the game itself does not.

**Recommendation:** decide with Brian. The options, cheapest first:
- bind 3001 to localhost or Tailscale, with his reverse proxy in front;
- a shared host token on mutating routes;
- disable `/simulate` unless a dev flag is set.

### 7. Real player names in a public repo

`game-state.json` is tracked (`git ls-files`) although it is in
`.gitignore`, and it holds real player names, including children's.

**Suggestion:** `git rm --cached game-state.json` and commit. Older
commits still hold it; only a history rewrite removes it, which is
Brian's call. (The names are not copied here.)

### 8. Failed-controller list capped at 15

`hardwareInput.ts:150` builds the failed list from
`Array.from({ length: 15 })`. The Pico reads 20 buttons, and saves show
ids above 15. Controllers 16–20 can never be marked failed. BuzzAir's
fleet (10 controllers) fits, and the Bridge does its own mapping
(`HIVE_LABELS`), so this only affects his Pi + Pico path.

**Fix:** derive it from the roster or a `MAX_CONTROLLERS` constant.

### 9. Spotify refresh is broken

`useSpotify.ts:65` `refreshToken()` posts
`grant_type=client_credentials` with an access token, which is not a
refresh flow. It is never called. The Spotify session dies after about an
hour, and the host has to log in again mid-show.

**Fix:** a PKCE refresh (`grant_type=refresh_token`, `client_id`,
`refresh_token`), scheduled before expiry. Needs testing against his
Spotify app.

### 10. Judge state doesn't survive a restart

One window, in memory. A server restart mid-round loses it. With the
Bridge this is better: the judge runs on the Bridge, so a game-server
restart no longer loses the window. The relay keeps the last state for
`GET /state`. Nothing to fix on his side now.

### 11. Pico code (retired by BuzzAir)

`pico/buzz_pico/main.py` `effect_flash` blocks on `sleep_ms`, so buttons
and serial wait during effects. A held button re-sends and floods the
judge. `pico/led_pico/main.py` expects UART from Buzz Pico GP20, which
is the LED data pin, and `buzz_pico` sends no UART. This only matters if
his Pico stays in use.

### 12. No tests, no CI

No test files, and `package.json` has dev/build scripts only.
`buzzair/relay` brings the first tests near his code, but they live in
BuzzAir. A judge unit test (items 2 and 3) would be a natural first one.

### 13. VPS operations (from Dec 14)

- **Temporary setup:** the relay runs in tmux and `JUDGE_URL` was not
  `pm2 save`d, so a reboot quietly puts the game back on the Pi.
- **Token sent in the clear:** the relay uses plain `ws://`, so the token
  crosses the internet unencrypted. TLS is deferred by Dave's choice
  (Dec 14).
- **Stale copy in game-show:** `buzzair/relay` there is the pre-TLS
  copy, and its README still describes Tailscale Funnel.
- **Handoff sent:** the steps are in the Devin handoff emailed to Brian on
  Dec 15.

## Suggested PRs to Brian, in order

**Status (Jan 1, 2027):** [#8](https://github.com/brianncunningham/game-show/pull/8) (proxy) and
[#9](https://github.com/brianncunningham/game-show/pull/9) (host tablet) are merged.
[#10](https://github.com/brianncunningham/game-show/pull/10) (early-buzz penalty) is an open draft. It changes how the
judge decides, so the Bridge judge (fw 1.2.5) and the buzzer hub got the same
change. Order: Brian merges #10 together with the new hub and updates his
server and Pi, then the Bridge gets 1.2.5. The new hub also works with a
Bridge that is still on 1.2.4.

1. **Proxy body fix + timeout (item 1).** About 15 lines in
   `server/src/index.ts`, no behaviour change for his pages. Easy to
   review.
2. **Buzzer path robustness (items 4 and 5).** Reconnect, `response.ok`,
   retry, and a disconnected banner. Front end only. Worth the most on
   show day.
3. **Early-buzz penalty (items 2 and 3) in `judgeController.ts`.** Open it
   together with the matching `judge.cpp` change in BuzzAir and a parity
   rerun, so the two judges stay identical. Ask Brian first whether the
   current behaviour is intended.
4. **Housekeeping, optional:** the 15-controller cap (item 8), untracking
   `game-state.json` (item 7), refreshing `buzzair/relay` to the TLS
   version with the README fixed (item 13).

Not as PRs: auth (item 6) is a design decision to agree with him first,
and Spotify (item 9) needs his app to test.
