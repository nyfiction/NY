#!/usr/bin/env python3
# Turns a simple Markdown file (headings, paragraphs, lists, code blocks, `code`, **bold**) into RTF next to it, through
# HTML and macOS's textutil:   Tools/md_to_rtf.py "docs/some file.md"
import html, re, subprocess, sys, tempfile, os

src = open(sys.argv[1]).read().split("\n")
out = ['<html><head><meta charset="utf-8"><style>body{font-family:Helvetica;font-size:12pt} '
       'pre{font-family:Menlo;font-size:10pt;background:#f2f2f2} code{font-family:Menlo;font-size:10.5pt}</style></head><body>']

def inline(t):
    t = html.escape(t)
    t = re.sub(r"`([^`]+)`", r"<code>\1</code>", t)
    return re.sub(r"\*\*([^*]+)\*\*", r"<b>\1</b>", t)

para, items, i = [], [], 0
def flush():
    global para, items
    if para: out.append("<p>" + inline(" ".join(para)) + "</p>"); para = []
    if items: out.append("<ol>" + "".join("<li>" + inline(x) + "</li>" for x in items) + "</ol>"); items = []
while i < len(src):
    line = src[i]
    if line.startswith("```"):
        flush(); i += 1; block = []
        while not src[i].startswith("```"): block.append(src[i]); i += 1
        out.append("<pre>" + html.escape("\n".join(block)) + "</pre>")
    elif line.startswith("#"):
        flush(); n = len(line) - len(line.lstrip("#")); out.append(f"<h{n}>{inline(line[n:].strip())}</h{n}>")
    elif re.match(r"^\d+\. ", line):
        if para: flush()
        items.append(re.sub(r"^\d+\. ", "", line))
    elif line.startswith("   ") and items: items[-1] += " " + line.strip()
    elif not line.strip(): flush()
    else: para.append(line.strip())
    i += 1
flush(); out.append("</body></html>")
with tempfile.NamedTemporaryFile("w", suffix=".html", delete=False) as f:
    f.write("\n".join(out))
rtf = os.path.splitext(sys.argv[1])[0] + ".rtf"
subprocess.run(["textutil", "-convert", "rtf", "-output", rtf, f.name], check=True)
os.unlink(f.name)
print(rtf)
