#!/usr/bin/env bash
set -euo pipefail

ref="${1:?A GitHub branch or tag ref is required}"
case "$ref" in
  refs/heads/*|refs/tags/*) git check-ref-format "$ref" ;;
  *) echo "Expected refs/heads/... or refs/tags/...: $ref" >&2; exit 1 ;;
esac
: "${ATOMGIT_TOKEN:?ATOMGIT_TOKEN is required}"

git fetch --no-tags origin "$ref"
oid="$(git rev-parse FETCH_HEAD)"
if [[ -n "${2:-}" && "$(git rev-parse "$oid^{commit}")" != "$2" ]]; then
  echo "GitHub ref $ref changed after the release commit was verified." >&2
  exit 1
fi

askpass="$(mktemp)"
trap 'rm -f "$askpass"' EXIT
cat > "$askpass" <<'EOF'
#!/bin/sh
printf '%s\n' "$ATOMGIT_TOKEN"
EOF
chmod 700 "$askpass"

remote=https://atomgit.com/Inginnng/EditHere.git
GIT_ASKPASS="$askpass" GIT_TERMINAL_PROMPT=0 git \
  -c credential.helper= -c credential.username=Inginnng \
  push --no-follow-tags "$remote" "$oid:$ref"

git ls-remote --exit-code "$remote" "$ref" |
  awk -v oid="$oid" -v ref="$ref" '$1 == oid && $2 == ref { found = 1 } END { exit !found }'
printf 'Verified AtomGit ref %s at %s\n' "$ref" "$oid"
