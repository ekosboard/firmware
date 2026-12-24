#!/bin/sh
# Stack budget of the week view (fw#84). The week is drawn on the 4096-byte stack of widget_manager_task when a PUT changes the
# widget (widget_manager_task -> update_registered_widget -> calendar_events_resize -> calendar_events_render -> calendar_week_draw ->
# calendar_week_layout -> measure -> LVGL). The first version had 2.3 KB of tables in calendar_week_layout() and overflowed it on the board.
# This compiles the files of that path with -fstack-usage (the flags of the board build: -Os, no sanitizer) and fails when a function
# of the path takes more than its budget, or when the worst chain does. The numbers are those of the host (x86-64, 8-byte pointers):
# an Xtensa frame is smaller (ESP-IDF build of 2026-12-16: layout 560 against 656 here), so the budgets are a safe bound.
# From anywhere: sh run-week-stack.sh. gcc and python3 (stdlib).
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
lv=${LVGL_DIR:-$comp/../../managed_components/lvgl__lvgl}
[ -f "$lv/lvgl.h" ] || lv=$HOME/ekos-firmware/src/managed_components/lvgl__lvgl
if [ ! -f "$lv/lvgl.h" ]; then
    echo "LVGL sources not found (build once, or set LVGL_DIR)" >&2
    exit 2
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/calendar_week_stack.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
for f in calendar_week_layout calendar_week calendar_events; do
    ${CC:-gcc} -std=gnu11 -Os -g0 -w -fstack-usage -DLV_CONF_INCLUDE_SIMPLE -I"$here/render-calendar-week/shim" -I"$here/lvgl_real" \
        -I"$lv" -I"$lv/src" -I"$comp/include" -I"$comp/../filesystem_interface/include" -I"$comp/../UI/include" -I"$comp/../HTTPS_request/include" \
        -I"$comp/../ical/include" -I"$comp/../caldav/include" -c "$comp/widget_utils/$f.c" -o "$tmp/$f.o"
done
python3 -I - "$tmp" <<'PY'
import glob, sys
use = {}
for su in glob.glob(sys.argv[1] + "/*.su"):
    for line in open(su):
        name, size, kind = line.rstrip("\n").split("\t")[0:3]
        use[name.split(":")[-1]] = int(size)

# Budget of each function of the path (host bytes). Why: the stack of the task is 4096 bytes and the unmeasured rest of the chain
# (the task loop, the LVGL calls, ESP_LOGI) took about 1.8 KB on the board; every function below stays well under a quarter of what remains.
budget = {
    "calendar_week_layout": 768,        # was 2272 (Xtensa) with the bars and the event table on the stack: it overflowed
    "calendar_week_draw": 512,
    "calendar_events_render": 512,
    "calendar_events_resize": 128,
    "calendar_week_draw_message": 160,
    "calendar_view_set_frame": 128,
}
# The worst chain from calendar_events_resize down (measures and draw_element are the leaves that follow the layout or the draw).
chain = ["calendar_events_resize", "calendar_events_render", "calendar_week_draw", "calendar_week_layout", "measure_lines"]
chain_budget = 1700
failed = 0
print("stack of the week path (host bytes, -Os):")
for name in chain + ["draw_element", "break_title", "calendar_week_draw_message"]:
    if name not in use:
        print("  %-28s not found (static inline?)" % name)
        continue
    b = budget.get(name)
    ok = b is None or use[name] <= b
    print("  %-28s %5d%s" % (name, use[name], "" if b is None else "  (budget %d)%s" % (b, "" if ok else "  FAIL")))
    failed += 0 if ok else 1
total = sum(use.get(n, 0) for n in chain)
ok = total <= chain_budget
print("  worst chain, sum of the frames: %d (budget %d)%s" % (total, chain_budget, "" if ok else "  FAIL"))
failed += 0 if ok else 1
print("week stack: %d failed" % failed)
sys.exit(1 if failed else 0)
PY
