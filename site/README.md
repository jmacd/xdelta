# Xdelta documentation site

This directory contains the [MkDocs](https://www.mkdocs.org/) +
[Material](https://squidfunk.github.io/mkdocs-material/) source for the Xdelta
documentation site published at <https://jmacd.github.io/xdelta/>.

The pages here were migrated from the project's old `wiki` branch and updated
for the current 3.2.x sources (armor mode, liblzma, `merge`/`recode`, and the
Apache 2.0 license).

Material's blog plugin publishes posts from `docs/blog/posts/`, newest first.
To publish a post, add a Markdown file there with a `date` in its YAML front
matter and a `# Title` heading. The filename becomes the post's permalink.
The [blog](https://jmacd.github.io/xdelta/blog/) includes the original
2004-2016 posts from [Blogger](https://xdelta.blogspot.com/).

For a release, follow [the release checklist](../RELEASING.md). The site build
adds the published GitHub Release notes to the blog automatically.

## Build and preview locally

```sh
cd site
python -m venv .venv && . .venv/bin/activate   # optional
pip install -r requirements.txt
mkdocs serve        # live preview at http://127.0.0.1:8000/
mkdocs build        # static output in site/_site/
```

Local builds use the checked-in posts. To include published release posts in a
preview, fetch the same snapshot used by CI:

```sh
export XDELTA_RELEASES_JSON="$(mktemp)"
gh api --paginate --slurp -H 'Accept: application/vnd.github.html+json' \
  'repos/{owner}/{repo}/releases?per_page=100' > "$XDELTA_RELEASES_JSON"
mkdocs serve
```

## Deployment

The site is built and deployed to GitHub Pages by
[`.github/workflows/site.yml`](../.github/workflows/site.yml) on every push to
`main` that touches `site/` and after each successful release workflow.
