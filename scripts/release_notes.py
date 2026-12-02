"""Print release notes for a tag."""
from pathlib import Path
import re
import subprocess
import sys

TRAILERS = re.compile(
    r"^(Co-authored-by|Signed-off-by|Acked-by|Reviewed-by|Tested-by): ",
    re.IGNORECASE,
)


def version_of(tag):
    return tag[1:] if tag.startswith("v") and len(tag) > 1 else tag


def heading_is_version(title, version):
    title = title.strip()
    escaped = re.escape(version)
    linked = rf"^\[v?{escaped}\](?:\([^)]*\))?(?:\s|$)"
    plain = rf"^v?{escaped}(?:\s|$|:)"
    return re.match(linked, title) is not None or re.match(plain, title) is not None


def changelog_section(text, version):
    lines = text.splitlines()
    start = None
    level = None
    for index, line in enumerate(lines):
        match = re.match(r"^(#{1,6})\s+(.*?)\s*$", line)
        if match and heading_is_version(match.group(2), version):
            start = index + 1
            level = len(match.group(1))
            break
    if start is None:
        return None
    end = len(lines)
    for index in range(start, len(lines)):
        match = re.match(r"^(#{1,6})\s+", lines[index])
        if match and len(match.group(1)) <= level:
            end = index
            break
    return "\n".join(lines[start:end]).strip() or None


def read_changelog(root, version):
    for name in ("CHANGELOG.md", "CHANGELOG", "CHANGES.md"):
        path = root / name
        if path.is_file():
            section = changelog_section(path.read_text(encoding="utf-8-sig"), version)
            if section:
                return section
    return None


def strip_trailers(message):
    lines = message.splitlines()
    end = len(lines)
    while end > 0 and lines[end - 1].strip() == "":
        end -= 1
    trailer_start = end
    while trailer_start > 0 and TRAILERS.match(lines[trailer_start - 1].strip()):
        trailer_start -= 1
    if trailer_start < end and (trailer_start == 0 or lines[trailer_start - 1].strip() == ""):
        lines = lines[:trailer_start]
    return "\n".join(lines).strip()


def tag_message(ref):
    result = subprocess.run(
        ["git", "for-each-ref", ref, "--format=%(contents)"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        sys.stderr.write(result.stderr)
        raise SystemExit(result.returncode)
    return strip_trailers(result.stdout)


def main():
    tag = sys.argv[1].strip() if len(sys.argv) == 2 else ""
    if re.fullmatch(r"v\d+\.\d+\.\d+", tag) is None:
        sys.stderr.write("usage: release_notes.py <vX.Y.Z>\n")
        raise SystemExit(2)
    ref = f"refs/tags/{tag}"
    resolved = subprocess.run(
        ["git", "rev-parse", "--verify", "--end-of-options", ref],
        check=False,
        capture_output=True,
        text=True,
    )
    if resolved.returncode != 0:
        sys.stderr.write(f"{tag} is not a release tag in this repository\n")
        raise SystemExit(resolved.returncode or 1)
    text = read_changelog(Path("."), version_of(tag)) or tag_message(ref)
    if text:
        sys.stdout.write(text)
        if not text.endswith("\n"):
            sys.stdout.write("\n")


if __name__ == "__main__":
    main()
