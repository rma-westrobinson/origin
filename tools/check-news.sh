#!/bin/bash
# tools/check-news.sh : a version ships with its words. Settings > About > What's new reads assets/whatsnew.json, and
# the update's own page shows the "- " lines of docs/release-notes/<version>.md (src/core/update.c, notes_from).
set -euo pipefail
cd "$(dirname "$0")/.."
V="$(tr -d '[:space:]' < VERSION)"
W="$(python3 -c 'import json; j=json.load(open("assets/whatsnew.json", encoding="utf-8")); assert j["items"]; print(j["version"])')"
[ "$W" = "$V" ] || { echo "assets/whatsnew.json is for $W, not $V" >&2; exit 1; }
grep -qE '^- .' "docs/release-notes/$V.md" || { echo "docs/release-notes/$V.md needs a line that starts with \"- \"" >&2; exit 1; }
echo "news for $V: all there"
