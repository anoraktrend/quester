#!/usr/bin/env bash
# publish-mirror-release.sh <tag> <notes.md> <dmg>
#
# Mirrors a release onto the two non-GitHub forges (Codeberg, Forgejo).  CI only ever
# publishes to GitHub, so without this the mirrors carry nothing (or only a hand-uploaded
# PureDarwin image) and a user who clones from Codeberg has no binaries to download.
#
# Two things are uploaded per forge: the locally built PureDarwin .dmg, and every asset the
# GitHub release has (linux glibc/musl tarballs, the macOS zip), pulled from GitHub and
# pushed on.  ONLY=dmg or ONLY=ci narrows it to one of the two.  FORGES= narrows which
# mirrors are touched (default: codeberg forgejo).
#
# Credentials come from git's own credential store for each host, so no token is ever
# written to disk here.  They reach curl through a config file on stdin (`curl -K -`)
# rather than argv, where any same-uid process could read them from /proc.
#
# The PD asset name differs per forge because that is what each already carries for
# earlier releases: Codeberg uses the GitHub file name, Forgejo uses the
# quester-v<ver>-puredarwin-x86_64.dmg convention.
set -uo pipefail

TAG=${1:?usage: publish-mirror-release.sh <tag> <notes.md> <dmg>}
NOTES=${2:?missing notes file}
DMG=${3:?missing dmg path}
VERSION=${TAG#v}
ONLY=${ONLY:-all}
# Which mirrors to touch.  Override for a single-forge retry: FORGES=forgejo.
FORGES=${FORGES:-codeberg forgejo}
# Both mirrors are Gitea-derived, so the range separator is "..." and the base has to be
# the previous tag; fall back to an explicit PREV= when run outside the clone.
PREV=${PREV:-$(git describe --tags --abbrev=0 "$TAG^" 2>/dev/null)}

GH_OWNER=anoraktrend
GH_REPO="$GH_OWNER/quester"
CB_OWNER=anoraktrend
FJ_OWNER=lucy
FJ_HOST=git.helltop.net

DMG=$(realpath -- "$DMG" 2>/dev/null || printf '%s' "$DMG")
for f in "$NOTES" "$DMG"; do
  [[ -f $f ]] || { echo "missing file: $f" >&2; exit 1; }
done

RESP=$(mktemp) || exit 1
WORK=$(mktemp -d) || exit 1
trap 'rm -f "$RESP"; rm -rf "$WORK"' EXIT

token_for() {
  printf 'protocol=https\nhost=%s\n\n' "$1" |
    GIT_TERMINAL_PROMPT=0 git credential fill 2>/dev/null |
    sed -n 's/^password=//p' | head -n 1
}

user_for() {
  printf 'protocol=https\nhost=%s\n\n' "$1" |
    GIT_TERMINAL_PROMPT=0 git credential fill 2>/dev/null |
    sed -n 's/^username=//p' | head -n 1
}

# The stored secret is whatever the user approved: on Codeberg that is an API token, on this
# Forgejo it is the account password.  Gitea-derived APIs accept a token in the `Authorization:
# token` header but a password *only* as HTTP Basic, so a hardcoded token header 401s against a
# password.  Try the token form once per host and remember the form that worked.
declare -A AUTH_MODE=()
declare -A USER_FOR=()

# api <host> <token> <method> <path> [curl-extra-args...]
api() {
  local host=$1 tok=$2 method=$3 path=$4; shift 4
  local tok_cfg auth mode=${AUTH_MODE[$host]:-token} code
  tok_cfg=$(printf '%s' "$tok" | sed 's/\\/\\\\/g')
  case $mode in
    basic) auth="Authorization: Basic $(printf '%s' "${USER_FOR[$host]}:$tok_cfg" | base64 -w0)" ;;
    *)     auth="Authorization: token $tok_cfg" ;;
  esac
  code=$(curl -sS -o "$RESP" -w '%{http_code}' -K - "$@" <<CFG
url = "https://$host$path"
request = "$method"
header = "$auth"
CFG
)
  if [[ $code == 401 && $mode == token && -n ${USER_FOR[$host]:-} ]]; then
    AUTH_MODE[$host]=basic
    api "$host" "$tok" "$method" "$path" "$@"
  else
    printf '%s' "$code"
  fi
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

# ensure_asset <host> <repo> <release-id> <token> <name> <path>
# Uploads unless the forge already holds that name at the same size.  Re-uploading a
# byte-identical asset is not harmless: the delete + create gives it a new attachment id,
# so any link already shared for that release breaks for no gain.
ensure_asset() {
  local host=$1 repo=$2 rid=$3 tok=$4 name=$5 path=$6
  local size want code
  size=$(stat -c %s "$path")
  api "$host" "$tok" GET "/api/v1/repos/$repo/releases/$rid/assets" >/dev/null
  want=$(python3 - "$name" "$RESP" <<'PY'
import json, sys
try:
    rows = json.load(open(sys.argv[2]))
except Exception:
    rows = []
for a in rows if isinstance(rows, list) else []:
    if a["name"] == sys.argv[1]:
        print(a["id"], a.get("size", -1))
        break
PY
)
  if [[ -n $want && ${want##* } == "$size" ]]; then
    echo "   $name: already there ($size B), keeping its URL"
    return 0
  fi
  if [[ -n $want ]]; then
    echo "   $name: replacing stale asset id ${want%% *} (${want##* } B -> $size B)"
    code=$(api "$host" "$tok" DELETE "/api/v1/repos/$repo/releases/$rid/assets/${want%% *}")
    [[ $code =~ ^2 ]] || { echo "!! delete stale asset failed ($code): $(head -c 160 "$RESP")" >&2; return 1; }
  fi
  code=$(api "$host" "$tok" POST "/api/v1/repos/$repo/releases/$rid/assets?name=$name" \
    -F "attachment=@$path")
  [[ $code =~ ^2 ]] || { echo "!! upload failed ($code): $(head -c 160 "$RESP")" >&2; return 1; }
  echo "   $name: uploaded $size B"
}

# ensure_release <label> <host> <repo> <compare> -> echoes the release id on stdout
ensure_release() {
  local label=$1 host=$2 repo=$3 compare=$4 tok=$5 code rid
  code=$(api "$host" "$tok" GET "/api/v1/repos/$repo/releases/tags/$TAG")
  if [[ $code == 200 ]]; then
    rid=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['id'])" "$RESP")
    echo "== $label: release $rid exists ==" >&2
  else
    echo "== $label: creating release for $TAG ==" >&2
    code=$(api "$host" "$tok" POST "/api/v1/repos/$repo/releases" \
      --header "Content-Type: application/json" \
      --data-binary "$(release_payload "$NOTES" "$compare" "$TAG" "Quester $VERSION")")
    [[ $code =~ ^2 ]] || { echo "!! $label: create failed ($code): $(head -c 200 "$RESP")" >&2; return 1; }
    rid=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['id'])" "$RESP")
  fi
  # Notes: CI writes them on GitHub only, so state them everywhere, including when the
  # release already existed with an auto-generated body.
  code=$(api "$host" "$tok" PATCH "/api/v1/repos/$repo/releases/$rid" \
    --header "Content-Type: application/json" \
    --data-binary "$(release_payload "$NOTES" "$compare" "$TAG" "Quester $VERSION")")
  echo "   notes: HTTP $code" >&2
  printf '%s' "$rid"
}

# ci_assets -> name<TAB>size per asset on the GitHub release
ci_assets() {
  gh api "repos/$GH_REPO/releases/tags/$TAG" \
    --jq '.assets[] | [.name, (.size|tostring)] | @tsv' 2>/dev/null
}

publish() {                       # publish <label> <host> <repo> <compare> <pd-asset-name>
  local label=$1 host=$2 repo=$3 compare=$4 pdname=$5
  local tok rid name size
  tok=$(token_for "$host")
  USER_FOR[$host]=$(user_for "$host")
  if [[ -z $tok ]]; then
    echo "!! $label: no live credential for $host - run: printf 'protocol=https\\nhost=$host\\n\\n' | git credential fill" >&2
    return 1
  fi
  rid=$(ensure_release "$label" "$host" "$repo" "$compare" "$tok") || return 1

  if [[ $ONLY != ci ]]; then
    ensure_asset "$host" "$repo" "$rid" "$tok" "$pdname" "$DMG" || return 1
  fi
  if [[ $ONLY != dmg ]]; then
    echo "== $label: mirroring the CI-built assets from GitHub =="
    while IFS=$'\t' read -r name size; do
      [[ -n $name ]] || continue
      # The PureDarwin image comes from the local build, never from GitHub: GitHub has it
      # only because this script put it there, and re-fetching would hide which build is
      # authoritative if the two ever diverge.
      [[ $name == *PureDarwin* ]] && continue
      if ! timeout 600 gh release download "$TAG" -p "$name" -D "$WORK" --clobber >/dev/null 2>&1; then
        echo "!! $label: could not fetch $name from GitHub" >&2
        return 1
      fi
      if [[ $(stat -c %s "$WORK/$name") != "$size" ]]; then
        echo "!! $label: $name size changed in transit ($size -> $(stat -c %s "$WORK/$name"))" >&2
        return 1
      fi
      ensure_asset "$host" "$repo" "$rid" "$tok" "$name" "$WORK/$name" || return 1
      rm -f "$WORK/$name"
    done < <(ci_assets)
  fi
  echo "== $label: https://$host/$repo/releases/tag/$TAG =="
}

if [[ -z ${PREV:-} ]]; then
  echo "!! cannot determine the previous tag for $TAG; pass PREV=<tag>" >&2
  exit 1
fi
command -v gh >/dev/null || { echo "!! gh is required to read the CI assets" >&2; exit 1; }
echo "== mirroring $TAG (from $PREV), ONLY=$ONLY FORGES=$FORGES =="

# Both publishes are idempotent (ensure_release looks up by tag, ensure_asset compares name+size),
# but a mirror is allowed to be down or rate-limiting while the other is fine - Codeberg throws
# intermittent HTTP 504s - so which forges to touch is selectable.  A skipped forge is not an error;
# a failed one is, so the exit status still reflects whether anything actually broke.
rc=0
for forge in $FORGES; do
  case "$forge" in
    codeberg)
      publish "codeberg" codeberg.org "anoraktrend/quester" \
        "https://codeberg.org/$CB_OWNER/quester/compare/$PREV...$TAG" \
        "Quester-$VERSION-PureDarwin.dmg" || rc=1
      ;;
    forgejo)
      publish "forgejo" "$FJ_HOST" "lucy/quester" \
        "https://$FJ_HOST/$FJ_OWNER/quester/compare/$PREV...$TAG" \
        "quester-v$VERSION-puredarwin-x86_64.dmg" || rc=1
      ;;
    *) echo "!! unknown forge: $forge (want: codeberg forgejo)" >&2; rc=1 ;;
  esac
done
exit $rc
