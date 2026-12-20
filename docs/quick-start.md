# BuzzAir 🐝 — Quick start

From a box of charged parts to a game in about ten minutes. One page;
the details and the reasons are in the [operating manual](manual.md).

## What you need

| Part | What it does |
| --- | --- |
| **Controllers** (numbered 1–20 on the housing) | The buzzers. Battery powered, no setup. |
| **Hive + Bridge** (two small boards wired together) | The Hive hears every press and ranks them fairly. The Bridge joins Wi-Fi, serves the console and talks to the game server. |
| A USB charger or power bank | Powers the Hive + Bridge pair (either board's USB port powers both). |
| A phone, tablet or laptop | Opens the console at `http://buzzair.local`. |
| The game | Brian's game server (host screen on a tablet, audience screen on the TV), **or** BuzzTouch for a party game with no server. |
| Optional | **BuzzLight** (the LED strip) and **BuzzTouch** (the 3.5" touch screen). They find the Hive on their own. |

## 1. Charge (the night before)

- **S3 controllers:** power switch **ON** (it must be on to charge),
  plug in USB-C. The small blue LED is lit while charging and goes out
  when full. A flat cell takes several hours, so charge overnight.
- **XIAO controllers (#14, #16):** plug in USB-C; no switch.
- A full cell lasts about **7–10 hours** of play.

## 2. Power up

1. Plug the **Hive + Bridge** pair into a USB charger. Use one cable,
   not one on each board.
2. Switch the controllers on. Each one blinks amber while it looks for
   the Hive, then settles into a slow blue blink. Blinks across the room
   in step mean every controller has found the Hive.
3. Turn on BuzzLight and BuzzTouch if you are using them.

## 3. Open the console

- On the same Wi-Fi as the Bridge, open **`http://buzzair.local`**
  (or the address your router lists for `buzzair`).
- **New venue, or no Wi-Fi saved:** the Bridge puts up its own network,
  `HiveBridge-xxxxxx`. Join it on the phone; the setup page pops up (or
  browse to `http://192.168.4.1`). Pick the venue's Wi-Fi, type the
  password, **Save**. It restarts and joins.
  No venue Wi-Fi at all? Tap **Open the console on this network**
  instead. The console works, but there is no link to a game server.

## 4. Check the fleet

Open the **Game** tab:

- **ALL CLEAR** in green: go to step 5.
- Amber or red tiles: tap one to see why. Most often it is **OFFLINE**
  (switched off or out of range) or **LOW BATT** (swap the controller
  or charge it). **Blink its number** finds the controller in the room.

Then a **walk test**: arm a round from the game and press each
controller once. The number shown on the host screen must match the
number on the housing.

## 5. Play

**With Brian's game server:** on the Bridge tab, the **VPS relay** card
should say *connected* (set once; see the manual). Run the game from the
host page on the tablet as usual. Nothing else to do.

**Party game with BuzzTouch (no server):** on BuzzTouch's home screen
tap **Party**, press a buzzer to join each player (or **All in**), then
**GO** for each question. BuzzTouch keeps the score.

What the players see on their controller:

| Light | Meaning |
| --- | --- |
| Slow blue blink | Waiting |
| Solid white | Buzzers open: press now |
| Fast green blink | You were first |
| Off | Someone else was first |
| Slow blue blink while others are white | Locked out of this question |
| Amber double blink | Lost the Hive, looking for it |

## 6. After the show

- **Monitor tab → Sleep all**: every controller goes to sleep (0.5 mA).
  Any button press wakes the whole room again.
- For storage, switch the S3 controllers **off** and charge everything
  before the next show.

## If something goes wrong

| Problem | Do this |
| --- | --- |
| A controller blinks amber and never settles | Is the Hive powered? Move the controller closer. Power it off and on. |
| A controller is dark and a press does nothing | Flat battery (it shuts itself off at 3.35 V) or asleep: press the button once; if still dark, charge it. |
| A controller shows the wrong number on the host screen | Console **Setup → Controller numbers → Renumber**. |
| `buzzair.local` won't open | Use the IP from the router. To start Wi-Fi setup again: plug the Bridge in, then press its BOOT button within the first 3 seconds (don't hold it while plugging in). |
| Game says no buzzers / "no bridge" | Bridge tab → VPS relay card: check it says connected. The relay on the game server must be running (Brian). |
| Presses feel slow or go missing | Setup → **Scan and pick (auto)** to move to a quieter channel (between rounds only). |

Full troubleshooting: [manual, section 12](manual.md#12-troubleshooting).
