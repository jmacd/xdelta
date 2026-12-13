"""Include published GitHub Releases as posts ahead of Material's blog discovery."""

import json
import os
import re
from itertools import chain
from pathlib import Path
from tempfile import TemporaryDirectory

from mkdocs.structure.files import File

# Xdelta 3.2.2 was the last release before the blog began mirroring notes.
LAST_HISTORICAL_RELEASE = "2026-10-09T03:36:34Z"
# Material's blog plugin reads post sources from disk during discovery.
post_sources = TemporaryDirectory()


def on_files(files, *, config):
    snapshot = os.environ.get("XDELTA_RELEASES_JSON")
    if snapshot is None:
        return

    pages = json.loads(Path(snapshot).read_text(encoding="utf-8"))
    for release in chain.from_iterable(pages):
        tag = release["tag_name"]
        if release["draft"] or not re.fullmatch(r"v[13]\.\d+\.\d+", tag):
            continue
        published = release["published_at"]
        if published <= LAST_HISTORICAL_RELEASE:
            continue
        body = release["body_html"]
        if not body or not body.strip():
            raise ValueError(f"GitHub Release {tag} has no release notes")

        source = Path(post_sources.name, f"release-{tag}.md")
        source.write_text(
            f"---\ndate: {published}\n---\n\n# Xdelta {tag[1:]}\n\n"
            f"<div>\n{body}\n</div>\n\n"
            f"[Downloads on GitHub]({release['html_url']})\n",
            encoding="utf-8",
        )
        files.append(
            File.generated(config, f"blog/posts/{source.name}", abs_src_path=str(source))
        )
