#!/usr/bin/env bash
# publish-mirror-release.sh <tag> <notes.md> <dmg>
#
# Mirrors a release onto the two non-GitHub forges (Codeberg, Forgejo), which is how the
# PureDarwin .dmg reaches every mirror: CI only publishes to GitHub.
#
# Credentials come from git's own credential store for each host, so no token is ever
# written to disk here.  They are passed to curl through a config file on stdin
# (`curl -K -`) rather than argv, where any same-uid process could read them from /proc.
#
# The asset name differs per forge because that is what each already carries for
# earlier releases: Codeberg uses the GitHub file name, Forgejo uses the
# quester-v<ver>-puredarwin-x86_64.dmg convention.
set -uo pipefail

TAG=${1:?usage: publish-mirror-release.sh <tag> <notes.md> <dmg>}
NOTES=${2:?missing notes file}
DMG=${3:?missing dmg path}
VERSION=${TAG#v}
# Both mirrors are Gitea-derived, so the range separator is "..." and the base has to be
# the previous tag; fall back to an explicit PREV= when run outside the clone.
PREV=${PREV:-$(git describe --tags --abbrev=0 "$TAG^" 2>/dev/null || true)}

GH_OWNER=anoraktrend
CB_OWNER=anoraktrend
FJ_OWNER=lucy
FJ_HOST=git.helltop.net

DMG=$(realpath -- "$DMG" 2>/dev/null || printf '%s' "$DMG")
for f in "$NOTES" "$DMG"; do
  [[ -f $f ]] || { echo "missing file: $f" >&2; exit 1; }
done

RESP=$(mktemp) || exit 1
trap 'rm -f "$RESP"' EXIT

token_for() {
  printf 'protocol=https\nhost=%s\n\n' "$1" |
    GIT_TERMINAL_PROMPT=0 git credential fill 2>/dev/null |
    sed -n 's/^password=//p' | head -n 1
}

# api <host> <token> <method> <path> [curl-extra-args...]
api() {
  local host=$1 tok=$2 method=$3 path=$4; shift 4
  local tok_cfg; tok_cfg=$(printf '%s' "$tok" | sed 's/\\/\\\\/g')
  curl -sS -o "$RESP" -w '%{http_code}' -K - "$@" <<CFG
url = "https://$host$path"
request = "$method"
header = "Authorization: token $tok_cfg"
CFG
}

release_payload() {
  python3 - "$1" "$2" "$3" "$4" <<'PY'
import json, re, sys
notes, compare, tag, title = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
text = open(notes, encoding="utf-8").read()
line = "**Full Changelog**: " + compare
if re.search(r"\*\*Full Changelog\*\*: .*", text):
    text = re.sub(r"\*\*Full Changelog\*\*: .*", line, text.rstrip())
else:
    text = (text.rstrip() + "\n\n" + line).lstrip()
print(json.dumps({"tag_name": tag, "name": title, "body": text,
                  "draft": False, "prerelease": False}))
PY
}

publish() {                       # publish <label> <host> <repo> <compare> <asset-name>
  local label=$1 host=$2 repo=$3 compare=$4 asset=$5
  local tok; tok=$(token_for "$host")
  if [[ -z $tok ]]; then
    echo "!! $label: no live credential for $host - run: printf 'protocol=https\\nhost=$host\\n\\n' | git credential fill" >&2
    return 1
  fi

  local code rid
  code=$(api "$host" "$tok" GET "/api/v1/repos/$repo/releases/tags/$TAG")
  if [[ $code == 200 ]]; then
    rid=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['id'])" "$RESP")
    echo "== $label: release $rid exists =="
  else
    echo "== $label: creating release for $TAG =="
    code=$(api "$host" "$tok" POST "/api/v1/repos/$repo/releases" \
      --header "Content-Type: application/json" \
      --data-binary "$(release_payload "$NOTES" "$compare" "$TAG" "Quester $VERSION")")
    [[ $code =~ ^2 ]] || { echo "!! $label: create failed ($code): $(head -c 200 "$RESP")" >&2; return 1; }
    rid=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['id'])" "$RESP")
  fi

  # Notes: CI wrote them on GitHub only, so (re)state them everywhere, including when the
  # release already existed with an auto-generated body.
  code=$(api "$host" "$tok" PATCH "/api/v1/repos/$repo/releases/$rid" \
    --header "Content-Type: application/json" \
    --data-binary "$(release_payload "$NOTES" "$compare" "$TAG" "Quester $VERSION")")
  echo "   notes: HTTP $code"

  # Asset: replace a stale one with the same name instead of stacking duplicates.
  code=$(api "$host" "$tok" GET "/api/v1/repos/$repo/releases/$rid/assets")
  local old; old=$(python3 - "$asset" "$RESP" <<'PY'
import json, sys
try:
    rows = json.load(open(sys.argv[2]))
except Exception:
    rows = []
for a in rows if isinstance(rows, list) else []:
    if a["name"] == sys.argv[1]:
        print(a["id"]); break
PY
)
  if [[ -n $old ]]; then
    echo "   replacing existing asset id $old"
    code=$(api "$host" "$tok" DELETE "/api/v1/repos/$repo/releases/$rid/assets/$old")
    [[ $code =~ ^2 ]] || { echo "!! $label: delete old asset failed ($code): $(head -c 200 "$RESP")" >&2; return 1; }
  fi
  code=$(api "$host" "$tok" POST "/api/v1/repos/$repo/releases/$rid/assets?name=$asset" \
    -F "attachment=@$DMG")
  [[ $code =~ ^2 ]] || { echo "!! $label: asset upload failed ($code): $(head -c 200 "$RESP")" >&2; return 1; }
  echo "   asset $asset: HTTP $code"
  echo "== $label: https://$host/$repo/releases/tag/$TAG =="
}

if [[ -z $PREV ]]; then
  echo "!! cannot determine the previous tag for $TAG; pass PREV=<tag>" >&2
  exit 1
fi
echo "== mirroring $TAG (from $PREV) =="

publish "codeberg" codeberg.org "anoraktrend/quester" \
  "https://codeberg.org/$CB_OWNER/quester/compare/$PREV...$TAG" \
  "Quester-$VERSION-PureDarwin.dmg"

publish "forgejo" "$FJ_HOST" "lucy/quester" \
  "https://$FJ_HOST/$FJ_OWNER/quester/compare/$PREV...$TAG" \
  "quester-v$VERSION-puredarwin-x86_64.dmg"
