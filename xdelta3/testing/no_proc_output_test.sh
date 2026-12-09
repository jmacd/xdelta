#!/bin/sh
# Run inside a private Linux mount namespace with /proc hidden.
set -eu

if [ -e /proc/self/fd ]; then
  echo "no_proc_output_test: /proc/self/fd is still available" >&2
  exit 1
fi

work=$(mktemp -d)
writer=
cleanup() {
  if [ -n "$writer" ] && kill -0 "$writer" 2>/dev/null; then
    kill "$writer"
  fi
  rm -f "$work/target" "$work/delta" "$work/input" "$work/existing" \
        "$work/link" "$work/new"
  rmdir "$work"
}
trap cleanup EXIT
printf 'decoded bytes\n' > "$work/target"
"$1" -ae -S none "$work/target" "$work/delta"
mkfifo "$work/input"
ln -s new "$work/link"

for cli in "$@"; do
  printf 'old output longer than the reconstruction\n' > "$work/existing"
  cat "$work/delta" > "$work/input" &
  writer=$!
  "$cli" -fd "$work/input" "$work/existing"
  wait "$writer"
  writer=
  cmp "$work/target" "$work/existing"

  "$cli" -fd "$work/delta" "$work/link"
  test -L "$work/link"
  cmp "$work/target" "$work/new"
  rm "$work/new"
done
