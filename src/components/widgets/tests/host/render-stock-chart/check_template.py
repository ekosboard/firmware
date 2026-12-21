#!/usr/bin/env python3
"""check_template.py <template-dir> <widget-template.schema.json>

Checks the template of stock_chart against the JSON Schema of the widget template (api/schema/widget-template.schema.json), and the
other templates of the folder against it too (so that a schema reading that is too strict shows). Python 3 standard library only: a small
validator of the part of Draft-07 that this schema uses (type, const, enum, pattern, required, properties, additionalProperties, items,
minItems, uniqueItems, minLength, maxLength, minimum, definitions with $ref, allOf with if/then/else, not).

Then the rules of this widget that a schema cannot say: the keys, types and flags of the four settings the instances already hold are
unchanged (additive changes only), the interval and the schedule are the ones of dev (the refresh is not changed by this lot), the sizes are
S (min) and M (default), and the texts no longer promise what the source does not read (stock or crypto tickers: it reads gold and silver).
Exit status 0 = the template of stock_chart passes everything; another template that fails the schema is reported, not counted."""
import json
import os
import re
import sys


def resolve(schema, root):
    while "$ref" in schema:
        node = root
        for part in schema["$ref"].lstrip("#/").split("/"):
            node = node[part]
        schema = node
    return schema


def is_type(value, t):
    if t == "object":
        return isinstance(value, dict)
    if t == "array":
        return isinstance(value, list)
    if t == "string":
        return isinstance(value, str)
    if t == "boolean":
        return isinstance(value, bool)
    if t == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    if t == "number":
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    return True


def validate(value, schema, root, path, errors):
    schema = resolve(schema, root)
    if "type" in schema and not is_type(value, schema["type"]):
        errors.append("%s: not a %s" % (path, schema["type"]))
        return
    if "const" in schema and value != schema["const"]:
        errors.append("%s: must be %r" % (path, schema["const"]))
    if "enum" in schema and value not in schema["enum"]:
        errors.append("%s: %r is not one of %s" % (path, value, schema["enum"]))
    if isinstance(value, str):
        if "pattern" in schema and not re.search(schema["pattern"], value):
            errors.append("%s: %r does not match %s" % (path, value, schema["pattern"]))
        if "minLength" in schema and len(value) < schema["minLength"]:
            errors.append("%s: shorter than %d" % (path, schema["minLength"]))
        if "maxLength" in schema and len(value) > schema["maxLength"]:
            errors.append("%s: longer than %d (%d)" % (path, schema["maxLength"], len(value)))
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        if "minimum" in schema and value < schema["minimum"]:
            errors.append("%s: under %s" % (path, schema["minimum"]))
    if isinstance(value, list):
        if "minItems" in schema and len(value) < schema["minItems"]:
            errors.append("%s: fewer than %d items" % (path, schema["minItems"]))
        if schema.get("uniqueItems") and len(set(json.dumps(v, sort_keys=True) for v in value)) != len(value):
            errors.append("%s: items are not unique" % path)
        if "items" in schema:
            for i, v in enumerate(value):
                validate(v, schema["items"], root, "%s[%d]" % (path, i), errors)
    if isinstance(value, dict):
        for k in schema.get("required", []):
            if k not in value:
                errors.append("%s: missing %r" % (path, k))
        props = schema.get("properties", {})
        for k, v in value.items():
            if k in props:
                validate(v, props[k], root, "%s.%s" % (path, k), errors)
            elif schema.get("additionalProperties") is False:
                errors.append("%s: unknown key %r" % (path, k))
            elif isinstance(schema.get("additionalProperties"), dict):
                validate(v, schema["additionalProperties"], root, "%s.%s" % (path, k), errors)
    for sub in schema.get("allOf", []):
        if "if" in sub:
            trial = []
            validate(value, sub["if"], root, path, trial)
            branch = sub.get("then") if not trial else sub.get("else")
            if branch:
                validate(value, branch, root, path, errors)
        else:
            validate(value, sub, root, path, errors)
    if "not" in schema:
        trial = []
        validate(value, schema["not"], root, path, trial)
        if not trial:
            errors.append("%s: matches a forbidden shape" % path)


def minutes(text):
    h, m = text.split(":")
    return int(h) * 60 + int(m)


def interval_seconds(text):
    total = 0
    for n, unit in re.findall(r"([0-9]+)([dhms])", text):
        total += int(n) * {"d": 86400, "h": 3600, "m": 60, "s": 1}[unit]
    return total


def main():
    folder, schema_path = sys.argv[1:3]
    schema = json.load(open(schema_path, encoding="utf-8"))
    failed = 0

    for name in sorted(os.listdir(folder)):
        if not name.endswith(".json"):
            continue
        tmpl = json.load(open(os.path.join(folder, name), encoding="utf-8"))
        errors = []
        validate(tmpl, schema, schema, "$", errors)
        mine = name == "stock_chart.json"
        if mine:
            failed += len(errors)
        print("template %-24s %s%s" % (name, "valid" if not errors else "NOT VALID: " + "; ".join(errors),
                                       "" if mine or not errors else " (not part of this change)"))

    t = json.load(open(os.path.join(folder, "stock_chart.json"), encoding="utf-8"))
    problems = []
    if t["widget_type"] != "stock_chart":
        problems.append("widget_type")
    if t["update_interval"] != "1d":
        problems.append("update_interval changed (the proposal is in the report, not in the template)")
    if t["update_schedule"] != {"start": "06:00", "end": "20:00"}:
        problems.append("update_schedule changed")
    if t["position"] != {"x": 200, "y": 0}:
        problems.append("default position changed")
    size = t["size"]
    if (size["width"], size["height"]) != (400, 200):
        problems.append("default size is not 400x200 (the class M)")
    if (size["min"]["width"], size["min"]["height"]) != (300, 140):
        problems.append("size.min is not 300x140 (the class S)")
    if t.get("requires", {}).get("wifi") is not True:
        problems.append("requires.wifi must be true")
    keys = [x["key"] for x in t["settings"]]
    if keys != ["symbol", "interval", "apikey", "function"]:
        problems.append("the settings are not symbol, interval, apikey, function in this order: %s" % keys)
    by = {x["key"]: x for x in t["settings"]}
    want = {"symbol": ("string", "XAU"), "interval": ("string", "daily"), "apikey": ("string", ""), "function": ("string", "GOLD_SILVER_HISTORY")}
    for k, (typ, default) in want.items():
        if k in by and (by[k].get("type") != typ or by[k].get("default") != default):
            problems.append("setting %s: type or default changed" % k)
    if "apikey" in by and not (by["apikey"].get("secret") and by["apikey"].get("required")):
        problems.append("apikey must stay secret and required")
    if "symbol" in by and not by["symbol"].get("required"):
        problems.append("symbol must stay required")
    if "function" in by and not by["function"].get("internal"):
        problems.append("function must stay internal")
    for k in ("symbol", "interval", "apikey"):
        if k in by and by[k].get("internal"):
            problems.append("%s must stay a user setting" % k)
    words = (t.get("description", "") + " " + " ".join(x.get("help", "") for x in t["settings"])).lower()
    for bad in ("crypto", "any stock", "any ticker"):
        if bad in words:
            problems.append("the texts still promise %r (the source reads gold and silver)" % bad)
    for k in ("symbol",):
        if k in by and not by[k].get("help"):
            problems.append("symbol has no help text")
    if "xau" not in words or "xag" not in words:
        problems.append("the texts do not name the two symbols the source reads (XAU, XAG)")
    for p in problems:
        print("template stock_chart.json: %s" % p)
    failed += len(problems)
    print("template stock_chart.json: %s" % ("every check passed" if not failed else "%d problem(s)" % failed))
    return 1 if failed else 0


sys.exit(main())
