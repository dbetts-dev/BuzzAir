#!/usr/bin/env python3
"""Copy the Pi's files into a checkout of Brian's game-show repo.

  py tools/pi/sync_to_game_show.py ../game-show

Writes only <checkout>/buzzair/. Review, commit and open the pull
request from that checkout. See docs/pi-bridge.md.
"""
import os
import sys

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = {  # in tools/ -> in buzzair/
    "buzzair_console.py": "buzzair_console.py",
    "buzzair_console.html": "buzzair_console.html",
    "pi/buzzair-bridge.service": "pi/buzzair-bridge.service",
    "pi/game-show-buzzair.conf": "pi/game-show-buzzair.conf",
    "pi/README.md": "README.md",
}


def main():
    if len(sys.argv) != 2 or not os.path.isdir(sys.argv[1]):
        sys.exit(__doc__)
    dest = os.path.join(sys.argv[1], "buzzair")
    for src, name in FILES.items():
        to = os.path.join(dest, name)
        os.makedirs(os.path.dirname(to), exist_ok=True)
        with open(os.path.join(TOOLS, src), "rb") as f:
            data = f.read()
        with open(to, "wb") as f:  # LF: systemd and the Pi need it
            f.write(data.replace(b"\r\n", b"\n"))
        print(to)


if __name__ == "__main__":
    main()
