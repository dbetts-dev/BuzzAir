# Buzzer hub: wired, BuzzAir, or both

Lets Brian's game take wired buzzers, BuzzAir controllers, or both in the
same round, with **no change to his game server, his Pi or our Bridge**.

    game server --JUDGE_URL--> hub --> the Pi           (wired buzzers)
                                   \-> the judge relay  (Bridge, BuzzAir)

His game takes its buzzers from one address, `JUDGE_URL`. The hub is a small
separate program at such an address. The Pi and the Bridge keep judging their
own controllers. The hub passes each command to both, takes the first winner
it receives, reports the other press as too late, and clears the other
side's lights. If one side is off, the other plays on; when it comes back it
joins by itself, also in mid-round.

## Use

On the game server, with the relay (`../judge_relay`) already running:

    cd tools/buzzer_hub && npm ci --omit=dev
    WIRED_URL=http://<the Pi's address>:3001 ./buzzers.sh status
    ./buzzers.sh both       # or: wired, buzzair

`wired` and `buzzair` bypass the hub, so they are the way back if it
misbehaves. Switching restarts the game server: do it between games. Reload
the host page after a switch, because it doesn't reconnect by itself. Don't
`pm2 save`: until the relay has TLS and a new token, it runs only while
BuzzAir is in use.

`<game address>/api/buzzer/sources` shows which sides are connected.

## Controller numbers

The game knows a controller only by its number (1 to 20), whichever side it
is on. So:

- a wired and a wireless controller for **different** players need different
  numbers;
- the same number on both is the **same** player, who can press either. Only
  one press counts, and a lockout (wrong answer or early press) covers both.

An early press, when the game has the penalty on, costs that player the rest
of the window, also when everyone may buzz. When everyone on the list was
early, no one can win. The game needs the same rule (game-show PR 10).

## Close calls

Within one side nothing changes: the Pi or the Bridge decides. Between the
sides, the first result to reach the game server wins, so the two network
paths, and the Hive's 15 ms ranking window, count. That gap
has not been measured and could be tens to hundreds of ms. Until it is, use
one kind when wired and wireless players race each other for real.

## Practice without BuzzAir hardware

`buzzers.sh practice`, `check` and `press` run the real game and Pi with a
pretend BuzzAir. They need the copy in game-show (`buzzair/hub`), next to the
game and its relay. Its `AGENT.md` has the steps for Brian or his AI. Keep the
two copies of the code the same.

## Test

    GAME=<game-show checkout with server/dist built> node hub_test.mjs

Runs his real game server and our real relay, with his own server standing in
for the Pi and his judge standing in for the Bridge: single winners in
near ties, early-press penalties, lost and frozen links, a hub restart, and
400 random commands compared with his own judge. No hardware is involved.
The checkout needs the early-buzz fix (game-show PR 10).
