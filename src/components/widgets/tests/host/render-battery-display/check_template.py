#!/usr/bin/env python3
"""check_template.py <template-dir> <widget-template.schema.json>

Checks the template of battery_display against the JSON Schema of the widget template (api/schema/widget-template.schema.json), and the
other templates of the folder against it too (so that a schema reading that is too strict shows). Python 3 standard library only: a small
validator of the part of Draft-07 that this schema uses (type, const, enum, pattern, required, properties, additionalProperties, items,
minItems, uniqueItems, minLength, maxLength, minimum, definitions with $ref, allOf with if/then/else, not).

Then the rules of this widget that a schema cannot say: the interval parses, the window is inside the day, size.min is the MINI class and not
above the default size, the keys of the settings are unique, the setting `show_voltage` is a boolean whose default is the string "true".
Exit status 0 = the template of battery_display passes everything; another template that fails the schema is reported, not counted."""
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
        mine = name == "battery_display.json"
        if mine:
            failed += len(errors)
        print("template %-24s %s%s" % (name, "valid" if not errors else "NOT VALID: " + "; ".join(errors),
                                       "" if mine or not errors else " (not part of this change)"))

    path = os.path.join(folder, "battery_display.json")
    t = json.load(open(path, encoding="utf-8"))
    problems = []
    if t["widget_type"] != "battery_display":
        problems.append("widget_type")
    if interval_seconds(t["update_interval"]) != 3600:
        problems.append("update_interval is not 1h")
    s, e = minutes(t["update_schedule"]["start"]), minutes(t["update_schedule"]["end"])
    if not 0 <= s < e <= 24 * 60 or (s, e) != (360, 1320):
        problems.append("update_schedule is not 06:00 to 22:00")
    size = t["size"]
    if (size["width"], size["height"]) != (150, 100):
        problems.append("default size is not 150x100 (the class S)")
    if (size["min"]["width"], size["min"]["height"]) != (114, 44):
        problems.append("size.min is not 114x44 (the class MINI)")
    if size["min"]["width"] > size["width"] or size["min"]["height"] > size["height"]:
        problems.append("size.min is above the default size")
    keys = [x["key"] for x in t["settings"]]
    if len(keys) != len(set(keys)):
        problems.append("duplicate keys in settings")
    sv = [x for x in t["settings"] if x["key"] == "show_voltage"]
    if len(sv) != 1 or sv[0]["type"] != "boolean" or sv[0]["default"] != "true" or sv[0].get("internal"):
        problems.append("show_voltage must be a user setting of type boolean with the default \"true\"")
    elif not sv[0].get("label"):
        problems.append("show_voltage has no label")
    for k in ("data_source", "data_key"):
        item = [x for x in t["settings"] if x["key"] == k]
        if len(item) != 1 or not item[0].get("internal"):
            problems.append("%s must stay an internal setting" % k)
    if t.get("requires", {}).get("wifi") is not False:
        problems.append("requires.wifi must be false")
    for p in problems:
        print("template battery_display.json: %s" % p)
    failed += len(problems)
    print("template battery_display.json: %s" % ("every check passed" if not failed else "%d problem(s)" % failed))
    return 1 if failed else 0


sys.exit(main())
