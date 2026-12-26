#!/bin/sh
# Verify bzapfast release downloads against SHA256SUMS.
# Put the files you downloaded next to SHA256SUMS and run:  sh verify-release.sh
set -eu

list=SHA256SUMS
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ ! -f "$list" ] && [ -f "$here/SHA256SUMS" ]; then
    list="$here/SHA256SUMS"
fi
if [ ! -f "$list" ]; then
    echo "SHA256SUMS not found; download it from the same release." >&2
    exit 1
fi

if command -v sha256sum >/dev/null 2>&1; then
    hash_of() { sha256sum "$1" | cut -d' ' -f1; }
elif command -v shasum >/dev/null 2>&1; then
    hash_of() { shasum -a 256 "$1" | cut -d' ' -f1; }
elif command -v openssl >/dev/null 2>&1; then
    hash_of() { openssl dgst -sha256 -r "$1" | cut -d' ' -f1; }
else
    echo "no SHA-256 tool found (need sha256sum, shasum or openssl)" >&2
    exit 1
fi

checked=0
failed=0
while read -r expected name; do
    [ -n "${expected:-}" ] || continue
    case "$expected" in \#*) continue ;; esac
    path=$name
    if [ ! -f "$path" ] && [ -f "$(dirname -- "$list")/$name" ]; then
        path="$(dirname -- "$list")/$name"
    fi
    [ -f "$path" ] || continue
    checked=$((checked + 1))
    if [ "$(hash_of "$path")" = "$expected" ]; then
        echo "ok  $name"
    else
        echo "BAD $name" >&2
        failed=$((failed + 1))
    fi
done < "$list"

if [ "$checked" -eq 0 ]; then
    echo "no listed files found; download a release file first." >&2
    exit 1
fi
if [ "$failed" -ne 0 ]; then
    echo "$failed of $checked file(s) do not match SHA256SUMS" >&2
    exit 1
fi
echo "$checked file(s) verified"
