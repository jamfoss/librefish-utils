#!/usr/bin/env python3
"""fuzz_cli.py - run random librefish command lines and report crashes.

Usage: fuzz_cli.py <sanitizer_binary> <fixture.db> <work_dir> <runs> [seed]

Each run gets a fresh copy of the fixture database, random global flags, a
random subcommand, random options and hostile values, and random answers to
prompts. A run is a problem if it crashes, hangs, or the sanitizers report
anything. With --json, it is also a problem if stdout is not exactly one JSON
document, or if an error object's exit_code differs from the real exit code
(argparse's own parse errors and -h/--help stay text by design).
Prints each problem with the exact command line, then a summary.
"""

import json
import os
import random
import shutil
import subprocess
import sys

binary, fixture, work, runs = (
    sys.argv[1],
    sys.argv[2],
    sys.argv[3],
    int(sys.argv[4]),
)
random.seed(int(sys.argv[5]) if len(sys.argv) > 5 else 1)
db = os.path.join(work, "fuzz.db")
out_prefix = os.path.join(work, "fuzz_out_")

env = dict(
    os.environ,
    ASAN_OPTIONS="detect_leaks=1:exitcode=99",
    UBSAN_OPTIONS="halt_on_error=1:exitcode=98:print_stacktrace=1",
    TERM="xterm",
    LC_ALL="en_US.UTF-8",
    LIBREFISH_DB_PATH=db,
    EDITOR="true",
)

commands = [
    "list",
    "search",
    "view",
    "zoom",
    "export",
    "delete",
    "modify",
    "add",
    "import",
    "meta",
    "templates",
    "init",
    "nope",
    "",
    "info",
    "ls",
    "del",
    "mod",
    "new",
    "exp",
    "imp",
    "initdb",
    "metadata",
    "template",
    # v1: the shared tables, 'fish <verb>' and '--help-more'
    "fish",
    "lure",
    "lures",
    "bait",
    "baits",
    "rod",
    "rods",
    "family",
    "families",
    "genus",
    "genera",
    "help",
    "rod",
    "lure",
    "fish",
    "check",
]
# Verbs after a table noun (and junk)
entity_verbs = [
    "list",
    "ls",
    "view",
    "info",
    "add",
    "new",
    "modify",
    "mod",
    "delete",
    "del",
    "import",
    "imp",
    "-h",
    "help",
    "export",
    "exp",
    "template",
    "search",
    "init",
    "",
    "frob",
    "x" * 3000,
]
fish_verbs = [
    "list",
    "view",
    "modify",
    "delete",
    "export",
    "import",
    "search",
    "add",
    "fish",
    "template",
    "-h",
    "--help",
    "lure",
    "meta",
    "nope",
]
entity_targets = [
    "1",
    "2",
    "99",
    "0",
    "-1",
    "cane pole",
    "7 ft medium-heavy baitcasting",
    "bighook",
    "cornmeal",
    "Bass",
    "stinkus",
    "",
    "x" * 3000,
    "%s%n",
    "\x1b[2J",
]
help_args = [
    "fields",
    "fields",
    "diet",
    "hook_size_min",
    "hook_size",
    "color",
    "nope",
    "",
    "x" * 3000,
]
global_flags = [
    "--json",
    "-j",
    "--json",
    "-j",
    "--color",
    "--no-color",
    "--debug",
    "-v",
    "--verbose",
    "--force",
    "--force",
    "-F",
    "-H",
    "--help-more",
    "--help-more=diet",
    "-Hall",
    "-Htables",
    "-V",
    "-h",
    "-N",
    "--include-null",
    "-p",
    "--path=" + db,
    "-u",
    "--units",
    "--units=",
    "--units=metric",
    "--units=imperial",
    "--units=both",
    "--units=BOTH",
    "--units=Metric",
    "--units=nope",
    "",
]
# Values for the LIBREFISH_UNITS environment variable; None leaves it unset.
# Values for LIBREFISH_INCLUDE_NULL; None leaves it unset.
null_env = [
    None,
    None,
    "",
    "1",
    "true",
    "0",
    "false",
    "TRUE",
    "yes",
    "x" * 5000,
]
units_env = [
    None,
    "",
    "metric",
    "imperial",
    "both",
    "IMPERIAL",
    "bogus",
    " metric",
    "metric ",
    "x" * 5000,
    "\x1b[2J",
    "%s%n",
]
values = [
    "",
    "1",
    "3",
    "999",
    "-1",
    "0",
    "x" * 3000,
    "*",
    "Bass*",
    "\x1b[2J",
    "\r",
    "é\U0001f41f",
    "%s%n%x",
    "../../etc/passwd",
    "' OR 1=1--",
    "common_name",
    "rarity",
    "family",
    "genus",
    "baits",
    "lures",
    "geo",
    "thumbnail",
    "photo",
    "primary_photo",
    "photos",
    "thumbnail_blob",
    "thumbnail_filename,primary_photo_mime,photos",
    "{}",
    "[]",
    "=",
    "==",
    ",",
    ",,",
    "y" * 70000,
    "date_added",
    "date_updated",
    "color",
    "speed_max",
    "1e300",
    "nan",
    "-0",
    "0x10",
    "worm," * 20,
    "a:b:c",
    "41.2:-73.5:500:Hudson:US",
    "91:0:1",
    "0:0:-5",
    "nan:inf:1",
    "x" * 130 + ",worm",
    "rods",
    "diet",
    "depth_min",
    "other_gear",
    "migration",
    "id,name,reel_type",
    "thumbnail,primary_photo",
    "diet=piscivore",
    "rarity>=5",
    "rarity!=x",
    "lure=bighook",
    "family!=Bass",
    "active_months=0",
    "active_months=12",
    "structure=' OR 1=1--",
    "=",
    "a=b=c",
    ">=3",
    "similar_species",
]

# Image files for "thumbnail"/"photo" in JSON input: real, empty, wrong content,
# wrong extension, missing, and a directory.
images = []
for name, data in [
    ("ok.png", b"\x89PNG\r\n\x1a\n" + b"\0" * 64),
    ("ok.jpg", b"\xff\xd8\xff\xe0" + b"\0" * 64),
    ("empty.png", b""),
    ("fake.png", b"not an image"),
    ("img.gif", b"GIF89a"),
    ("UPPER.PNG", b"\x89PNG\r\n\x1a\n"),
]:
    path = os.path.join(work, "fuzz_img_" + name)
    with open(path, "wb") as f:
        f.write(data)
    images.append(path)
images += [os.path.join(work, "missing.png"), work, "x" * 300 + ".png"]
# A real 1x1 PNG, for base64 image values
TINY_PNG = (
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGNgYGAAAAAEAAH2"
    "FzhVAAAAAElFTkSuQmCC"
)
# --field=, --clear=, --edit and --from-json= were removed; they stay as
# noise, to check they are rejected cleanly.
options = [
    "--fields=",
    "--limit=",
    "--from=",
    "-m",
    "--output=",
    "-o",
    "--skip-null",
    "-N",
    "--disable-globbing",
    "-G",
    "-I",
    "--include-image",
    "--include-images",
    "--no-images",
    "--include-null",
    "-e",
    "--editor=",
    "--field=",
    "--clear=",
    "--edit",
    "--from-json=",
    "-h",
    "--help",
    "--nope",
    "--all",
    "-a",
    "--with-links",
    "-L",
    "--replace",
    "--check",
    "--where=",
    "-w",
    "-o",
    "--output=/dev/null",
]

# active_months: JSON input (import, add/modify in the editor, modify --from)
# takes an array of month numbers 1-12. Valid and hostile forms.
month_json = [
    "[4, 5, 6]",
    "[4, 4]",
    "[1]",
    "[12]",
    "[]",
    "[0]",
    "[13]",
    "[-1]",
    "[4.5]",
    '["apr"]',
    "[4, [5]]",
    "4095",
    '"4,5"',
    "null",
    "true",
    "{}",
    "[1e20]",
    "[-1e20]",
    "[" + ", ".join(["4"] * 500) + "]",
    "[1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]",
]

# Editors (add, modify) that write a random active_months value into the file,
# and JSON files for import with a random active_months value.
month_editors = []
month_imports = []
for i, value in enumerate(month_json):
    path = os.path.join(work, "fuzz_months_edit_%d.py" % i)
    with open(path, "w") as f:
        f.write(
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "p = sys.argv[-1]\n"
            "try:\n"
            "    d = json.load(open(p))\n"
            "    d['active_months'] = json.loads(%r)\n"
            "    json.dump(d, open(p, 'w'))\n"
            "except Exception:\n"
            "    pass\n" % value
        )
    os.chmod(path, 0o755)
    month_editors.append(path)
    path = os.path.join(work, "fuzz_months_import_%d.json" % i)
    with open(path, "w") as f:
        f.write(
            '{"common_name": "Fuzz %d", "scientific_name": "Fuzzus %d", '
            '"active_months": %s}\n' % (i, i, value)
        )
    month_imports.append(path)

# Whole JSON files for import, modify --from and the editor: wrong types,
# nulls, nested values, duplicate keys, relations in every shape.
json_bodies = [
    '{"common_name":"F","scientific_name":"Fa fa","speed_max":"fast"}',
    '{"common_name":"F","scientific_name":"Fb fb","speed_max":"12.5",'
    '"rarity":"3"}',
    '{"common_name":"F","scientific_name":"Fc fc","rarity":1e300}',
    '{"common_name":"F","scientific_name":"Fd fd","rarity":3.5}',
    '{"common_name":"F","scientific_name":"Fe fe","baits":["", "worm"]}',
    '{"common_name":"F","scientific_name":"Ff ff","baits":"' + "b" * 300 + '"}',
    '{"common_name":"F","scientific_name":"Fg fg","baits":["a"],"baits":["b"]}',
    '{"common_name":"F","scientific_name":"Fh fh","lures":['
    + '"l",' * 40
    + '"l"]}',
    '{"common_name":"F","scientific_name":"Fi fi","geo":{"latitude":1,'
    '"longitude":2,"radius_meters":3}}',
    '{"common_name":"F","scientific_name":"Fj fj","geo":[{"latitude":"x"}]}',
    '{"common_name":"F","scientific_name":"Fk fk","geo":[1,2]}',
    '{"common_name":"F","scientific_name":"Fl fl","family":"Newidae",'
    '"genus":""}',
    '{"common_name":"F","scientific_name":"Fm fm","family":5}',
    '{"common_name":"F","scientific_name":"Fn fn","date_added":"2020-01-01"}',
    '{"common_name":"F","scientific_name":"Fo fo","thumbnail":"%s"}'
    % images[0],
    '{"common_name":"F","scientific_name":"Fp fp","photo":"%s"}' % images[3],
    '{"common_name":"F","scientific_name":"Fu fu","thumbnail":{'
    '"filename":"a.png","base64":"%s"}}' % TINY_PNG,
    # base64 split by line breaks, tabs and spaces (dropped before decoding)
    '{"common_name":"F","scientific_name":"Fx fx","thumbnail":{'
    '"filename":"a.png","base64":"%s"}}'
    % "\\n".join(TINY_PNG[i : i + 7] for i in range(0, len(TINY_PNG), 7)),
    '{"common_name":"F","scientific_name":"Fy fy","photos":[{"base64":" '
    '\\t\\r\\n %s \\n"}]}' % TINY_PNG,
    '{"common_name":"F","scientific_name":"Fz fz","thumbnail":{'
    '"filename":"a.png","base64":"\\n\\n\\n"}}',
    '{"common_name":"F","scientific_name":"Fv fv","thumbnail":{'
    '"filename":"a.png","mime":"image/webp","base64":"%s"}}' % TINY_PNG,
    '{"common_name":"F","scientific_name":"Fw fw","primary_photo":{'
    '"filename":"a","mime":"image/gif","base64":"%s"}}' % TINY_PNG,
    '{"common_name":"F","scientific_name":"Fx fx","thumbnail":{'
    '"base64":"!!!!"}}',
    '{"common_name":"F","scientific_name":"Fy fy","thumbnail":{'
    '"filename":"a.png","base64":""}}',
    '{"common_name":"F","scientific_name":"Fz fz","thumbnail":{}}',
    '{"common_name":"F","scientific_name":"Ga ga","thumbnail":{"file":"%s",'
    '"base64":"%s"}}' % (images[0], TINY_PNG),
    '{"common_name":"F","scientific_name":"Gb gb","thumbnail":{'
    '"filename":"../../x\u001b[2J.png","base64":"%s"}}' % TINY_PNG,
    '{"common_name":"F","scientific_name":"Gc gc","photos":["%s",{"file":"%s",'
    '"caption":"c"}]}' % (images[0], images[1]),
    '{"common_name":"F","scientific_name":"Gd gd","photos":['
    + ",".join(['"%s"' % images[0]] * 11)
    + "]}",
    '{"common_name":"F","scientific_name":"Ge ge","photos":[{"id":1},'
    '{"id":1}]}',
    '{"photos":[{"id":1,"caption":null},{"id":2},{"id":-1}]}',
    '{"photos":[{"id":1e300},{"id":"2"},{"id":3.5},{"id":null}]}',
    '{"photos":[{"id":1,"filename":"r.png","mime":"image/png"},"%s"]}'
    % images[1],
    '{"photos":[{"id":1,"filename":"r.png","base64":"%s"}]}' % TINY_PNG,
    '{"photos":[], "thumbnail":null, "primary_photo":null}',
    '{"photos":null}',
    '{"photos":{}}',
    '{"photos":[[1]]}',
    '{"photos":[null]}',
    '{"thumbnail":{"filename":"renamed.png"}}',
    '{"primary_photo":{"mime":"image/jpeg"}}',
    '{"thumbnail":{"filename":"a.png","base64":"%s"}}' % ("A" * 20000000),
    '{"common_name":null,"scientific_name":null}',
    '{"common_name":"F","scientific_name":"Fq fq","nope":1}',
    '{"common_name":"F","scientific_name":"Fr fr","description":{"a":1}}',
    '{"common_name":"F","scientific_name":"Fs fs","description":[1,2]}',
    '{"common_name":"F","scientific_name":"Ft ft","color":true}',
    '{"":"x"}',
    '{"common_name":"\\u0000"}',
    "[]",
    "{}",
    "5",
    '"x"',
    "null",
    "",
    # v1: rods, lures and fish links
    '{"common_name":"F","scientific_name":"Ha ha","rods":["cane pole","new '
    'rod"],"diet":"piscivore"}',
    '{"common_name":"F","scientific_name":"Hb hb","rods":"12"}',
    '{"common_name":"F","scientific_name":"Hc hc","rods":[{"name":"x"}]}',
    '{"common_name":"F","scientific_name":"Hd hd","depth_min":30,'
    '"depth_max":2}',
    '{"common_name":"F","scientific_name":"He he","diet":"carnivore",'
    '"water_type":"saltwater"}',
    '{"rods":null,"lures":[],"geo":null}',
    '{"other_gear":"Boat"}',
    '{"migration":"anadromous"}',
    '{"name":"fuzz rod","reel_type":"fly","fly_line_weight_min":5,'
    '"fly_line_weight_max":4}',
    '{"name":"fuzz rod 2","hook_size_min":"2/0","hook_size_max":6,'
    '"line_type":"rope"}',
    '{"name":"7 ft medium-heavy baitcasting"}',
    '{"name":"123"}',
    '{"name":" x"}',
    '{"name":null}',
    '{"name":"fuzz lure","lure_type":"spoon","weight_min":1e300,'
    '"thumbnail":"%s"}' % images[0],
    '{"description":null,"technique":"Trolling","rod_power":"heavy"}',
    '{"thumbnail":{"filename":"r.png"},"photos":[{"id":1}]}',
    '{"schema_version":1,"rods":[{"name":"b rod","reel_type":"none"}],"fish":[{'
    '"common_name":"B","scientific_name":"Bu bu","rods":["b rod"]}]}',
    '{"schema_version":99}',
    '{"rods":{"name":"x"}}',
    '{"lures":[{"lure_type":"jig"}]}',
    '{"fish":[5]}',
    '{"bogus":[],"fish":[]}',
    '{"lures":[{"name":"jig a"},{"name":"jig a"}]}',
    '{"similar_species":["poopius fishus","Plainus minimus"]}',
    '{"similar_species":"Micropterus salmoides"}',
    '{"similar_species":[1]}',
    '{"similar_species":null}',
    '{"similar_species":["Nopeus nopeus"]}',
    '{"fish":[{"common_name":"S","scientific_name":"Sa sa",'
    '"similar_species":["Sb sb","Nopeus x"]},{"common_name":"T",'
    '"scientific_name":"Sb sb","similar_species":["Sa sa"]}]}',
    # existing names: the same data, other data (a conflict), and an
    # overwrite that clears fields
    '{"common_name":"Plain Fish","scientific_name":"Plainus minimus",'
    '"edibility_status":"edible"}',
    '{"common_name":"Plain Fish","scientific_name":"Plainus minimus",'
    '"rarity":9}',
    '{"common_name":"poopfish","scientific_name":"poopius fishus"}',
    '{"name":"bighook","lure_type":"jig","weight_min":7,"weight_max":14}',
    '{"name":"bighook"}',
    '{"rods":[{"name":"cane pole","reel_type":"none",'
    '"line_type":"monofilament"},{"name":"cane pole","reel_type":"fly"}]}',
]
json_files = []
for i, body in enumerate(json_bodies):
    path = os.path.join(work, "fuzz_json_%d.json" % i)
    with open(path, "w") as f:
        f.write(body)
    json_files.append(path)
# Editors that overwrite the edit file with one of the bodies (or merge
# a single random key into it).
body_editors = []
for i, body in enumerate(json_bodies):
    path = os.path.join(work, "fuzz_body_edit_%d.sh" % i)
    with open(path, "w") as f:
        f.write('#!/bin/sh\ncp %s "$1"\n' % json_files[i])
    os.chmod(path, 0o755)
    body_editors.append(path)


def json_problem(args, rc, out):
    """Checks the --json contract; returns a description or None."""
    # "-p -j", "-u -j" or "-H -j" makes "-j" the option's value, not JSON
    # mode: an option that takes a value takes the next word, whatever it is.
    takes_value = (
        "-p",
        "-u",
        "--path",
        "--units",
        "-o",
        "--output",
        "-H",
        "--help-more",
        "-f",
        "--fields",
        "-l",
        "--limit",
        "-w",
        "--where",
        "-e",
        "--editor",
        "-m",
        "--from",
    )
    if not any(
        a in ("--json", "-j") and (i == 0 or args[i - 1] not in takes_value)
        for i, a in enumerate(args)
    ):
        return None
    if any(a in ("-h", "--help") for a in args):
        return None  # help text is text by design
    if rc == 1 and not out.strip():
        return None  # argparse rejected the command line (text on stderr)
    text = out.strip()
    if not text:
        return "empty stdout in JSON mode (rc=%s)" % rc
    try:
        doc = json.loads(text)
    except ValueError:
        if rc == 1 and text.startswith("Usage:"):
            return None  # argparse usage after its own parse error
        return "stdout is not one JSON document: %r" % text[:80]
    if isinstance(doc, dict) and "error" in doc:
        e = doc["error"]
        if not isinstance(e, dict) or e.get("exit_code") != rc:
            return "error exit_code %r != real exit %s" % (
                e.get("exit_code") if isinstance(e, dict) else e,
                rc,
            )
        if rc == 0:
            return "error object with exit 0"
    return None


problems = 0
json_bad = 0
for run in range(runs):
    shutil.copy(fixture, db)
    args = [random.choice(global_flags) for _ in range(random.randint(0, 3))]
    args.append(random.choice(commands))
    if args[-1] == "fish" and random.random() < 0.9:
        args.append(random.choice(fish_verbs))
        if args[-1] in ("import", "modify") and random.random() < 0.7:
            for _ in range(random.choice([1, 1, 2])):
                args.append(
                    random.choice(month_imports + json_files)
                    if args[-1] == "import" or _
                    else "3"
                )
    elif args[-1] == "help":
        args += [random.choice(help_args) for _ in range(random.randint(0, 2))]
    elif (
        args[-1]
        in (
            "lure",
            "lures",
            "bait",
            "baits",
            "rod",
            "rods",
            "family",
            "families",
            "genus",
            "genera",
        )
        and random.random() < 0.9
    ):
        args.append(random.choice(entity_verbs))
        if args[-1] in ("import", "imp") and random.random() < 0.8:
            args.append(random.choice(json_files))
        elif random.random() < 0.7:
            args.append(random.choice(entity_targets))
    if args[-1] in ("import", "imp") and random.random() < 0.7:
        # One file, or several (import stops at the first failure)
        for _ in range(random.choice([1, 1, 2, 3])):
            args.append(random.choice(month_imports + json_files + json_files))
    if args[-1] in ("modify", "mod") and random.random() < 0.7:
        args.append(random.choice(["1", "3", "999", "Micropterus salmoides"]))
    for _ in range(random.randint(0, 4)):
        if random.random() < 0.5:
            args.append(random.choice(values))
            continue
        option = random.choice(options)
        if option in ("--from=", "-m") and random.random() < 0.8:
            path = random.choice(month_imports + json_files + images + ["-"])
            args += [option + path] if option.endswith("=") else [option, path]
        elif option == "--output=":
            args.append(option + out_prefix + str(run))
        elif option.endswith("="):
            args.append(option + random.choice(values))
        else:
            args.append(option)
    args = [a for a in args if a != ""]
    answer = random.choice([b"", b"y\n", b"n\n"])
    if "-" in args or "--from=-" in args:
        # stdin is read as the JSON: feed it one of the bodies
        with open(random.choice(json_files), "rb") as f:
            answer = f.read()
    run_env = dict(env)
    if random.random() < 0.4:
        run_env["EDITOR"] = random.choice(month_editors + body_editors)
    include_null = random.choice(null_env)
    if include_null is not None:
        run_env["LIBREFISH_INCLUDE_NULL"] = include_null
    units = random.choice(units_env)
    if units is not None:
        run_env["LIBREFISH_UNITS"] = units

    try:
        proc = subprocess.run(
            [binary] + args,
            input=answer,
            capture_output=True,
            env=run_env,
            timeout=30,
            cwd=work,
        )
        rc, err = proc.returncode, proc.stderr.decode(errors="replace")
        out = proc.stdout.decode(errors="replace")
    except subprocess.TimeoutExpired:
        rc, err, out = "TIMEOUT", "", ""

    if isinstance(rc, int) and rc not in (97, 98, 99) and rc >= 0:
        bad_json = json_problem(args, rc, out)
        if bad_json:
            json_bad += 1
            if json_bad <= 10:
                print("JSON rc=%s args=%r\n    %s" % (rc, args, bad_json))

    sanitizer = any(
        s in err
        for s in ("ERROR: AddressSanitizer", "runtime error", "LeakSanitizer")
    )
    if (
        rc in (97, 98, 99, "TIMEOUT")
        or (isinstance(rc, int) and rc < 0)
        or sanitizer
    ):
        problems += 1
        if problems <= 10:
            print("PROBLEM rc=%s args=%r" % (rc, args))
            for line in err.splitlines():
                if any(
                    s in line
                    for s in (
                        "ERROR",
                        "runtime error",
                        "SUMMARY",
                        " in librefish",
                        " in main",
                        " in cmd",
                    )
                ):
                    print("    " + line[:160])

print("runs", runs)
print("json contract violations", json_bad)
problems += json_bad
print("problems", problems)
