#!/bin/sh
# Host render of the real side_bar.c on the real LVGL (the managed component of the worktree), compared with the design
# images round3/sb_*.png. From anywhere: sh run-render.sh [out-dir]. Needs gcc and python3. LVGL is compiled once into
# $TMPDIR/sidebar_lvgl (kept between runs). Exit status 0 = every compared strip is identical to the design.
#   SCENARIOS    the scenarios to run, "name design-image zones [arguments of the harness]" separated by ";" (default: the states of the design that the code can draw)
#   EKOS_LVGL    the LVGL sources (default: the managed component of the tree, else the one of ~/ekos-firmware)
#   EKOS_DESIGN  the folder of the design images (default ~/ekos-recovery/design/round3)
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../../../../.." && pwd)
lv=${EKOS_LVGL:-$src/managed_components/lvgl__lvgl}
[ -d "$lv" ] || lv=$HOME/ekos-firmware/src/managed_components/lvgl__lvgl
design=${EKOS_DESIGN:-$HOME/ekos-recovery/design/round3}
out=${1:-${TMPDIR:-/tmp}/sidebar_render}
objs=${TMPDIR:-/tmp}/sidebar_lvgl
scenarios=${SCENARIOS:-"ecran1 sb_01_ecran1.png nav,status,last;ecran2 sb_02_ecran2.png nav,status,last;ecran3 sb_03_ecran3.png nav,status,last;config sb_04_config.png nav,status,last;wifi sb_05_wifi.png nav,status,last;batterie sb_06_batterie.png nav,status,last;deux sb_07_deux.png nav,status,last;un sb_08_un.png nav,status,last;sansdonnees sb_01_ecran1.png nav;alertes sb_05_wifi.png nav,status,last"}
mkdir -p "$out" "$objs"
comp=$src/components
cflags="-std=gnu11 -O1 -g0 -w -DLV_CONF_INCLUDE_SIMPLE $EKOS_RENDER_DEFS -I$here/shim -I$lv -I$lv/src -I$comp/UI/include -I$comp/widgets/include -I$comp/screen_manager/include -I$comp/data_providers/include -I$comp/filesystem_interface/include"
if [ ! -f "$objs/lvgl.a" ]; then
    find "$lv/src" -name '*.c' | xargs -P 8 -I{} sh -c 'o='"$objs"'/$(echo {} | md5sum | cut -c1-12).o; gcc '"$cflags"' -c {} -o $o'
    ar rcs "$objs/lvgl.a" "$objs"/*.o
fi
fonts=""
for f in roboto_reg_14 roboto_reg_16 roboto_reg_28 roboto_bold_16 roboto_bold_28; do fonts="$fonts $comp/UI/font/font_C/$f.c"; done
for f in symbol_nerdfont_16 symbol_nerdfont_22 symbol_nerdfont_24 symbol_nerdfont_28; do fonts="$fonts $comp/UI/font/font_icons/$f.c"; done
gcc $cflags "$here/harness.c" "$comp/widgets/widget/side_bar.c" "$comp/widgets/widget_utils/side_bar_model.c" "$comp/widgets/widget_utils/side_bar_status.c" "$comp/filesystem_interface/time_format.c" $fonts "$objs/lvgl.a" -lm -o "$out/harness"
fail=0
old_ifs=$IFS
IFS=';'
for s in $scenarios; do
    IFS=$old_ifs
    set -- $s
    name=$1; image=$2; zones=$3; shift 3
    "$out/harness" "$name" "$out/$name.pbm" "$@" > "$out/$name.log"
    python3 "$here/compare.py" "$design/$image" "$out/$name.pbm" "$out/$name.png" "$zones" || fail=1
    IFS=';'
done
IFS=$old_ifs
exit $fail
