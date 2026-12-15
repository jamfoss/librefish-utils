"""Runs every command in --json mode and checks the JSON contract:
stdout is exactly one JSON document; on failure it is {"error": {...}}
whose exit_code matches the process exit code; stderr has no error text.

Usage: json_contract.py <librefish binary> <fixture.db> <empty work dir>
"""

import json
import os
import shutil
import subprocess
import sys

BIN, FIX, WORK = sys.argv[1], sys.argv[2], sys.argv[3]
db = os.path.join(WORK, "j.db")
shutil.copy(FIX, db)
env = dict(
    os.environ,
    ASAN_OPTIONS="detect_leaks=1:exitcode=99",
    UBSAN_OPTIONS="halt_on_error=1:exitcode=98",
    EDITOR="true",
)
with open(os.path.join(WORK, "ok.json"), "w") as f:
    f.write(
        '{"common_name":"Json Fish","scientific_name":"Jsonus fishus",'
        '"family":"Jsonidae","baits":["worm"]}'
    )


def w(name):
    return os.path.join(WORK, name)


with open(w("str_for_num.json"), "w") as f:
    f.write(
        '{"common_name":"S","scientific_name":"Speedus textus",'
        '"speed_max":"fast"}'
    )
for name, text in [
    ("dup_color.json", '{"color":"a","color":"b"}'),
    ("blue.json", '{"color":"blue"}'),
    ("nope.json", '{"nope":1}'),
    ("add_ok.json", '{"common_name":"A","scientific_name":"Addus jsonus"}'),
    (
        "ok_changed.json",
        '{"common_name":"Json Fish","scientific_name":"Jsonus fishus",'
        '"rarity":2}',
    ),
    ("multi_1.json", '{"common_name":"M1","scientific_name":"Multus unus"}'),
    ("multi_2.json", '{"common_name":"M2","scientific_name":"Multus duo"}'),
    ("rod_bad.json", '{"name": "x rod", "reel_type": "spinny"}'),
    ("similar_missing.json", '{"similar_species": ["Nopeus nopeus"]}'),
    ("similar_ok.json", '{"similar_species": ["poopius fishus"]}'),
    ("bad.json", "{ not json"),
]:
    with open(w(name), "w") as f:
        f.write(text)
IMG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "images")
TINY = (
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGNgYGAAAAAEAAH2"
    "FzhVAAAAAElFTkSuQmCC"
)
for name, text in [
    (
        "img_ok.json",
        '{"thumbnail": "%s/fish.png", "photos": ["%s/fish.webp"]}' % (IMG, IMG),
    ),
    (
        "img_b64.json",
        '{"thumbnail": {"filename": "a.png", "mime": "image/jpeg", "base64": '
        '"%s"}}' % TINY,
    ),
    ("img_fake.json", '{"thumbnail": "%s/fake.png"}' % IMG),
    ("img_missing.json", '{"thumbnail": "%s/nope.png"}' % IMG),
    ("img_bad_id.json", '{"photos": [{"id": 99}]}'),
    (
        "img_eleven.json",
        '{"photos": [%s]}' % ",".join(['"%s/fish.png"' % IMG] * 11),
    ),
]:
    with open(w(name), "w") as f:
        f.write(text)
copy_ed = w("copy_ed.sh")  # an "editor" that saves the file named in FAKE_SRC
with open(copy_ed, "w") as f:
    f.write('#!/bin/sh\ncp "$FAKE_SRC" "$1"\n')
os.chmod(copy_ed, 0o755)

cases = [  # (args, expected exit, expected error code or None[, extra env])
    (["fish", "view", "4", "-I"], 0, None),
    # v1: shared tables, --help-more, bundles
    (["rod", "view", "1"], 0, None),
    (["rod", "list"], 0, None),
    (["rod", "view", "99"], 3, "not_found"),
    (["rod", "frob"], 2, "usage"),
    (["rod"], 2, "usage"),
    (["rod", "help"], 0, None),
    (["fish", "help"], 0, None),
    (["fish"], 2, "usage"),
    (["fish", "view", "3"], 0, None),
    (["-H", "diet"], 0, None),
    (["-H", "color"], 3, "not_found"),
    (["-H", "all"], 0, None),
    (["export", "--no-images"], 0, None),
    (["fish", "export", "3", "--with-links", "--no-images"], 0, None),
    (["rod", "delete", "2"], 2, "usage"),
    (["--force", "rod", "delete", "2"], 0, None),
    (["rod", "import", w("rod_bad.json")], 4, "invalid_value"),
    # the top level: the whole database
    (["list"], 0, None),
    (["search", "*b*"], 0, None),
    (["search", "zzzz"], 3, None),
    (["export", "--no-images"], 0, None),
    (["export", "3"], 2, "usage"),
    (["import", w("ok.json")], 4, "invalid_value"),  # not a bundle
    (["view", "3"], 2, "usage"),  # a table comes first
    # v1 close-out: check, --where, similar species
    (["check"], 0, None),
    (["check", "x"], 2, "usage"),
    (["fish", "list", "--where", "diet=piscivore"], 0, None),
    (["fish", "list", "--where", "diet=carnivore"], 4, "invalid_value"),
    (["fish", "list", "--where", "nope=1"], 4, "invalid_value"),
    (["fish", "list", "--where", "diet>x"], 2, "usage"),
    (
        ["fish", "modify", "3", "--from", w("similar_missing.json")],
        3,
        "not_found",
    ),
    (["fish", "modify", "3", "--from", w("similar_ok.json")], 0, None),
    (["-N", "fish", "view", "4"], 0, None),
    (["fish", "list", "--fields", "id,thumbnail,primary_photo"], 0, None),
    (["fish", "search", "poop*", "--fields", "id,thumbnail"], 0, None),
    (["fish", "list", "--fields", "id,thumbnail_blob"], 4, "invalid_value"),
    (["fish", "export", "4", "--no-images"], 0, None),
    (["fish", "modify", "3", "--from", w("img_ok.json")], 0, None),
    (
        ["fish", "modify", "3", "--from", w("img_b64.json")],
        4,
        "invalid_value",
    ),  # PNG data labeled image/jpeg: refused
    (["fish", "modify", "3", "--from", w("img_fake.json")], 4, "invalid_value"),
    (
        ["fish", "modify", "3", "--from", w("img_missing.json")],
        1,
        "file_not_found",
    ),
    (
        ["fish", "modify", "4", "--from", w("img_bad_id.json")],
        4,
        "invalid_value",
    ),
    (["fish", "modify", "4", "--from", w("img_eleven.json")], 4, "too_large"),
    (["fish", "info", "1"], 0, None),
    (["fish", "info", "999"], 3, "not_found"),
    (["fish", "view", "Plainus minimus"], 0, None),
    (["list"], 0, None),
    (["fish", "list", "--fields", "bogus"], 4, "invalid_value"),
    (["fish", "search", "*Bass*"], 0, None),
    (["fish", "search", "zzzz"], 3, None),
    (["fish", "search"], 2, "usage"),
    (["meta"], 0, None),
    (["fish", "info"], 2, "usage"),
    (["init", "extra"], 2, "usage"),
    (["fish", "export"], 2, "usage"),
    (["fish", "delete"], 2, "usage"),
    (["fish", "modify"], 2, "usage"),
    (["fish", "import"], 2, "usage"),
    (["fish", "list", "--fields", ""], 4, "invalid_value"),
    (
        ["fish", "modify", "1", "--from", w("dup_color.json")],
        4,
        "invalid_value",
    ),
    (["--force", "fish", "import", w("str_for_num.json")], 4, "invalid_value"),
    (["fish", "export", "3", "-o", "/dev/full"], 1, "file_io"),
    (["meta", "extra"], 2, "usage"),
    (["fish", "export", "1"], 0, None),
    (["fish", "export", "999"], 3, "not_found"),
    (["fish", "export", "1", "-o", w("e.json")], 0, None),
    (["fish", "export", "1", "-o", "/nonexistent/x.json"], 1, "file_not_found"),
    (["fish", "template"], 0, None),
    (["fish", "template", "-o", w("t.json")], 0, None),
    (
        ["fish", "add", "--editor", copy_ed],
        0,
        None,
        {"FAKE_SRC": w("add_ok.json")},
    ),
    (["fish", "add"], 0, None),  # EDITOR=true saves unchanged
    (["fish", "add", "extra.json"], 2, "usage"),
    (
        ["fish", "add", "--editor", copy_ed],
        4,
        "invalid_value",
        {"FAKE_SRC": w("nope.json")},
    ),
    (["fish", "add"], 2, "usage", {"EDITOR": ""}),
    (["fish", "add", "--editor", w("no_such_editor")], 1, "editor"),
    (["--force", "fish", "import", w("ok.json")], 0, None),
    (
        ["--force", "fish", "import", w("ok.json")],
        0,
        None,
    ),  # the same data: unchanged
    (
        ["fish", "import", w("ok_changed.json")],
        5,
        "duplicate",
    ),  # other data: needs --force
    (["fish", "import", w("ok.json"), "--check"], 0, None),
    (["--force", "fish", "import", w("ok_changed.json")], 0, None),
    (["fish", "import", w("missing.json")], 1, "file_not_found"),
    (["fish", "import", w("multi_1.json"), w("multi_2.json")], 0, None),
    (
        ["fish", "import", w("multi_1.json"), w("multi_2.json")],
        0,
        None,
    ),  # unchanged
    (["fish", "import", w("bad.json")], 4, "invalid_value"),
    (["fish", "modify", "1", "--from", w("blue.json")], 0, None),
    (["fish", "modify", "999", "--from", w("blue.json")], 3, "not_found"),
    (["fish", "modify", "1", "--from", w("missing.json")], 1, "file_not_found"),
    (["fish", "modify", "1", "--from", w("bad.json")], 4, "invalid_value"),
    (
        ["fish", "modify", "1", "--from", w("blue.json"), "--editor", "vi"],
        2,
        "usage",
    ),
    (["fish", "modify", "1"], 0, None),  # EDITOR=true saves unchanged
    (["fish", "modify", "1", "--editor", w("no_such_editor")], 1, "editor"),
    (["fish", "delete", "2"], 2, "usage"),  # needs --force
    (["--force", "fish", "delete", "2"], 0, None),
    (["--force", "fish", "delete", "2"], 3, "not_found"),
    (["-H", "tables"], 0, None),
    (["--version"], 0, None),
    ([], 2, "usage"),
    (["bogus"], 2, "usage"),
    (["--units", "weird", "list"], 2, "usage"),
    (["-p", "", "list"], 2, "usage"),
    (["-p", w("none.db"), "list"], 1, "file_not_found"),
    (["-p", w("new.db"), "--force", "init"], 0, None),
]

bad = 0
for case in cases:
    args, want_rc, want_code = case[:3]
    case_env = dict(env, **case[3]) if len(case) > 3 else env
    if args[:1] == ["-p"]:
        full = [BIN, "--json"] + args
    else:
        full = [BIN, "--json", "-p", db] + args
    r = subprocess.run(
        full, capture_output=True, text=True, env=case_env, cwd=WORK
    )
    problems = []
    try:
        doc = json.loads(r.stdout)
    except ValueError:
        doc = None
        problems.append("stdout is not one JSON document: %r" % r.stdout[:120])
    if r.returncode != want_rc:
        problems.append("exit %d, wanted %d" % (r.returncode, want_rc))
    if doc is not None and want_code:
        e = doc.get("error") if isinstance(doc, dict) else None
        if not e:
            problems.append("no error object")
        else:
            if e.get("code") != want_code:
                problems.append(
                    "code %r, wanted %r" % (e.get("code"), want_code)
                )
            if e.get("exit_code") != r.returncode:
                problems.append(
                    "exit_code field %r != %d"
                    % (e.get("exit_code"), r.returncode)
                )
            if not e.get("message"):
                problems.append("empty message")
    if any(s in r.stderr for s in ("error:", "ERROR:", "runtime error")):
        problems.append("stderr: %r" % r.stderr[:160])
    if problems:
        bad += 1
    shown = json.dumps(doc)[:100] if doc is not None else ""
    print(
        "%s %-52s %s"
        % (
            "FAIL" if problems else "ok  ",
            " ".join(args)[:52],
            "; ".join(problems) or shown,
        )
    )

print("\n%d of %d cases failed" % (bad, len(cases)))
sys.exit(1 if bad else 0)
