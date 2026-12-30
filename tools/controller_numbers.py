#!/usr/bin/env python3
"""Check docs/controller-numbers.csv and print it for the release notes.

  controller_numbers.py                 check the table
  controller_numbers.py --markdown      check it, then print it as Markdown
  controller_numbers.py --hive FILE     also compare it with a saved Hive reply
                                        to {"buzzair":"labels"} or "status"

The Hive's own memory is what decides a controller's number. The CSV is
the record of it: change it in the same sitting as a renumber or forget.
"""
import argparse, csv, json, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TABLE = ROOT / "docs" / "controller-numbers.csv"
TAGS = ROOT / "tools" / "console_tags.json"
COLUMNS = ["Number", "Sticker", "MAC", "Board", "Note"]


def check(rows, tags):
    errors, numbers, macs = [], set(), set()
    for r in rows:
        n, mac = r["Number"], r["MAC"]
        if not (n.isascii() and n.isdigit() and 1 <= int(n) <= 20):
            errors.append("number %r is not 1 to 20" % n)
        if not re.fullmatch(r"([0-9A-F]{2}:){5}[0-9A-F]{2}", mac):
            errors.append("number %s: bad MAC %r" % (n, mac))
        if n in numbers:
            errors.append("number %s is listed twice" % n)
        if mac in macs:
            errors.append("MAC %s is listed twice" % mac)
        if mac in tags and tags[mac] != r["Sticker"]:
            errors.append("%s is %s here but %s in console_tags.json"
                          % (mac, r["Sticker"], tags[mac]))
        numbers.add(n)
        macs.add(mac)
    return errors


def hive_map(reply):
    if "map" in reply:
        return dict(reply["map"])
    # A status reply lists the controllers under one key, each with id and mac.
    for value in reply.values():
        if isinstance(value, list) and value and all(
                isinstance(c, dict) and "id" in c and "mac" in c for c in value):
            return {c["id"]: c["mac"] for c in value}
    sys.exit("no controller numbers in that Hive reply")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--markdown", action="store_true")
    ap.add_argument("--hive", metavar="FILE")
    a = ap.parse_args()
    with TABLE.open(encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        rows = list(reader)
    if reader.fieldnames != COLUMNS or any(None in r or None in r.values() for r in rows):
        sys.exit("%s: every row needs %s" % (TABLE.name, ", ".join(COLUMNS)))
    errors = check(rows, json.loads(TAGS.read_text(encoding="utf-8")))
    if a.hive:
        table = {r["Number"]: r["MAC"] for r in rows}
        hive = hive_map(json.loads(pathlib.Path(a.hive).read_text(encoding="utf-8")))
        for n in sorted(table.keys() | hive.keys(), key=int):
            if table.get(n) != hive.get(n):
                errors.append("number %s: table has %s, Hive has %s"
                              % (n, table.get(n), hive.get(n)))
    if errors:
        sys.exit("\n".join(["%s:" % TABLE.name] + errors))
    if a.markdown:
        print("## Controller numbers\n")
        print("| " + " | ".join(COLUMNS) + " |")
        print("|" + " --- |" * len(COLUMNS))
        for r in rows:
            # In release notes GitHub turns a bare #31 into a link to PR 31.
            r = {**r, "Sticker": "`%s`" % r["Sticker"]}
            print("| " + " | ".join(r[c].replace("|", "\\|") for c in COLUMNS) + " |")
    else:
        print("%s: %d controllers, OK" % (TABLE.name, len(rows)))


if __name__ == "__main__":
    main()
