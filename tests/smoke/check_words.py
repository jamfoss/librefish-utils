#!/usr/bin/env python3
"""check_words.py - the word lists live in two places: the CHECK rules of the
schema (db.c) and the word table with meanings (words.c, shown by 'librefish
--help-more fields'). This checks they hold the same words in the same order.

usage: check_words.py LIBREFISH_BINARY WORK_DIR
"""

import json
import os
import re
import sqlite3
import subprocess
import sys

binary, work = sys.argv[1], sys.argv[2]
db = os.path.join(work, "words.db")
if os.path.exists(db):
    os.remove(db)
subprocess.run(
    [binary, "-p", db, "init"], check=True, stdout=subprocess.DEVNULL
)

# Every "<column> ... CHECK (<column> IN ('a', 'b', ...))" in the schema
schema = {}
for (sql,) in sqlite3.connect(db).execute(
    "SELECT sql FROM sqlite_master WHERE type = 'table'"
):
    for column, words in re.findall(r"CHECK \((\w+) IN \(([^)]*)\)\)", sql):
        quoted = re.findall(r"'([^']*)'", words)
        if quoted:  # IN (0, 1) is a number rule, not a word list
            schema[column] = quoted

# Not word lists of their own: the image role and mime, kept by the program
for column in ("role", "mime", "thumbnail_mime", "primary_photo_mime"):
    schema.pop(column, None)

# -H fields lists the columns too, so it needs the database made above
out = subprocess.run(
    [binary, "-p", db, "--json", "-H", "fields"],
    check=True,
    capture_output=True,
).stdout
table = {
    field: [w["word"] for w in words]
    for field, words in json.loads(out)["field_words"].items()
}

# The two hook size columns share the list "hook_size"
for column in ("hook_size_min", "hook_size_max"):
    if schema.pop(column, None) != table.get("hook_size"):
        print("DIFFER %s: schema and hook_size word list" % column)
        sys.exit(1)
table.pop("hook_size", None)

failed = 0
for field in sorted(set(schema) | set(table)):
    if schema.get(field) != table.get(field):
        failed += 1
        print(
            "DIFFER %s\n  schema: %s\n  words:  %s"
            % (field, schema.get(field), table.get(field))
        )

# Every listed word must have a meaning (hook sizes are the exception)
for field, words in json.loads(out)["field_words"].items():
    for w in words:
        if field != "hook_size" and not w.get("meaning"):
            failed += 1
            print("NO MEANING %s: %s" % (field, w["word"]))

print("%d word lists checked, %d problems" % (len(schema) + 1, failed))
sys.exit(1 if failed else 0)
