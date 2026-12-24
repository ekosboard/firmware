#!/usr/bin/env python3
"""check_template.py <template-dir> <widget-template.schema.json>

Checks the template of clock against the JSON Schema of the widget template (api/schema/widget-template.schema.json), with the small
validator of render-simple-date/check_template.py (the part of Draft-07 that this schema uses, standard library only), then the rules of
this widget that a schema cannot say: every 5 minutes, all day, no network, the default size is the class M (280x160) and size.min the
class S (200x120), and the settings are style, show_date (boolean, "true") and the internal align_to_clock.
Exit status 0 = everything passes."""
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


def main():
    folder, schema_path = sys.argv[1:3]
    schema = json.load(open(schema_path, encoding="utf-8"))
    path = os.path.join(folder, "clock.json")
    t = json.load(open(path, encoding="utf-8"))
    errors = []
    validate(t, schema, schema, "$", errors)

    problems = list(errors)
    if t["widget_type"] != "clock":
        problems.append("widget_type")
    if t["update_interval"] != "5m":
        problems.append("update_interval is not 5m")
    if t["update_schedule"] != {"start": "00:00", "end": "00:00"}:
        problems.append("update_schedule moved")
    size = t["size"]
    if (size["width"], size["height"]) != (280, 160):
        problems.append("default size is not 280x160 (the class M)")
    if (size["min"]["width"], size["min"]["height"]) != (200, 120):
        problems.append("size.min is not 200x120 (the class S)")
    if t.get("requires", {}).get("wifi") is not False:
        problems.append("requires.wifi must be false")
    settings = {s["key"]: s for s in t.get("settings", [])}
    if list(settings) != ["style", "show_date", "align_to_clock"]:
        problems.append("settings are %s" % list(settings))
    show = settings.get("show_date", {})
    if (show.get("type"), show.get("default"), show.get("internal", False)) != ("boolean", "true", False):
        problems.append("show_date must be a boolean setting of the user, default \"true\"")
    for p in problems:
        print("template clock.json: %s" % p)
    print("template clock.json: %s" % ("every check passed" if not problems else "%d problem(s)" % len(problems)))
    return 1 if problems else 0


sys.exit(main())
