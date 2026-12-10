#!/bin/sh
set -eu

work=$(mktemp -d)
cd "$work"
trap 'rm -f source source-link target delta saved-delta out err; rmdir "$work"' EXIT
printf 'original source\n' > source
printf 'decoded target\n' > target
"$1" -ae -S none -s source target delta
cp delta saved-delta
ln source source-link

for cli in "$@"; do
  for output in delta source-link; do
    if "$cli" -fd -s source delta "$output" 2>err; then
      echo "unexpected overwrite of $output" >&2
      exit 1
    fi
    grep -F "refusing to overwrite an input file: $output" err
    cmp delta saved-delta
    printf 'original source\n' | cmp - source
  done

  printf 'previous contents are longer than the target\n' > out
  "$cli" -fd -s source delta out
  cmp target out
done
