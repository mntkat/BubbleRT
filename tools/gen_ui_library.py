"""Writes lib/bubblert/assets/UI/Classes.fz: the engine's nodes, controls and resources as
fizzle classes. Run it after changing what a class in BubbleRT/scene or core/node.cpp binds:

    build.bat && python tools/gen_ui_library.py && build.bat
"""
import json
import os
import re
import subprocess

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OBJECT = 24
# Base classes that Core/Object.fz has.
BASES = {"Object": "BaseObject", "RefCounted": "Reference"}
# Written by hand in UI/Widget.fz.
BY_HAND = {"Widget"}
READ_ONLY = {("SceneTree", "root")}
# Object types that ClassDB does not say.
OBJECT_TYPES = {("SceneTree", "root"): "Window"}
# BaseObject's own names.
TAKEN = set("get set call callv connect free native className getClass isClass isNull equals toString".split())
RESERVED = set("""using namespace var const func function class extends constructor public private protected static return
if else for foreach in while break continue new this super true false null is try catch finally throw get set
and or not end then repeat until do local nil elseif goto""".split())


def camel(name):
    parts = name.split("_")
    return parts[0] + "".join(p[:1].upper() + p[1:] for p in parts[1:])


def pascal(name):
    return "".join(p[:1].upper() + p[1:] for p in name.split("_"))


def argument(name):
    name = camel(name)
    return name + "_" if name in RESERVED else name


def literal(value, type_name):
    if type_name == "Bool":
        return "true" if value else "false"
    if type_name == "Int":
        return str(int(value))
    if type_name == "Float":
        return repr(float(value))
    if type_name == "String":
        return json.dumps(value)
    return None


def color_numbers(value):
    """A default color, "(r, g, b, a)" in the engine's words, as the arguments of a fizzle Color."""
    return ", ".join(repr(float(n)) for n in re.findall(r"[-+.\de]+", str(value)))


class Generator:
    def __init__(self, api, variant_types):
        self.classes = {c["name"]: c for c in api}
        self.types = variant_types
        self.wanted = [c["name"] for c in api if self.is_ui(c["name"]) and c["name"] not in BASES]
        self.out = []

    def is_ui(self, name):
        while name:
            if name in ("Node", "Resource", "InputEvent", "SceneTree", "ThemeDB", "ResourceLoader"):
                return True
            name = self.classes[name]["inherits"] if name in self.classes else ""
        return False

    def is_a(self, name, base):
        while name in self.classes:
            if name == base:
                return True
            name = self.classes[name]["inherits"]
        return False

    def type_of(self, info, owner=None):
        if info["type"] == OBJECT:
            name = OBJECT_TYPES.get((owner, info["name"])) or info["class_name"]
            if info["hint_string"] in self.classes:
                name = info["hint_string"]
            return name if name in self.wanted and name not in BY_HAND else "BaseObject"
        return self.types.get(info["type"], "Any")

    def result(self, expression, type_name):
        """An engine call's fizzle value, with objects as the classes made here."""
        if type_name == "BaseObject" or type_name in self.wanted or type_name in ("Any", "Array<Any>"):
            return "UI.wrap(%s)" % expression
        return expression

    def method(self, cls, m):
        name = camel(m["name"])
        static = "static " if m["static"] else ""
        returns = self.type_of(m["return"]) if m["return"]["type"] else ("Any" if m["returns"] else "Void")
        if m["vararg"]:
            parameters, args = "args : Array<Any>", "args"
            body = []
        else:
            parameters, names, optional = [], [], []
            required = len(m["args"]) - len(m["default_args"])
            # Arguments may be left off at the end only, so null stands for a default before another one.
            values = [literal(v, self.type_of(a)) for v, a in zip(m["default_args"], m["args"][required:])]
            placed = max([i for i, v in enumerate(values) if v is not None] or [-1]) + required
            for i, a in enumerate(m["args"]):
                kind, arg = self.type_of(a), argument(a["name"])
                if i < required:
                    parameters.append("%s : %s" % (arg, kind))
                    names.append(arg)
                    continue
                value = values[i - required]
                if value is None:
                    parameters.append("?%s : %s" % (arg, kind))
                    if i > placed:
                        optional.append(arg)
                    elif kind == "Color":
                        names.append("%s == null ? new Color(%s) : %s" % (arg, color_numbers(m["default_args"][i - required]), arg))
                    else:
                        names.append(arg)
                else:
                    parameters.append("%s : %s = %s" % (arg, kind, value))
                    names.append(arg)
            parameters = ", ".join(parameters)
            args = "[%s]" % ", ".join(names)
            body = []
            if optional:
                body = ["var args : Array<Any> = %s;" % args]
                body += ["if (%s != null) args.append(%s);" % (o, o) for o in optional]
                args = "args"
        if m["static"]:
            call = 'UI.callStatic("%s", "%s", %s)' % (cls, m["name"], args)
        else:
            call = 'call("%s"%s)' % (m["name"], "" if args == "[]" else ", " + args)
        body.append(("return %s;" % self.result(call, returns)) if returns != "Void" else call + ";")
        head = "\t%sfunc %s(%s) : %s {" % (static, name, parameters, returns)
        if len(body) == 1:
            return [head + " " + body[0] + " }"]
        return [head] + ["\t\t" + b for b in body] + ["\t}"]

    def one(self, name):
        c = self.classes[name]
        parent = BASES.get(c["inherits"], c["inherits"])
        out = ["class %s extends %s {" % (name, parent)]
        statics_only = all(m["static"] for m in c["methods"]) and c["methods"] and not c["creatable"]
        if statics_only:
            out = ["class %s {" % name]
        else:
            default = '"%s"' % name if c["creatable"] else "null"
            out.append("\tconstructor(?source : Any) { super(source == null ? %s : source); }" % default)
        for k in c["constants"]:
            out.append("\tstatic get %s() : Int { return %d; }" % (k["name"], k["value"]))
        accessors = set()
        used = set(TAKEN)
        parent_name = c["inherits"]
        for p in c["properties"]:
            prop, kind = p["name"], self.type_of(p, name)
            accessors |= {"set_" + prop, "get_" + prop, "is_" + prop}
            if prop.endswith("_value"):
                accessors |= {"set_" + prop[:-6], "get_" + prop[:-6]}
            if p["hint"] and p["hint_string"] and kind == "Int":
                values = []
                for i, v in enumerate(p["hint_string"].split(",")):
                    label, _, number = v.partition(":")
                    values.append("%s %s" % (number or i, label))
                out.append("\t// " + ", ".join(values) + ".")
            used.add(camel(prop))
            out.append("\tget %s() : %s { return %s; }" % (camel(prop), kind, self.result('get("%s")' % prop, kind)))
            if (name, prop) not in READ_ONLY:
                out.append('\tset %s(value : %s) { set("%s", value); }' % (camel(prop), kind, prop))
        for m in c["methods"]:
            if m["name"].startswith("_") or m["name"] in accessors:
                continue
            if camel(m["name"]) in used:
                raise SystemExit("%s.%s: the name is taken" % (name, camel(m["name"])))
            out += self.method(name, m)
        for s in c["signals"]:
            args = ", ".join("%s : %s" % (argument(a["name"]), self.type_of(a) if a["type"] != OBJECT else "object") for a in s["args"])
            out.append("\t// %s(%s)" % (s["name"], args))
            target = "target"
            if any(a["type"] == OBJECT for a in s["args"]):
                target = "(value : Any) => target(UI.wrap(value))"
            out.append('\tfunc on%s(target : Any) : Void { connect("%s", %s); }' % (pascal(s["name"]), s["name"], target))
        out.append("}")
        return out

    def file(self):
        out = ["// Generated by tools/gen_ui_library.py. The README explains these classes.",
               "namespace BubbleRT.UI;", "", "using BubbleRT.Core;", ""]
        done = set(BASES)
        waiting = [n for n in self.wanted if n not in BY_HAND]
        made = []
        while waiting:
            for name in waiting:
                if self.classes[name]["inherits"] in done:
                    break
            waiting.remove(name)
            done.add(name)
            made.append(name)
            out += self.one(name) + [""]
        out += ["// Engine objects as the classes above.",
                "class UI {",
                "\tprivate static var makers : Dictionary<String, Any>;",
                "",
                "\t// An engine object as its fizzle class: a Button for a Button. An object of a class that is",
                "\t// not here is its nearest parent. Arrays are converted item by item; other values are kept.",
                "\tstatic func wrap(value : Any) : Any {",
                "\t\tif (value is Array) {",
                "\t\t\tvar items : Array<Any> = value;",
                "\t\t\tvar out : Array<Any> = [];",
                "\t\t\tforeach (var item : Any in items) out.append(wrap(item));",
                "\t\t\treturn out;",
                "\t\t}",
                "\t\tvar o : Any = Convert.toFizzle(value);",
                "\t\tif (!(o is BaseObject)) return o;",
                "\t\tvar object : BaseObject = o;",
                "\t\tif (object.isNull()) return null;",
                "\t\tif (makers == null) makers = createMakers();",
                "\t\tvar maker : Any = makers[object.className];",
                "\t\tif (maker != null) return maker(object.native);",
                '\t\tforeach (var name : String in ["Container", "Control", "Node", "Resource"]) {',
                "\t\t\tif (object.isClass(name)) {",
                "\t\t\t\tvar parent : Any = makers[name];",
                "\t\t\t\treturn parent(object.native);",
                "\t\t\t}",
                "\t\t}",
                "\t\treturn object;",
                "\t}",
                "",
                "\t// Adds a class of your own, for the engine class named `name`.",
                "\tstatic func register(name : String, maker : Any) : Void {",
                "\t\tif (makers == null) makers = createMakers();",
                "\t\tmakers[name] = maker;",
                "\t}",
                "",
                "\tstatic func callStatic(type : String, method : String, args : Array<Any>) : Any {",
                "\t\treturn Convert.toFizzle(NativeBase.callStatic(type, method, Convert.toArrayList(args)));",
                "\t}",
                "",
                "\tprivate static func createMakers() : Dictionary<String, Any> {",
                "\t\tvar m : Dictionary<String, Any> = {};"]
        for name in made + sorted(BY_HAND):
            if self.classes[name]["creatable"]:
                out.append('\t\tm["%s"] = (n : Any) => new %s(n);' % (name, name))
        out += ["\t\treturn m;", "\t}", "}", ""]
        return "\n".join(out)


def main():
    exe = os.path.join(ROOT, "build", "bubblert_tests" + (".exe" if os.name == "nt" else ""))
    api = json.loads(subprocess.run([exe, "--dump-api"], capture_output=True, check=True).stdout.decode("utf-8"))
    with open(os.path.join(ROOT, "BubbleRT", "core", "variant.h"), encoding="utf-8") as f:
        source = re.search(r"enum Type \{(.*?)\}", f.read(), re.S).group(1)
    source = re.sub(r"//[^\n]*", "", source)
    names = [n.strip() for n in source.split(",") if n.strip()]
    fizzle = {"BOOL": "Bool", "INT": "Int", "FLOAT": "Float", "STRING": "String", "STRING_NAME": "String", "VECTOR2": "Vector2",
              "VECTOR2I": "Vector2i", "RECT2": "Rect2", "RECT2I": "Rect2i", "COLOR": "Color", "ARRAY": "Array<Any>",
              "DICTIONARY": "Dictionary<Any, Any>"}
    types = {i: fizzle[n] for i, n in enumerate(names) if n in fizzle}
    assert names[OBJECT] == "OBJECT", names
    path = os.path.join(ROOT, "lib", "bubblert", "assets", "UI", "Classes.fz")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(Generator(api, types).file())


if __name__ == "__main__":
    main()
