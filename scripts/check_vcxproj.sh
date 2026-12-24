#!/bin/bash
# Check that Vision.vcxproj and Vision.vcxproj.filters list every file of
# Include/Vision and Source/Vision exactly once, and that no entry points to a
# nonexistent file. Usage: scripts/check_vcxproj.sh   (exit status 0 = OK)
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root" || exit 2
fail=0
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

find Include/Vision Source/Vision -type f | LC_ALL=C sort > "$tmp/disk"

for proj in Vision.vcxproj Vision.vcxproj.filters; do
    grep -oE '<(ClCompile|ClInclude|None|ResourceCompile) Include="[^"]*"' "$proj" |
        sed -E 's/^[^"]*"//; s/"$//; s/^\$\(VISION_PATH\)\\//; s/\\/\//g' |
        LC_ALL=C sort > "$tmp/listed"
    # entries that are not a file of the two trees (e.g. the corrupt "raster\-")
    while IFS= read -r f; do
        if [ ! -f "$f" ]; then
            echo "$proj: entry points to a nonexistent file: $f"
            fail=1
        fi
    done < "$tmp/listed"
    dups="$(uniq -d "$tmp/listed")"
    if [ -n "$dups" ]; then
        echo "$proj: listed more than once:"; echo "$dups" | sed 's/^/    /'
        fail=1
    fi
    missing="$(LC_ALL=C comm -23 "$tmp/disk" <(uniq "$tmp/listed"))"
    if [ -n "$missing" ]; then
        echo "$proj: files missing from the project:"; echo "$missing" | sed 's/^/    /'
        fail=1
    fi
done

# every filters entry of a file needs a <Filter>
awk '/<(ClCompile|ClInclude) Include=.*[^\/]>$/ {open=$0; getline; if ($0 !~ /<Filter>/) {print "Vision.vcxproj.filters: no Filter for " open; bad=1}} END {exit bad}' \
    Vision.vcxproj.filters || fail=1

if [ $fail -eq 0 ]; then echo "check_vcxproj: OK"; fi
exit $fail
