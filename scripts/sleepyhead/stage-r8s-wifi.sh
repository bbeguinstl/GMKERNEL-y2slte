#!/usr/bin/env bash
# Stage only the upstream firmware files used by r8s ath11k.
set -euo pipefail

if [[ $# != 1 || -e "$1" ]]; then
  printf 'Usage: %s NEW_OUTPUT_DIRECTORY\n' "$0" >&2
  exit 1
fi

output="$1"
parent="$(dirname "$output")"
mkdir -p "$parent"
stage="$(mktemp -d "$parent/.r8s-wifi.XXXXXXXX")"
trap 'if [[ -n "$stage" ]]; then rm -rf -- "$stage"; fi' EXIT
source_ref=dd9a6434bc6662da41402d537ce49b0c1b966c86
repository='https://gitlab.com/api/v4/projects/kernel-firmware%2Flinux-firmware/repository'
file_dir=vendor/firmware/ath11k/QCA6390/hw2.0
mkdir -p "$stage/$file_dir" "$stage/licenses"

while read -r destination blob; do
  curl --fail --silent --show-error --location --retry 2 --max-time 60 \
    "$repository/blobs/$blob/raw" -o "$stage/$destination"
  if [[ "$(git hash-object "$stage/$destination")" != "$blob" ]]; then
    printf 'Unexpected firmware contents for %s\n' "$destination" >&2
    exit 1
  fi
done <<'BLOBS'
vendor/firmware/ath11k/QCA6390/hw2.0/amss.bin 95bab09e0575a5533bca407bbc0401cb2af0b85d
vendor/firmware/ath11k/QCA6390/hw2.0/board-2.bin 30c97a57feb581ee12f880e3c70cacd8f5ac15a8
vendor/firmware/ath11k/QCA6390/hw2.0/m3.bin 39f0dfec42d6531836866a97c8153ae0a73356bd
licenses/Notice-QCA6390.txt fd4fa45f559ed6e1dfa41da8681ea00df717601e
licenses/LICENSE.QualcommAtheros-ath10k c68935c11adf858abd0de3bbf7a2f53d0be33699
BLOBS

printf '%s\n' "$source_ref" > "$stage/linux-firmware-commit"
(
  cd "$stage"
  sha256sum "$file_dir"/* licenses/* linux-firmware-commit > SHA256SUMS
)
mv -T "$stage" "$output"
stage=
