#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""GEOMEUSIC's releases (RELEASES.md): checks the list and hands its newest release to the toy, the site, the
installer and the workflow.

  releases.py check                 the list is in order, and each name is one of the toy's own friends
  releases.py current [FIELD]       the newest release: number (5.35), name, date, tag (geomeusic-5.35), title
  releases.py header OUT.h          for kid.c: RAINBOW_RELEASE "4" and RAINBOW_FRIEND KID_PIC_DISCO_MOTH
  releases.py notes [NUMBER]        a release's notes as Markdown (its GitHub release)
  releases.py fill FILE...          @RELEASE@, @RELEASE_NAME@ and @RELEASE_DATE@ in the site's pages
  releases.py label VERSION         a firmware version (v5.35) as the installer says it: GEOMEUSIC 5.35 · Elephant

Versions are plain numbers: 1.0, 1.1, ... A bigger change bumps the front number and starts the back at 0.
(The entries to 5.37 kept the old Rainbow scheme: whole numbers named after friends, fixes as N.1, N.2
keeping the name. The numbering restarted at 1.0 when Paint Blobs became the whole toy; the old entries
stay in the list as history, and check() still validates them under their own rules.)
"""
import html
import json
import re
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LIST = ROOT / "RELEASES.md"
RETIRED = {"DISCO MOTH": "QUEEN BUTTERFLY"}   # a friend who became another: the old releases keep the old name
HEAD = re.compile(r"^## (\d+(?:\.\d+){0,2})(?: · (.+?))? · ([A-Z][a-z]+ \d{1,2}, \d{4})\s*$")   # the friend's name is optional since 1.0


def parse(path=LIST):
    """the releases, newest first: {number, name, date, notes}"""
    rels, cur = [], None
    for ln in path.read_text(encoding="utf-8").splitlines():
        if ln.startswith("## "):
            m = HEAD.match(ln)
            cur = None
            if m:
                cur = {"number": m[1], "name": m[2], "date": datetime.strptime(m[3], "%B %d, %Y").date(), "notes": []}
                rels.append(cur)
            continue
        if cur is None:
            continue
        if ln.startswith("- "):
            cur["notes"].append(ln[2:].strip())
        elif ln.startswith("  ") and ln.strip() and cur["notes"]:
            cur["notes"][-1] += " " + ln.strip()                 # (a note's next line)
    return rels


def letter(whole):
    return chr(ord("A") + (whole - 1) % 26)


def friends():
    """the toy's own friends (not the look-alikes, nor their stand-ins), or None when gen_kid_art can't load (no PIL)"""
    sys.path.insert(0, str(ROOT / "tools"))
    try:
        import gen_kid_art as g
    except ImportError:
        return None
    names = [n for n, _ in g.FRIENDS]
    return {n for n in names if n not in g.STAND_INS}


def check(rels, known=None):
    errs = []
    if not rels:
        return ["RELEASES.md: no releases (each is a line '## 4 · Disco Moth · November 29, 2026', plain '## 1.0 · December 11, 2026' since the restart)"]
    whole, fix, name, date = 0, 0, None, None      # the old scheme (friend names, to 5.37)
    nmaj, nmin, npat, restarted = 0, 0, 0, False   # the plain scheme (from 1.0; optional .Z patch)
    for r in reversed(rels):                                 # (oldest first)
        n = r["number"]
        label = f'{n} · {r["name"]}' if r["name"] else n
        if r["name"]:                                        # old scheme: whole numbers and their friends
            if restarted:
                errs.append(f"{label}: the friend names ended at the 1.0 restart")
            if "." in n:
                w, f = map(int, n.split("."))
                if w != whole or f != fix + 1:
                    errs.append(f"{label}: after {whole}{'.' + str(fix) if fix else ''} comes {whole}.{fix + 1} or {whole + 1}")
                if r["name"] != name:
                    errs.append(f"{label}: a fix keeps its release's name ({name})")
                fix = f
            else:
                w = int(n)
                if w != whole + 1:
                    errs.append(f"{label}: after {whole} comes {whole + 1}")
                if not r["name"].upper().startswith(letter(w)):
                    errs.append(f"{label}: release {w}'s friend starts with {letter(w)}")
                whole, fix, name = w, 0, r["name"]
                if known is not None and RETIRED.get(r["name"].upper(), r["name"].upper()) not in known:
                    close = sorted(k.title() for k in known if k.startswith(letter(w)))
                    errs.append(f"{label}: not one of the toy's own friends (with {letter(w)}: {', '.join(close) or 'none yet'})")
        else:                                                # plain scheme: 1.0, 1.1, 1.2, 1.2.1 ... then 2.0
            parts = [int(p) for p in n.split(".")]
            if len(parts) not in (2, 3):
                errs.append(f"{label}: plain versions are X.Y or X.Y.Z (the restart was 1.0)")
            else:
                w, f = parts[0], parts[1]
                z = parts[2] if len(parts) == 3 else 0
                if not restarted:
                    if (w, f, z) != (1, 0, 0) or len(parts) != 2:
                        errs.append(f"{label}: the plain numbering starts at 1.0")
                    restarted = True
                elif len(parts) == 3:
                    if w != nmaj or f != nmin or z != npat + 1:
                        errs.append(f"{label}: after {nmaj}.{nmin}{'.' + str(npat) if npat else ''} comes {nmaj}.{nmin}.{npat + 1}, {nmaj}.{nmin + 1} or {nmaj + 1}.0")
                elif w == nmaj:
                    if f != nmin + 1:
                        errs.append(f"{label}: after {nmaj}.{nmin}{'.' + str(npat) if npat else ''} comes {nmaj}.{nmin}.{npat + 1}, {nmaj}.{nmin + 1} or {nmaj + 1}.0")
                elif w == nmaj + 1:
                    if f != 0:
                        errs.append(f"{label}: after {nmaj} comes {nmaj + 1}.0")
                else:
                    errs.append(f"{label}: after {nmaj}.{nmin}{'.' + str(npat) if npat else ''} comes {nmaj}.{nmin}.{npat + 1}, {nmaj}.{nmin + 1} or {nmaj + 1}.0")
                nmaj, nmin, npat = w, f, z
        if date and r["date"] < date:
            errs.append(f"{label}: dated before the release under it")
        date = r["date"]
        if not r["notes"]:
            errs.append(f"{label}: no notes (a line '- ...' for each change)")
    return errs


def by_number(rels, n):
    for r in rels:
        if r["number"] == n:
            return r
    raise SystemExit(f"RELEASES.md: no release {n}")


def pic_macro(name):
    return "KID_PIC_" + re.sub(r"[^A-Z0-9]+", "_", name.upper()).strip("_")


def when(d):
    return f"{d:%B} {d.day}, {d.year}"


def fields(r):
    return {"number": r["number"], "name": r["name"] or "", "date": when(r["date"]), "tag": "geomeusic-" + r["number"],
            "title": f'GEOMEUSIC {r["number"]}' + (f' · {r["name"]}' if r["name"] else ""), "suffix": ""}


def header(r):
    friend = (f'#define RAINBOW_FRIEND {pic_macro(r["name"])}   /* {r["name"]} */' if r["name"]
              else "#define RAINBOW_FRIEND 0        /* plain numbering since 1.0: no friend */")
    return ("/* GEOMEUSIC's release (RELEASES.md, tools/releases.py) */\n"
            f'#define RAINBOW_RELEASE "{r["number"]}"\n'
            f'{friend}\n')


def notes_md(r):
    return "\n".join(f"- {n}" for n in r["notes"]) + "\n"


def label(rels, version):
    m = re.search(r"(?:-rb)?(\d+(?:\.\d+){0,2})$", version)   # v5.35 now; v1.1.5-rb5.34 from pinned older builds
    if not m:
        return f"GEOMEUSIC {version}"
    try:
        return fields(by_number(rels, m[1]))["title"]
    except SystemExit:
        return f"GEOMEUSIC {m[1]}" 


def fill(rels, files):
    f = fields(rels[0])
    for p in files:
        p = Path(p)
        s = p.read_text(encoding="utf-8")
        s = s.replace("@RELEASE_NAME@", html.escape(f["name"])).replace("@RELEASE_DATE@", f["date"]).replace("@RELEASE@", f["number"])
        p.write_text(s, encoding="utf-8")


def main(argv):
    if not argv:
        raise SystemExit(__doc__)
    rels, cmd, args = parse(), argv[0], argv[1:]
    if cmd == "check":
        known = friends()
        errs = check(rels, known)
        for e in errs:
            print("RELEASES.md:", e)
        if errs:
            raise SystemExit(1)
        f = fields(rels[0])
        print(f"releases: {len(rels)}, the newest {f['title']} ({f['date']})"
              + ("" if known is not None else " (friends not checked: no PIL)"))
        return
    errs = check(rels)
    if errs:
        raise SystemExit("RELEASES.md: " + "; ".join(errs))
    if cmd == "current":
        f = fields(rels[0])
        print(f[args[0]] if args else json.dumps(f))
    elif cmd == "header":
        Path(args[0]).write_text(header(rels[0]), encoding="utf-8")
    elif cmd == "notes":
        sys.stdout.write(notes_md(by_number(rels, args[0]) if args else rels[0]))
    elif cmd == "fill":
        fill(rels, args)
    elif cmd == "label":
        print(label(rels, args[0]))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
