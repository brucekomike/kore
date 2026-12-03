#!/bin/sh

set -eu

render_png() {
    src="$1"
    size="$2"
    dst="$3"

    if command -v sips >/dev/null 2>&1; then
        if sips -s format png -z "$size" "$size" "$src" --out "$dst" >/dev/null 2>&1; then
            return 0
        fi
    fi
    if command -v rsvg-convert >/dev/null 2>&1; then
        if rsvg-convert -w "$size" -h "$size" "$src" -o "$dst"; then
            return 0
        fi
    fi
    if command -v inkscape >/dev/null 2>&1; then
        if inkscape -w "$size" -h "$size" "$src" -o "$dst" >/dev/null 2>&1; then
            return 0
        fi
    fi
    if command -v magick >/dev/null 2>&1; then
        if magick -background none "$src" -resize "${size}x${size}" "$dst"; then
            return 0
        fi
    fi
    if command -v svg2png >/dev/null 2>&1; then
        if svg2png -w "$size" -h "$size" "$src" "$dst"; then
            return 0
        fi
    fi

    echo "Error: No suitable SVG to PNG converter found (tested: sips, rsvg-convert, inkscape, magick, svg2png)" >&2
    return 1
}

if [ "$#" -eq 0 ]; then
    set -- assets/icons/icon.svg
fi

for svg in "$@"; do
    base=$(basename "$svg" | sed 's/\.[^.]*$//')
    directory=$(dirname "$svg")
    iconset="$directory/$base.iconset"
    output="$directory/$base.icns"

    rm -rf "$iconset"
    mkdir -p "$iconset"
    trap 'rm -rf "$iconset"' EXIT INT TERM

    for params in \
        16,16x16 \
        32,16x16@2x \
        32,32x32 \
        64,32x32@2x \
        128,128x128 \
        256,128x128@2x \
        256,256x256 \
        512,256x256@2x \
        512,512x512 \
        1024,512x512@2x
    do
        size=${params%%,*}
        label=${params#*,}
        render_png "$svg" "$size" "$iconset/icon_$label.png"
    done

    iconutil -c icns "$iconset" -o "$output"
    rm -rf "$iconset"
    trap - EXIT INT TERM
    printf 'Generated %s\n' "$output"
done
