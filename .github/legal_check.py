#!/usr/bin/env python3
"""The legal check before a release: other makers' names, private details, licences, and what is new since the last approval.

  .github/legal_check.py check <app> [<ref>]      everything a release needs (mac_release.sh runs it on the tag). Exit 0 = may be released
  .github/legal_check.py scan <file or folder>... names and private details only, for texts and folders outside this repository
  .github/legal_check.py approve <app> <ref> <note>   writes down the review of that commit (only the reviewer runs this)
  .github/legal_check.py status                   the last approved version of every app

app: wuv | wuvi | chop | mug | ox | jung | eeq | deep | deepfuzz | deepmorph | nirpic (or a new app's folder name). ref: default HEAD; committed files only.
The lists are private (the folder Legal/ beside this repository's apps, never committed):
  names.txt          a name a line that must not be in public files; "c:Name" = only in exactly this spelling; # = comment
  names-allowed.tsv  path pattern <tab> name <tab> reason: where a name may stay (e.g. a licence text)
  approvals.tsv      date <tab> app <tab> version <tab> commit <tab> note
A version whose changes since the last approved commit hold no new text, sound, picture or library passes without a new review.
Release notes are only scanned. Python 3.9 or later, nothing to install."""
import datetime, fnmatch, os, re, subprocess, sys

DEV = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LEGAL = os.path.join(DEV, "Legal")
FOLDERS = {"wuv": "Wuv", "wuvi": "Wuvi", "chop": "Chop", "mug": "Mug Synth", "ox": "Ox", "jung": "Jung", "eeq": "Eeq",
           "deep": "Deep", "deepfuzz": "DeepFuzz", "deepmorph": "DeepMorph", "nirpic": "NirPic"}
THIRD_PARTY = {"lame": "LAME", "flac": "FLAC", "signalsmith": "Signalsmith"}      # folders in Libs -> the word the licence file must hold
FETCHED = {"makeasound": "MakeASound", "jungzlib": "zlib"}                        # fetched by the build -> the same
LICENCE_FILES = ("docs/licenses.txt", "Resources/Licences.txt", "docs/credits.txt", "Tools/make_credits.sh")
PRIVATE = [(r"/Users/(?!<|\$|you\b|name\b|Shared\b|runner\b)[A-Za-z0-9._-]+", "a private path"),
           (r"\b[A-Za-z0-9._%+-]+@(?!users\.noreply\.github\.com|anthropic\.com|example\.)[A-Za-z0-9-]+\.(?:com|net|org|io|co)\b", "an e-mail address"),
           (r"ghp_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}|BEGIN (?:RSA |EC )?PRIVATE KEY|sk-ant-[A-Za-z0-9-]{10,}", "a key or token"),
           (r"Developer ID (?:Application|Installer): [A-Z][A-Za-z ]+\([A-Z0-9]{10}\)", "a signing name")]
CODE = (".h", ".hpp", ".cpp", ".c", ".mm", ".m", ".swift", ".js", ".py", ".cmake")
MEDIA = (".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg", ".m4a", ".mid", ".png", ".jpg", ".jpeg", ".svg", ".gif", ".ttf", ".otf", ".woff", ".woff2", ".pdf")


def git(*args, ok=(0,)):
    r = subprocess.run(["git", "-C", DEV, "-c", "core.quotepath=off", *args], capture_output=True)
    if r.returncode not in ok: sys.exit(f"error: git {args[0]}: {r.stderr.decode(errors='replace').strip()}")
    return r.stdout.decode(errors="replace")


def rows(name):
    path = os.path.join(LEGAL, name)
    if not os.path.isfile(path): sys.exit(f"error: no {path}: the private lists are missing, so nothing can be approved")
    return [l.rstrip("\n") for l in open(path, encoding="utf-8") if l.strip() and not l.startswith("#")]


class Finder:
    def __init__(self):
        exact, loose = [], []
        for l in rows("names.txt"): (exact if l.startswith("c:") else loose).append(re.escape(l[2:].strip() if l.startswith("c:") else l.strip()))
        wrap = lambda names, flags: re.compile(r"(?<![A-Za-z0-9])(?:" + "|".join(sorted(names, key=len, reverse=True)) + r")(?![A-Za-z0-9])", flags) if names else None
        self.names = [p for p in (wrap(exact, 0), wrap(loose, re.I)) if p]
        self.private = [(re.compile(p), what) for p, what in PRIVATE]
        self.allowed = [l.split("\t") for l in rows("names-allowed.tsv")]

    def ok(self, path, name): return any(fnmatch.fnmatch(path, a[0]) and a[1].lower() in ("*", name.lower()) for a in self.allowed)

    def look(self, path, text, first=1):
        out = []
        for n, line in enumerate(text.splitlines(), first):
            for p in self.names: out += [f"{path}:{n}: the name \"{m.group(0)}\"" for m in p.finditer(line) if not self.ok(path, m.group(0))]
            for p, what in self.private: out += [f"{path}:{n}: {what}" for m in p.finditer(line) if not self.ok(path, m.group(0))]
        return out


def is_text(data): return b"\0" not in data[:8000]


def show(ref, path):
    r = subprocess.run(["git", "-C", DEV, "show", f"{ref}:{path}"], capture_output=True)
    return r.stdout if r.returncode == 0 else b""


def libraries(ref, folder):
    """The folders of Libs an app's CMake files name, and those these name in turn; and what the build fetches."""
    known = {p.split("/")[1] for p in git("ls-tree", "-d", "--name-only", ref, "Libs/").splitlines()}
    todo, libs, fetched = [folder], set(), set()
    while todo:
        f = todo.pop()
        for p in git("ls-tree", "-r", "--name-only", ref, "--", f + "/").splitlines():
            if f.split("/")[-1] in THIRD_PARTY or not (p.endswith("CMakeLists.txt") or p.endswith(".cmake")): continue
            text = re.sub(r"(?m)#.*$", "", show(ref, p).decode(errors="replace"))
            fetched |= {m.lower() for m in re.findall(r"(?:FetchContent_Declare|CPMAddPackage)\s*\(\s*(?:NAME\s+)?\"?([\w.:/-]+)", text)}
            for lib in known:
                if lib not in libs and re.search(rf"(?<![\w-]){re.escape(lib)}(?![\w-])", text): libs.add(lib); todo.append("Libs/" + lib)
    return libs, fetched


def texts(path, data):
    """What a reader could see of a file: every line of a document, the quoted texts of code. Numbers don't count."""
    t = data.decode(errors="replace")
    if path.endswith((".sh", ".yml", "CMakeLists.txt")): t = re.sub(r"(?m)^\s*#.*$|\s#\s.*$", "", t)
    if path.endswith(CODE + ("CMakeLists.txt",)): t = "\n".join(m for m in re.findall(r'"((?:[^"\\\n]|\\.)*)"', t) if re.search(r"[A-Za-z\u0590-\u05ff]{3}", m) and not re.fullmatch(r"[\w./-]+\.(?:h|hpp)", m))
    return {re.sub(r"\d+", "0", l).strip() for l in t.splitlines()} - {""}


def new_since(old, ref, folder, libs):
    out, paths = [], [folder + "/"] + [f"Libs/{l}/" for l in sorted(libs)]
    for line in git("diff", "--name-status", "--no-renames", old, ref, "--", *paths).splitlines():
        how, path = line.split("\t", 1)
        if how == "D" or re.search(r"/(docs/release-notes|docs/releases|Tools/release_notes)/\d|/Tests?/|Tests?\.(cpp|mm)$|/\.gitignore$", path): continue
        if path.lower().endswith(MEDIA): out.append(f"{path}: {'new' if how == 'A' else 'changed'} picture, sound, font or document"); continue
        a, b = (show(old, path) if how != "A" else b""), show(ref, path)
        if not is_text(b): out.append(f"{path}: {'new' if how == 'A' else 'changed'} file that isn't text"); continue
        fresh = texts(path, b) - texts(path, a)
        if fresh: out.append(f"{path}: {len(fresh)} new text(s), e.g. \"{sorted(fresh, key=len)[-1][:90]}\"")
    (l0, f0), (l1, f1) = libraries(old, folder), libraries(ref, folder)
    return out + [f"new library: {x}" for x in sorted((l1 - l0) | (f1 - f0))]


def folder_of(app, ref):
    f = FOLDERS.get(app.lower()) or next((d for d in git("ls-tree", "-d", "--name-only", ref).splitlines() if d.lower().replace(" ", "") == app.lower().replace(" ", "")), None)
    return f or sys.exit(f"error: no app '{app}' in {ref}")


def approvals(folder): return [r for r in (l.split("\t") for l in rows("approvals.tsv")) if len(r) >= 4 and r[1] == folder]


def scan_app(ref, folder, libs):
    find, bad = Finder(), []
    for base in [folder] + [f"Libs/{l}" for l in sorted(libs) if l not in THIRD_PARTY]:
        for path in git("ls-tree", "-r", "--name-only", ref, "--", base + "/").splitlines():
            bad += [x.replace(":1:", ": in its name:", 1) for x in find.look(path, os.path.relpath(path, base))]
            if path.lower().endswith(MEDIA): continue
            data = show(ref, path)
            if is_text(data): bad += find.look(path, data.decode(errors="replace"))
    return find, bad


def check(app, ref):
    commit = git("rev-parse", "--verify", ref + "^{commit}").strip(); folder = folder_of(app, commit)
    libs, fetched = libraries(commit, folder); find, bad = scan_app(commit, folder, libs)
    licence = "".join(show(commit, f"{folder}/{f}").decode(errors="replace") for f in LICENCE_FILES)
    if not licence and (libs or fetched): bad.append(f"{folder}: no licence file ({', '.join(LICENCE_FILES)})")
    for lib in sorted(libs & set(THIRD_PARTY)):
        if THIRD_PARTY[lib].lower() not in licence.lower(): bad.append(f"{folder}: the licence file says nothing about {THIRD_PARTY[lib]}")
    for lib in sorted(fetched):
        if lib not in FETCHED: bad.append(f"{folder}: the build fetches {lib}, which this check doesn't know (its licence?)")
        elif FETCHED[lib].lower() not in licence.lower(): bad.append(f"{folder}: the licence file says nothing about {FETCHED[lib]}")
    if "makeasound" in fetched and not re.search(r"VST ?3", licence): bad.append(f"{folder}: the licence file says nothing about the VST3 SDK (makeasound brings it)")
    done, new, last = approvals(folder), [], None
    if done:
        last = done[-1]; new = new_since(last[3], commit, folder, libs)
        bad += find.look("commit messages", git("log", "--format=%B", f"{last[3]}..{commit}", "--", folder + "/"))
    print(f"{folder} at {commit[:7]}; libraries: {', '.join(sorted(libs | fetched))}")
    for title, items in (("Must be fixed", bad), (f"New since the last approval ({last[2]}, {last[0]})" if last else "", new)):
        if items: print(f"\n{title} ({len(items)}):"); print("\n".join("  " + i for i in items))
    if not last: print("\nNever approved: the Legal Dept. session reviews the whole app first.")
    elif not bad and not new: print(f"OK: nothing new to review since {last[2]} (approved {last[0]})."); return 0
    print("\nNOT CLEARED: fix what must be fixed, then ask the Legal Dept. session to review this commit."); return 1


def scan(paths):
    find, bad = Finder(), []
    for p in paths:
        if not os.path.exists(p): sys.exit(f"error: no {p}")
        for f in ([p] if os.path.isfile(p) else [os.path.join(d, n) for d, _, ns in os.walk(p) for n in ns]):
            bad += [x.replace(":1:", ": in its name:", 1) for x in find.look(os.path.basename(f), os.path.basename(f))]
            data = open(f, "rb").read()
            if not f.lower().endswith(MEDIA) and is_text(data): bad += find.look(f, data.decode(errors="replace"))
    print("\n".join(bad) if bad else "OK: no other maker's name, no private detail"); return 1 if bad else 0


def approve(app, ref, note):
    commit = git("rev-parse", "--verify", ref + "^{commit}").strip(); folder = folder_of(app, commit)
    _, bad = scan_app(commit, folder, libraries(commit, folder)[0])
    if bad: print("\n".join(bad)); sys.exit("error: not approved: the scan still finds these (fix them, or allow them in names-allowed.tsv with a reason)")
    v = re.search(r"project\s*\([^)]*?VERSION\s+([\d.]+)", show(commit, f"{folder}/CMakeLists.txt").decode(errors="replace"))
    v = v.group(1) if v else show(commit, f"{folder}/Tools/VERSION").decode(errors="replace").strip() or "?"
    with open(os.path.join(LEGAL, "approvals.tsv"), "a", encoding="utf-8") as f:
        f.write("\t".join([datetime.date.today().isoformat(), folder, v, commit, " ".join(note.split())]) + "\n")
    print(f"approved: {folder} {v} at {commit[:7]}"); return 0


def status():
    for folder in FOLDERS.values():
        d = approvals(folder); print(f"{folder:10} {d[-1][2] + ', ' + d[-1][0] + ', ' + d[-1][3][:7] if d else 'never approved'}")
    return 0


a = sys.argv[1:]
if a[:1] == ["check"] and len(a) in (2, 3): sys.exit(check(a[1], a[2] if len(a) == 3 else "HEAD"))
if a[:1] == ["scan"] and len(a) > 1: sys.exit(scan(a[1:]))
if a[:1] == ["approve"] and len(a) == 4: sys.exit(approve(*a[1:]))
if a == ["status"]: sys.exit(status())
sys.exit(__doc__)
