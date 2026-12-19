# LLDB summaries for the result library: Result, Option and Error print as Rust's Debug text,
# e.g. `Ok(3)`, `Err("boom")`, `Some(3)`, `None`, `Error("outer: inner")`.
#
# Load them from ~/.lldbinit (or a project's .lldbinit):
#
#     command script import /path/to/result/tools/lldb/result_formatters.py
#
# They read the library's storage layout, so they belong to the version they ship with.

import lldb


def _text(value):
    """What LLDB shows for a value: its summary, else its value."""
    return value.GetSummary() or value.GetValue() or "?"


def _payload(value):
    """The Debug text of a stored payload: `()` for void, the referent for a reference."""
    name = value.GetType().GetCanonicalType().GetName()
    if name == "result::detail::Empty":
        return "()"
    if name.startswith("result::detail::RefBox<"):
        ptr = value.GetChildMemberWithName("ptr")
        return _text(ptr.Dereference()) if ptr.GetValueAsUnsigned() != 0 else "<null>"
    return _text(value)


def _flag(value):
    """The variant flag, or None when the payload's niche decides it."""
    flag = value.GetNonSyntheticValue().GetChildMemberWithName("flag_").GetChildMemberWithName("value")
    if not flag.IsValid():
        return None
    return flag.GetValueAsUnsigned() != 0


def result_summary(value, _dict):
    value = value.GetNonSyntheticValue()
    ok = _flag(value)
    if ok is None:
        return "Result(niche: %s)" % _payload(value.GetChildMemberWithName("err_"))
    if ok:
        return "Ok(%s)" % _payload(value.GetChildMemberWithName("val_"))
    return "Err(%s)" % _payload(value.GetChildMemberWithName("err_"))


def option_summary(value, _dict):
    value = value.GetNonSyntheticValue()
    stored = value.GetChildMemberWithName("val_")
    some = _flag(value)
    if some is None:
        if stored.GetType().GetCanonicalType().GetName().startswith("result::detail::RefBox<"):
            return "None" if stored.GetChildMemberWithName("ptr").GetValueAsUnsigned() == 0 else "Some(%s)" % _payload(stored)
        return "Option(niche: %s)" % _payload(stored)
    return "Some(%s)" % _payload(stored) if some else "None"


def _pointer_in(value, depth=0):
    """The raw pointer inside a std::unique_ptr: the first pointer member, searched recursively."""
    value = value.GetNonSyntheticValue()
    if value.GetType().IsPointerType():
        return value
    if depth > 8:
        return None
    for i in range(value.GetNumChildren()):
        found = _pointer_in(value.GetChildAtIndex(i), depth + 1)
        if found is not None:
            return found
    return None


def error_summary(value, _dict):
    node = _pointer_in(value.GetNonSyntheticValue().GetChildMemberWithName("node_"))
    if node is None or node.GetValueAsUnsigned() == 0:
        return "Error(<moved-from>)"
    messages = node.Dereference().GetChildMemberWithName("messages")
    texts = [_text(messages.GetChildAtIndex(i)).strip('"') for i in range(messages.GetNumChildren())]
    return 'Error("%s")' % ": ".join(texts)


def __lldb_init_module(debugger, _dict):
    for regex, function in (
        ("^result::Result<.+>$", "result_summary"),
        ("^result::Option<.+>$", "option_summary"),
        ("^result::BasicError<.+>$", "error_summary"),
    ):
        debugger.HandleCommand('type summary add -x "%s" -F %s.%s -w result' % (regex, __name__, function))
    debugger.HandleCommand("type category enable result")
