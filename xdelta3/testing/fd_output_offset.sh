#!/bin/sh
set -eu

encoder=$1
decoder=$2
dir=$3
mkdir -p "$dir"
printf 'decoded bytes\n' > "$dir/target"
"$encoder" -fae -S none "$dir/target" "$dir/delta"

for cli in "$encoder" "$decoder"; do
  {
    # Leave a non-append descriptor positioned past the end of the target.
    printf 'old destination longer than the expected reconstruction\n' >&3
    "$cli" -fd "$dir/delta" /dev/fd/3
  } 3>"$dir/output"
  cmp "$dir/target" "$dir/output"
done
