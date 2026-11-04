#!/usr/bin/env bash
# Скачивает образы OpenWrt и их манифесты по списку из images.txt
# и сверяет образы с sha256sums из того же каталога на сервере.
#
#   bench/fetch.sh [список] [куда]
#
# По умолчанию список — bench/images.txt, каталог — bench/images/.
# Уже скачанный файл с верной суммой второй раз не качается.

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
list="${1:-$here/images.txt}"
out="${2:-$here/images}"
mirror="${OPENWRT_MIRROR:-https://downloads.openwrt.org}"

mkdir -p "$out"

fail=0
while read -r name dir image manifest; do
    case "$name" in ''|'#'*) continue ;; esac

    dest="$out/$name"
    mkdir -p "$dest"
    base="$mirror/$dir"

    sums="$(curl -fsSL "$base/sha256sums")"
    want="$(printf '%s\n' "$sums" | awk -v f="*$image" '$2 == f || $2 == substr(f, 2) { print $1 }')"
    if [ -z "$want" ]; then
        echo "$name: в sha256sums нет $image" >&2
        fail=1
        continue
    fi

    if [ -f "$dest/$image" ] && [ "$(sha256sum "$dest/$image" | cut -d' ' -f1)" = "$want" ]; then
        echo "$name: уже есть"
    else
        echo "$name: качаю $image"
        curl -fL --retry 3 -o "$dest/$image.part" "$base/$image"
        got="$(sha256sum "$dest/$image.part" | cut -d' ' -f1)"
        if [ "$got" != "$want" ]; then
            echo "$name: сумма не сошлась: $got, ждали $want" >&2
            rm -f "$dest/$image.part"
            fail=1
            continue
        fi
        mv "$dest/$image.part" "$dest/$image"
    fi

    curl -fsSL -o "$dest/$manifest" "$base/$manifest"
    printf '%s  %s\n' "$want" "$image" > "$dest/sha256"
    echo "$name: ок"
done < "$list"

exit "$fail"
