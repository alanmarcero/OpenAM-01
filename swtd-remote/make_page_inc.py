#!/usr/bin/env python3
# RemotePage.html -> SwtdRemotePage.inc (raw string pieces under MSVC's 16 KB literal limit). Run after editing the page.
import pathlib
here = pathlib.Path(__file__).parent
html = (here / "RemotePage.html").read_text(encoding="utf-8")
assert ")SWTDPAGE\"" not in html
pieces, cur = [], ""
for line in html.splitlines(keepends=True):
    if len((cur + line).encode("utf-8")) > 12000:
        pieces.append(cur); cur = ""
    cur += line
pieces.append(cur)
out = "// made from RemotePage.html by make_page_inc.py - do not edit by hand\n"
out += ",\n".join('R"SWTDPAGE(' + p + ')SWTDPAGE"' for p in pieces) + "\n"
(here / "SwtdRemotePage.inc").write_text(out, encoding="utf-8")
print(len(pieces), "pieces,", len(html.encode()), "bytes")
