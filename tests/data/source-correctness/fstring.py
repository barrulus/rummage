text = f"{1}"
nested = f"{d['key']}"
literal = f"{{not interpolated}}"
trailing_braces = f"value }} end"
format_spec = f"{x:{width}}"
conversion = f"{value!r:>{pad}}"
raw_f = rf"keep # literal"
nested_f = f"{f'{y}'}"
dict_expr = f"{ {'a': 1}['a'] }"
multi = f"{a}-{b}-{c}"
plain = "no {interpolation} here"
doc = f"""before {value} after
# not a comment, inside the string
"""
# trailing comment
