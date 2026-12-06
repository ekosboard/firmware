#!/usr/bin/env python3
"""Differential test of the ical component against python-dateutil and zoneinfo (the IANA database of the host).

Random feeds (time zones with their VTIMEZONE blocks, UTC and floating times, all-day events, weekly / monthly /
yearly rules, COUNT / UNTIL, EXDATE, moved and cancelled occurrences), expanded by dateutil, compared with what
ical_cli prints. Everything is synthetic.

  python3 diff_dateutil.py <ical_cli> [cases] [seed]

Needs python-dateutil (the rules) and zoneinfo. Exit status 0 when every case agrees."""
import random, subprocess, sys, tempfile, os
from datetime import datetime, timedelta, timezone, date, time
from zoneinfo import ZoneInfo
from dateutil.rrule import rrulestr

UTC = timezone.utc
ZONES = {
    "Europe/Paris": ("CET-1CEST,M3.5.0,M10.5.0/3", """BEGIN:VTIMEZONE
TZID:Europe/Paris
BEGIN:DAYLIGHT
TZOFFSETFROM:+0100
TZOFFSETTO:+0200
TZNAME:CEST
DTSTART:19700329T020000
RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU
END:DAYLIGHT
BEGIN:STANDARD
TZOFFSETFROM:+0200
TZOFFSETTO:+0100
TZNAME:CET
DTSTART:19701025T030000
RRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU
END:STANDARD
END:VTIMEZONE"""),
    "America/New_York": ("EST5EDT,M3.2.0,M11.1.0", """BEGIN:VTIMEZONE
TZID:America/New_York
BEGIN:DAYLIGHT
TZOFFSETFROM:-0500
TZOFFSETTO:-0400
TZNAME:EDT
DTSTART:20070311T020000
RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU
END:DAYLIGHT
BEGIN:STANDARD
TZOFFSETFROM:-0400
TZOFFSETTO:-0500
TZNAME:EST
DTSTART:20071104T020000
RRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=1SU
END:STANDARD
END:VTIMEZONE"""),
    "Australia/Sydney": ("AEST-10AEDT,M10.1.0,M4.1.0/3", """BEGIN:VTIMEZONE
TZID:Australia/Sydney
BEGIN:STANDARD
TZOFFSETFROM:+1100
TZOFFSETTO:+1000
TZNAME:AEST
DTSTART:20080406T030000
RRULE:FREQ=YEARLY;BYMONTH=4;BYDAY=1SU
END:STANDARD
BEGIN:DAYLIGHT
TZOFFSETFROM:+1000
TZOFFSETTO:+1100
TZNAME:AEDT
DTSTART:20081005T020000
RRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=1SU
END:DAYLIGHT
END:VTIMEZONE"""),
    "Asia/Kolkata": ("IST-5:30", """BEGIN:VTIMEZONE
TZID:Asia/Kolkata
BEGIN:STANDARD
TZOFFSETFROM:+0530
TZOFFSETTO:+0530
TZNAME:IST
DTSTART:19700101T000000
END:STANDARD
END:VTIMEZONE"""),
}
BOARDS = ["CET-1CEST,M3.5.0,M10.5.0/3", "EST5EDT,M3.2.0,M11.1.0", "AEST-10AEDT,M10.1.0,M4.1.0/3", "IST-5:30", "UTC0"]
BOARD_ZI = {"CET-1CEST,M3.5.0,M10.5.0/3": "Europe/Paris", "EST5EDT,M3.2.0,M11.1.0": "America/New_York",
            "AEST-10AEDT,M10.1.0,M4.1.0/3": "Australia/Sydney", "IST-5:30": "Asia/Kolkata", "UTC0": "UTC"}
DAYS = ["MO", "TU", "WE", "TH", "FR", "SA", "SU"]


def fmt(dt):  # naive wall
    return dt.strftime("%Y%m%dT%H%M%S")


def make_rrule(rnd, dtstart_naive, kind):
    """returns the RRULE text or None; kind in tz, utc, float, date"""
    freq = rnd.choice(["DAILY", "WEEKLY", "WEEKLY", "MONTHLY", "MONTHLY", "YEARLY"])
    parts = ["FREQ=" + freq]
    if rnd.random() < 0.3:
        parts.append("INTERVAL=%d" % rnd.choice([2, 3]))
    wd = DAYS[dtstart_naive.weekday()]
    if freq == "DAILY":
        r = rnd.random()
        if r < 0.2:
            parts.append("BYDAY=" + ",".join(rnd.sample(DAYS, rnd.randint(1, 5))))
        elif r < 0.3:
            parts.append("BYMONTH=" + ",".join(str(m) for m in sorted(rnd.sample(range(1, 13), rnd.randint(1, 4)))))
    elif freq == "WEEKLY":
        r = rnd.random()
        if r < 0.7:
            days = set(rnd.sample(DAYS, rnd.randint(1, 4)))
            days.add(wd)
            parts.append("BYDAY=" + ",".join(sorted(days, key=DAYS.index)))
        if rnd.random() < 0.3:
            parts.append("WKST=" + rnd.choice(["SU", "MO", "TU"]))
    elif freq == "MONTHLY":
        r = rnd.random()
        if r < 0.25:
            parts.append("BYMONTHDAY=" + ",".join(str(x) for x in sorted(rnd.sample([1, 5, 15, 28, 29, 30, 31, -1, -2], rnd.randint(1, 3)))))
        elif r < 0.55:
            parts.append("BYDAY=%s%s" % (rnd.choice(["1", "2", "3", "4", "-1", "-2"]), rnd.choice(DAYS)))
        elif r < 0.65:
            parts.append("BYDAY=MO,TU,WE,TH,FR")
            parts.append("BYSETPOS=" + rnd.choice(["1", "-1", "2"]))
        elif r < 0.72:
            parts.append("BYDAY=%s,%s" % ("1" + rnd.choice(DAYS), "-1" + rnd.choice(DAYS)))
        elif r < 0.8:
            parts.append("BYMONTH=" + ",".join(str(m) for m in sorted(rnd.sample(range(1, 13), rnd.randint(2, 6)))))
    else:
        r = rnd.random()
        if r < 0.3:
            parts.append("BYMONTH=%d" % rnd.randint(1, 12))
            parts.append("BYMONTHDAY=" + rnd.choice(["1", "15", "-1", "29", "31"]))
        elif r < 0.55:
            parts.append("BYMONTH=%d" % rnd.randint(1, 12))
            parts.append("BYDAY=%s%s" % (rnd.choice(["1", "2", "3", "-1"]), rnd.choice(DAYS)))
        elif r < 0.65:
            parts.append("BYMONTH=%d,%d" % (rnd.randint(1, 6), rnd.randint(7, 12)))
            parts.append("BYDAY=" + rnd.choice(DAYS))
    e = rnd.random()
    if e < 0.3:
        parts.append("COUNT=%d" % rnd.randint(1, 30))
    elif e < 0.55:
        until = dtstart_naive + timedelta(days=rnd.randint(1, 500))
        if kind == "date":
            parts.append("UNTIL=" + until.strftime("%Y%m%d"))
        elif kind == "float":
            parts.append("UNTIL=" + fmt(until))
        else:
            parts.append("UNTIL=" + fmt(until) + "Z")
    return ";".join(parts)


def local_midnight(zi, d):
    return datetime(d.year, d.month, d.day, tzinfo=zi)


def one_case(rnd, case_no, ics_path):
    board = rnd.choice(BOARDS)
    bzi = ZoneInfo(BOARD_ZI[board])
    # a window anywhere in 2026, often around a change of hour
    if rnd.random() < 0.5:
        base = rnd.choice([datetime(2026, 3, 29), datetime(2026, 10, 25), datetime(2026, 3, 8), datetime(2026, 11, 1),
                           datetime(2026, 4, 5), datetime(2026, 10, 4)])
        now = base + timedelta(days=rnd.randint(-20, 5), hours=rnd.randint(0, 23), minutes=rnd.randint(0, 59))
    else:
        now = datetime(2026, 1, 1) + timedelta(days=rnd.randint(0, 364), hours=rnd.randint(0, 23), minutes=rnd.randint(0, 59))
    now_i = int(now.replace(tzinfo=UTC).timestamp())
    days = rnd.choice([1, 3, 7, 14, 30, 45])
    win_end = now_i + days * 86400

    zones_used = set()
    vevents = []
    expected = []
    n_events = rnd.randint(1, 8)
    for i in range(n_events):
        kind = rnd.choice(["tz", "tz", "tz", "utc", "float", "date"])
        zname = rnd.choice(list(ZONES))
        ds = datetime(2024, 6, 1) + timedelta(days=rnd.randint(0, 1000), hours=rnd.randint(0, 23),
                                              minutes=rnd.choice([0, 0, 15, 30, 45]))
        if rnd.random() < 0.15:     # right at a change of hour
            ds = rnd.choice([datetime(2025, 3, 30, 2, 30), datetime(2026, 3, 29, 2, 30), datetime(2025, 10, 26, 2, 30),
                             datetime(2026, 10, 25, 2, 30), datetime(2026, 3, 8, 2, 30), datetime(2026, 11, 1, 1, 30)])
        if rnd.random() < 0.2:      # near the window so that most cases have something to compare
            ds = now.replace(hour=0, minute=0) + timedelta(days=rnd.randint(-20, 20), hours=rnd.randint(0, 23),
                                                            minutes=rnd.choice([0, 30]))
        dur_min = rnd.choice([0, 30, 60, 90, 24 * 60 + 30, 3 * 24 * 60])
        if ds.hour in (1, 2) and ds.minute == 30 and ds.day in (25, 26, 29, 30, 31, 1, 8):
            dur_min = rnd.choice([0, 24 * 60 + 30])     # the end of a 02:30 start is written in wall time: it could be ambiguous
        uid = "U%d-%d" % (case_no, i)
        recurring = rnd.random() < 0.7
        rule = make_rrule(rnd, ds, kind) if recurring else None
        lines = ["BEGIN:VEVENT", "UID:" + uid]
        title = "E%d" % i

        if kind == "date":
            dsd = ds.date()
            nd = max(1, dur_min // (24 * 60)) if rnd.random() < 0.7 else 1
            lines.append("DTSTART;VALUE=DATE:" + dsd.strftime("%Y%m%d"))
            lines.append("DTEND;VALUE=DATE:" + (dsd + timedelta(days=nd)).strftime("%Y%m%d"))
            zi = bzi
            naive = datetime(dsd.year, dsd.month, dsd.day)
            fmt_exd = lambda dt: "EXDATE;VALUE=DATE:" + dt.strftime("%Y%m%d")
            fmt_rid = lambda dt: "RECURRENCE-ID;VALUE=DATE:" + dt.strftime("%Y%m%d")
        else:
            if kind == "tz":
                zones_used.add(zname)
                zi = ZoneInfo(zname)
                lines.append("DTSTART;TZID=%s:%s" % (zname, fmt(ds)))
                end = ds.replace(tzinfo=zi).astimezone(UTC) + timedelta(minutes=dur_min)
                lines.append("DTEND;TZID=%s:%s" % (zname, fmt(end.astimezone(zi).replace(tzinfo=None))))
                fmt_exd = lambda dt, z=zname: "EXDATE;TZID=%s:%s" % (z, fmt(dt))
                fmt_rid = lambda dt, z=zname: "RECURRENCE-ID;TZID=%s:%s" % (z, fmt(dt))
            elif kind == "utc":
                zi = UTC
                lines.append("DTSTART:" + fmt(ds) + "Z")
                lines.append("DTEND:" + fmt(ds + timedelta(minutes=dur_min)) + "Z")
                fmt_exd = lambda dt: "EXDATE:" + fmt(dt) + "Z"
                fmt_rid = lambda dt: "RECURRENCE-ID:" + fmt(dt) + "Z"
            else:
                zi = bzi
                lines.append("DTSTART:" + fmt(ds))
                end = ds.replace(tzinfo=bzi).astimezone(UTC) + timedelta(minutes=dur_min)
                lines.append("DTEND:" + fmt(end.astimezone(bzi).replace(tzinfo=None)))
                fmt_exd = lambda dt: "EXDATE:" + fmt(dt)
                fmt_rid = lambda dt: "RECURRENCE-ID:" + fmt(dt)
            naive = ds
            nd = None

        # occurrences by dateutil
        occ = []
        if rule:
            lines.append("RRULE:" + rule)
            try:
                rr = rrulestr(rule, dtstart=(naive.replace(tzinfo=zi) if kind in ("tz", "utc") else naive))
                it = iter(rr)
                for k in range(3000):
                    o = next(it, None)
                    if o is None:
                        break
                    if kind in ("tz", "utc"):
                        wall = o.replace(tzinfo=None)
                        if wall.replace(tzinfo=UTC).timestamp() > win_end + 3 * 86400:
                            break
                    elif o > now + timedelta(days=days + 3):
                        break
                    occ.append(o)
            except Exception as ex:
                lines.append("X-SKIP:1")
                rule = None
                occ = []
        if not rule:
            occ = [naive.replace(tzinfo=zi) if kind in ("tz", "utc") else naive]

        # instants of occurrences (wall-clock rules: build from the naive fields)
        def inst(o):
            if kind in ("tz", "utc"):
                return int(o.replace(tzinfo=zi).timestamp())
            if kind == "float":
                return int(o.replace(tzinfo=bzi).timestamp())
            return int(local_midnight(bzi, o).timestamp())

        def end_of(o, start_i):
            if kind == "date":
                d0 = o.date() if isinstance(o, datetime) else o
                return int(local_midnight(bzi, d0 + timedelta(days=nd)).timestamp())
            return start_i + dur_min * 60

        series = [(inst(o), o) for o in occ]
        # EXDATE
        exd = set()
        if rule and series and rnd.random() < 0.4:
            for s, o in rnd.sample(series, min(len(series), rnd.randint(1, 3))):
                wall = o.replace(tzinfo=None) if hasattr(o, "tzinfo") else o
                lines.append(fmt_exd(wall))
                exd.add(s)
        # moved / cancelled
        moved = {}
        vev_over = []
        if rule and series and rnd.random() < 0.4:
            for s, o in rnd.sample(series, min(len(series), rnd.randint(1, 2))):
                if s in exd:
                    continue
                wall = o.replace(tzinfo=None) if hasattr(o, "tzinfo") else o
                ov = ["BEGIN:VEVENT", "UID:" + uid, fmt_rid(wall)]
                if rnd.random() < 0.3:
                    ov.append("STATUS:CANCELLED")
                    ov.append("DTSTART" + fmt_exd(wall)[len("EXDATE"):])
                    moved[s] = None
                else:
                    shift = timedelta(days=rnd.randint(-2, 3), hours=rnd.randint(0, 5))
                    if kind == "date":
                        shift = timedelta(days=rnd.randint(-2, 3))
                    nw = wall + shift
                    # DTSTART with the same shape as the master, a title that says "moved"
                    sh = fmt_exd(nw)[len("EXDATE"):]
                    ov.append("DTSTART" + sh)
                    if kind == "date":
                        ov.append("DTEND;VALUE=DATE:" + (nw + timedelta(days=nd)).strftime("%Y%m%d"))
                        ns = int(local_midnight(bzi, nw).timestamp()) if isinstance(nw, datetime) else 0
                        ne = int(local_midnight(bzi, nw + timedelta(days=nd)).timestamp())
                    else:
                        ns = inst(nw)
                        ne = ns + dur_min * 60
                        ez = nw + timedelta(minutes=dur_min)
                        if kind == "tz":
                            ov.append("DTEND;TZID=%s:%s" % (zname, fmt(ez)))
                            # the wall-clock end differs from the instant end across a change of hour: use the instant
                            ne_i = int(ez.replace(tzinfo=zi).timestamp())
                            ne = ne_i
                        elif kind == "utc":
                            ov.append("DTEND:" + fmt(ez) + "Z")
                            ne = int(ez.replace(tzinfo=UTC).timestamp())
                        else:
                            ov.append("DTEND:" + fmt(ez))
                            ne = int(ez.replace(tzinfo=bzi).timestamp())
                    moved[s] = (ns, ne, True)
                ov.append("SUMMARY:" + title + "m")
                ov.append("END:VEVENT")
                vev_over.append(ov)
        lines.append("SUMMARY:" + title)
        lines.append("END:VEVENT")
        vevents.append("\r\n".join(lines))
        for ov in vev_over:
            vevents.append("\r\n".join(ov))

        # expected
        for s, o in series:
            if s in exd:
                continue
            e = end_of(o, s)
            if s in moved:
                m = moved[s]
                if m is None:
                    continue
                if not (m[1] > m[0] and m[1] <= now_i or (m[1] == m[0] and m[0] < now_i)) and m[0] < win_end:
                    expected.append((m[0], m[1], 1 if kind == "date" else 0, title + "m"))
                continue
            if e > s and e <= now_i:
                continue
            if e == s and s < now_i:
                continue
            if s >= win_end:
                continue
            expected.append((s, e, 1 if kind == "date" else 0, title))
        # moved ones whose master occurrence is not in the series list (outside generated range) are ignored by design

    feed = ["BEGIN:VCALENDAR", "VERSION:2.0", "PRODID:-//test//EN"]
    for z in sorted(zones_used):
        feed.append(ZONES[z][1].replace("\n", "\r\n"))
    feed += vevents
    feed.append("END:VCALENDAR")
    with open(ics_path, "w", newline="") as f:
        f.write("\r\n".join(feed) + "\r\n")
    expected.sort()
    return board, now_i, days, expected


def run(cli, ics, now, days, board, maxev=500):
    p = subprocess.run([cli, ics, str(now), str(days), board, str(maxev)], capture_output=True, text=True)
    if p.returncode != 0:
        return None, p.stderr
    out = []
    for line in p.stdout.splitlines():
        if line.startswith("#"):
            continue
        a, b, c, d = line.split(" ", 3)
        out.append((int(a), int(b), int(c), d))
    out.sort()
    return out, p.stderr


def main():
    cli = sys.argv[1]
    cases = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    bad = 0
    compared = 0
    with tempfile.TemporaryDirectory() as d:
        for n in range(cases):
            rnd = random.Random(seed * 100003 + n)
            ics = os.path.join(d, "c.ics")
            board, now, days, exp = one_case(rnd, n, ics)
            got, err = run(cli, ics, now, days, board)
            compared += len(exp)
            if got is None or [(a, b, c, e) for a, b, c, e in got] != exp:
                bad += 1
                if bad <= 5:
                    keep = "/tmp/ical_diff_case_%d_%d.ics" % (seed, n)
                    with open(ics) as f, open(keep, "w") as g:
                        g.write(f.read())
                    print("MISMATCH case %d (seed %d) board=%s now=%d days=%d  feed kept in %s" % (n, seed, board, now, days, keep))
                    ge = set(got or []); ee = set(exp)
                    print("  only expected:", sorted(ee - ge)[:4])
                    print("  only got     :", sorted(ge - ee)[:4])
                    if got is None:
                        print(err[-300:])
    print("%d cases, %d occurrences compared, %d mismatching" % (cases, compared, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
