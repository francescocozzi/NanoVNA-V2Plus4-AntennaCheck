#!/usr/bin/env python3
"""Builds the web flasher site: flasher/index.html plus the .bin files of the
GitHub releases and firmware/manifest.json describing them.

Usage:  python3 tools/build_flasher_site.py [out_dir] [--local file.bin ...]
Needs the gh CLI, logged in (in GitHub Actions: GH_TOKEN). --local adds
files from disk instead (to try the page with `python3 -m http.server`).

The board of every image comes from the word at offset 0x800
(BOARD_REVISION_MAGIC), not from its name: a file for the wrong board can
never be listed under another one.
"""
import hashlib, json, os, re, shutil, struct, subprocess, sys, tempfile

MAGICS = {0xdeadbabf: "plus4", 0xdeadbabb: "v2_2"}
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def board_of(data):
    if len(data) < 0x804:
        return None
    return MAGICS.get(struct.unpack_from("<I", data, 0x800)[0])


def lang_of(name):
    m = re.search(r"-(en|it)\.bin$", name)
    return m.group(1) if m else "en"


def gh(*args):
    return subprocess.run(["gh", *args], check=True, capture_output=True, text=True).stdout


def main():
    args = sys.argv[1:]
    out = "_site"
    local = []
    if "--local" in args:
        i = args.index("--local")
        local = args[i + 1:]
        args = args[:i]
    if args:
        out = args[0]

    fwdir = os.path.join(out, "firmware")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(fwdir)
    shutil.copy(os.path.join(ROOT, "flasher", "index.html"), out)
    open(os.path.join(out, ".nojekyll"), "w").close()

    items = []

    def add(path, name, tag, prerelease, published, notes=""):
        data = open(path, "rb").read()
        board = board_of(data)
        if not board:
            print(f"skip {tag}/{name}: no known board signature at 0x800")
            return
        rel = f"{tag}/{name}"
        os.makedirs(os.path.join(fwdir, tag), exist_ok=True)
        shutil.copy(path, os.path.join(fwdir, rel))
        items.append({
            "tag": tag, "prerelease": prerelease, "date": published[:10],
            "published": published, "board": board,
            "lang": lang_of(name), "file": rel, "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(), "notes": notes,
        })
        print(f"add  {rel}: {board}, {len(data)} bytes")

    if local:
        for p in local:
            add(p, os.path.basename(p), "local", True, "")
    else:
        releases = json.loads(gh("release", "list", "--limit", "20",
                                 "--json", "tagName,isPrerelease,isDraft,publishedAt"))
        with tempfile.TemporaryDirectory() as tmp:
            for r in releases:
                if r["isDraft"]:
                    continue
                tag = r["tagName"]
                d = os.path.join(tmp, tag)
                gh("release", "download", tag, "--pattern", "*.bin", "--dir", d)
                for name in sorted(os.listdir(d)):
                    add(os.path.join(d, name), name, tag, r["isPrerelease"],
                        r["publishedAt"],
                        "Test build, not yet tried on hardware." if r["isPrerelease"] else "")

    # newest release first (to the second: a beta and its release can share
    # a day), languages in file order
    items.sort(key=lambda x: x["published"], reverse=True)
    with open(os.path.join(fwdir, "manifest.json"), "w") as f:
        json.dump(items, f, indent=1)
    print(f"{len(items)} firmware files in {out}")


if __name__ == "__main__":
    main()
