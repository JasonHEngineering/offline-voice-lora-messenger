# -*- coding: utf-8 -*-
# Copyright 2026 Jason H (JasonHEngineering). SPDX-License-Identifier: Apache-2.0
"""Pack viewer/parts_checklist.html, the A2 model and three.js into A2_parts_checklist.html, which opens by double-click.
Edit the list in viewer/parts_checklist.html. Run after build_case.py:  python build_checklist.py  (needs internet)"""
import os, re, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
VIEW = os.path.join(HERE, "viewer")
OUT = os.path.join(HERE, "A2_parts_checklist.html")

page = open(os.path.join(VIEW, "parts_checklist.html"), encoding="utf-8").read()

def inline_lib(m):
    req = urllib.request.Request(m.group(1), headers={"User-Agent": "Mozilla/5.0"})
    js = urllib.request.urlopen(req, timeout=60).read().decode("utf-8")
    return "<script>" + js.replace("</script", "<\\/script") + "</script>"

page, n = re.subn(r'<script src="(https://[^"]+)"></script>', inline_lib, page)
assert n == 2, "expected two library scripts, found %d" % n

models = ",".join('"%s":%s' % (f, open(os.path.join(VIEW, f), encoding="utf-8").read().replace("</", "<\\/"))
                  for f in sorted(x for x in os.listdir(VIEW) if x.endswith(".json")))
hook = "async function fetchJSON(url) {"
assert page.count(hook) == 1
page = page.replace(hook, hook + "\n  if (self.MODELS && MODELS[url]) return MODELS[url];")
i = page.rindex("<script>")
page = page[:i] + "<script>self.MODELS={" + models + "};</script>\n" + page[i:]

with open(OUT, "w", encoding="utf-8") as f:
    f.write(page)
print("wrote", OUT, "%.1f MB" % (os.path.getsize(OUT) / 1e6))
