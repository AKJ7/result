# GDB pretty-printers for the result library: Result, Option and Error print as Rust's Debug
# text, e.g. `Ok(3)`, `Err("boom")`, `Some(3)`, `None`, `Error("outer: inner")`; a Diagnosed as
# its result and how many warnings it has, `Ok(3) [2 warnings]`, with the warnings as children.
#
# Load them from ~/.gdbinit (or a project's .gdbinit):
#
#     source /path/to/result/tools/gdb/result_printers.py
#
# They read the library's storage layout, so they belong to the version they ship with.

import gdb
import gdb.printing


def _pointer_in(value, depth=0):
    """The raw pointer inside a std::unique_ptr (libstdc++ or libc++): the first pointer member,
    searched through members and base classes."""
    t = value.type.strip_typedefs()
    if t.code == gdb.TYPE_CODE_PTR:
        return value
    if t.code not in (gdb.TYPE_CODE_STRUCT, gdb.TYPE_CODE_UNION) or depth > 8:
        return None
    for field in t.fields():
        if field.is_base_class:
            found = _pointer_in(value.cast(field.type), depth + 1)
        elif not hasattr(field, "bitpos"):  # a static member
            continue
        else:
            found = _pointer_in(value[field], depth + 1)
        if found is not None:
            return found
    return None


def _vector_items(vec):
    """The elements of a std::vector (libstdc++ or libc++)."""
    for begin, end in ((("_M_impl", "_M_start"), ("_M_impl", "_M_finish")), (("__begin_",), ("__end_",))):
        try:
            b, e = vec, vec
            for f in begin:
                b = b[f]
            for f in end:
                e = e[f]
        except gdb.error:
            continue
        items = []
        while b != e:
            items.append(b.dereference())
            b += 1
        return items
    return []


def _payload(value):
    """The Debug text of a stored payload: `()` for void, the referent for a reference."""
    name = str(value.type.strip_typedefs().unqualified())
    if name == "result::detail::Empty":
        return "()"
    if name.startswith("result::detail::RefBox<"):
        ptr = value["ptr"]
        return ptr.dereference().format_string() if int(ptr) != 0 else "<null>"
    return value.format_string()


def _flag(value):
    """The variant flag, or None when the payload's niche decides it."""
    try:
        return bool(value["flag_"]["value"])
    except gdb.error:
        return None


class ResultPrinter:
    def __init__(self, value):
        self.value = value

    def to_string(self):
        ok = _flag(self.value)
        if ok is None:  # Result<void, E> with a niche: the error holds its "no error" value for Ok
            return "Result(niche: %s)" % _payload(self.value["err_"])
        if ok:
            return "Ok(%s)" % _payload(self.value["val_"])
        return "Err(%s)" % _payload(self.value["err_"])


class OptionPrinter:
    def __init__(self, value):
        self.value = value

    def to_string(self):
        some = _flag(self.value)
        if some is None:  # a niche: a null reference, or the type's invalid value
            stored = self.value["val_"]
            if str(stored.type.strip_typedefs()).startswith("result::detail::RefBox<"):
                return "None" if int(stored["ptr"]) == 0 else "Some(%s)" % _payload(stored)
            return "Option(niche: %s)" % _payload(stored)
        return "Some(%s)" % _payload(self.value["val_"]) if some else "None"


class ErrorPrinter:
    def __init__(self, value):
        self.value = value

    def to_string(self):
        node = _pointer_in(self.value["node_"])
        if node is None or int(node) == 0:
            return "Error(<moved-from>)"
        messages = [m.format_string(raw=False).strip('"') for m in _vector_items(node.dereference()["messages"])]
        return 'Error("%s")' % ": ".join(messages)


def _count_warnings(n):
    return "%d warning%s" % (n, "" if n == 1 else "s")


class WarningsPrinter:
    """The warnings of a Diagnosed or a Warnings, listed as children."""

    def __init__(self, value):
        self.value = value
        self.items = _vector_items(value["warnings_"])
        self.dropped = int(value["dropped_"])

    def count(self):
        return len(self.items) + self.dropped

    def children(self):
        for i, item in enumerate(self.items):
            yield "[%d]" % i, item

    def display_hint(self):
        return "array"


class DiagnosedPrinter(WarningsPrinter):
    def to_string(self):
        text = ResultPrinter(self.value["result_"]).to_string()
        if self.count():
            text += " [%s]" % _count_warnings(self.count())
        return text


class WarningsCollectorPrinter(WarningsPrinter):
    def to_string(self):
        return "Warnings(%s)" % _count_warnings(self.count())


def build_pretty_printer():
    pp = gdb.printing.RegexpCollectionPrettyPrinter("result")
    pp.add_printer("Result", "^result::Result<.*>$", ResultPrinter)
    pp.add_printer("Option", "^result::Option<.*>$", OptionPrinter)
    pp.add_printer("BasicError", "^result::BasicError<.*>$", ErrorPrinter)
    pp.add_printer("Diagnosed", "^result::Diagnosed<.*>$", DiagnosedPrinter)
    pp.add_printer("Warnings", "^result::Warnings<.*>$", WarningsCollectorPrinter)
    return pp


gdb.printing.register_pretty_printer(gdb.current_objfile(), build_pretty_printer(), replace=True)
