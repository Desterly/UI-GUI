#!/bin/sh
# Turns the font files in source/ into the C files next to this script. Run it again after changing a size.
# Needs Node.js. The converter is downloaded with npx.
set -e
cd "$(dirname "$0")"

# convert NAME WEIGHT SIZE FALLBACK [LETTERS]: the fallback has the symbols, such as arrows.
convert() {
    base="source/saira-semi-condensed-latin"
    if [ "$5" = digits ]; then
        set -- "$1" "$2" "$3" "$4" --font "$base-$2-normal.woff" -r 0x20-0x7E,0xB0
    else
        set -- "$1" "$2" "$3" "$4" --font "$base-$2-normal.woff" -r 0x20-0x7E,0xA0-0xFF,0x2013,0x2014,0x2018-0x201D,0x2022,0x2026,0x2212 \
               --font "$base-ext-$2-normal.woff" -r 0x100-0x17F
    fi
    name=$1; size=$3; fallback=$4
    shift 4
    npx --yes lv_font_conv@1.5.3 "$@" --size "$size" --bpp 4 --format lvgl --no-compress --force-fast-kern-format \
        --lv-include lvgl.h --lv-font-name "font_$name" --lv-fallback "$fallback" -o "$name.c"
    # The command line in the file would name paths of this computer.
    sed -i '/^ \* Opts:/d' "$name.c"
}

convert gauges_small 500 15 lv_font_montserrat_14
convert gauges_body 500 17 lv_font_montserrat_16
convert gauges_strong 600 18 lv_font_montserrat_16
convert gauges_title 700 23 lv_font_montserrat_24
convert gauges_large 700 33 lv_font_montserrat_24 digits
convert gauges_huge 700 42 lv_font_montserrat_24 digits
