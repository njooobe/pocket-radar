#!/usr/bin/env python3
"""Checks the documents: each English one has its Italian twin, and every link
leads somewhere.

    tools/dev/check_docs.py

- A document (a Markdown file anywhere, a page in docs/) is in English,
  NAME.md, with its Italian twin beside it, NAME.it.md. Each opens with the
  line that leads to the other.
- Links and pictures that point inside the repo, or to it on GitHub, lead to a
  file. An English document points to English documents and pictures
  (NAME.md, NAME.png); an Italian one to their Italian twins where they exist
  (NAME.it.md, NAME.it.png).
- Paths to a document named in the code (docs/power.md) lead to a file.

Standard library only: it runs before anything is built.
"""
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REPO_URL = "https://github.com/njooobe/pocket-radar/blob/main/"
TEXT_SUFFIXES = {".cpp", ".h", ".c", ".kt", ".kts", ".py", ".sh", ".yml", ".yaml", ".txt", ".cmake", ".csv",
                 ".md", ".html", ".xml", ".projbuild", ".toml", ".gradle", ".properties"}
TEXT_NAMES = {"Kconfig", "CMakeLists.txt"}

MD_LINK = re.compile(r"\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
HTML_LINK = re.compile(r"(?:src|href)=\"([^\"]+)\"")
FENCE = re.compile(r"^```.*?^```", re.S | re.M)
DOC_PATH = re.compile(r"(?<![\w./-])((?:[\w-]+/)+[\w.-]+\.md)\b")


def repo_files() -> list[str]:
    out = subprocess.run(["git", "ls-files", "--cached", "--others", "--exclude-standard"], cwd=ROOT,
                         check=True, capture_output=True, text=True).stdout
    return sorted(p for p in out.splitlines() if (ROOT / p).is_file())


def is_document(path: str) -> bool:
    return path.endswith(".md") or (path.startswith("docs/") and path.endswith(".html"))


def italian(path: str) -> bool:
    return ".it." in Path(path).name


def twin(path: str) -> str:
    """The other language's file: docs/power.md <-> docs/power.it.md."""
    p = Path(path)
    if italian(path):
        return str(p.with_name(p.name.replace(".it.", ".", 1)))
    return str(p.with_name(f"{p.stem}.it{p.suffix}"))


def switch_line(path: str) -> str:
    """The line that leads to the other language, as it must appear."""
    other = Path(twin(path)).name
    if path.endswith(".html"):
        return (f'<a href="{other}" hreflang="en" lang="en">English</a> · <b>Italiano</b>' if italian(path)
                else f'<b>English</b> · <a href="{other}" hreflang="it" lang="it">Italiano</a>')
    return f"[English]({other}) · **Italiano**" if italian(path) else f"**English** · [Italiano]({other})"


def links(path: str, text: str) -> list[str]:
    if path.endswith(".html"):
        return HTML_LINK.findall(text)
    return MD_LINK.findall(FENCE.sub("", text))


def check_document(path: str, text: str, files: set[str], problems: list[str]) -> int:
    if twin(path) not in files:
        problems.append(f"{path}: no {'English' if italian(path) else 'Italian'} twin ({twin(path)})")
    top = text[text.find("<body>"):][:1000] if path.endswith(".html") else text[:1000]
    if switch_line(path) not in top:
        problems.append(f"{path}: the language line is missing at the top: {switch_line(path)}")
    count = 0
    for target in links(path, text):
        if target.startswith(REPO_URL):
            where = target[len(REPO_URL):].split("#")[0]
        elif re.match(r"^[a-z]+:", target) or target.startswith("#"):
            continue  # another site, an e-mail, a place in the same page
        else:
            where = os.path.normpath(os.path.join(os.path.dirname(path), target.split("#")[0]))
        count += 1
        if not (ROOT / where).exists():
            problems.append(f"{path}: the link {target} leads to nothing")
            continue
        if where == twin(path):
            continue  # the language line
        if italian(path) and not italian(where) and twin(where) in files:
            problems.append(f"{path}: {target} is in English: the Italian document points to {Path(twin(where)).name}")
        if not italian(path) and italian(where):
            problems.append(f"{path}: {target} is in Italian: the English document points to {Path(twin(where)).name}")
    return count


def check_code(path: str, text: str, problems: list[str]) -> None:
    for name in DOC_PATH.findall(text):
        if not ((ROOT / name).exists() or (ROOT / Path(path).parent / name).exists()):
            problems.append(f"{path}: names {name}, which does not exist")


def main() -> int:
    files = repo_files()
    present = set(files)
    problems: list[str] = []
    documents = links_seen = 0
    for path in files:
        p = Path(path)
        if p.suffix not in TEXT_SUFFIXES and p.name not in TEXT_NAMES:
            continue
        try:
            text = (ROOT / path).read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue
        if is_document(path):
            documents += 1
            links_seen += check_document(path, text, present, problems)
        check_code(path, text, problems)
    for problem in problems:
        print(problem)
    if problems:
        print(f"\n{len(problems)} problems in the documents")
        return 1
    print(f"documents: {documents} files, {links_seen} links inside the repo, all fine")
    return 0


if __name__ == "__main__":
    sys.exit(main())
