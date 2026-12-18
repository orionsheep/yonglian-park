#!/bin/zsh
set -eu
cd "${0:A:h}"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test" "$tmp/feed.json" "$tmp/feed.json.tmp"; rmdir "$tmp"' EXIT
xcrun clang++ -arch arm64 -O1 -std=c++20 -fobjc-arc -mmacosx-version-min=14.0 -Wall -DYL_WINTER=1 -DYL_ACCESS=1 -framework Metal -framework Foundation -framework Cocoa -framework QuartzCore -framework CoreGraphics -framework ImageIO -framework UniformTypeIdentifiers studytest.mm -o "$tmp/test"

if [[ -n "${PYTHON:-}" ]]; then
 export YL_CROWD_FILE="$tmp/feed.json"
 "$PYTHON" -B ../vision/multicam.py --out "$YL_CROWD_FILE"
else
 unset YL_CROWD_FILE
fi
"$tmp/test" fixtures
if [[ -n "${PYTHON:-}" ]]; then
 "$PYTHON" -c 'import json,sys; f=sys.argv[1]; d=json.load(open(f)); d["expiresAt"]=1; json.dump(d,open(f,"w"))' "$YL_CROWD_FILE"
 "$tmp/test" fixtures expired
 echo "过期点位已清空"
fi
