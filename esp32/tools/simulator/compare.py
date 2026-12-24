"""Puts two folders of pictures from `run.py screens` side by side in one web page."""
import base64
from html import escape
from pathlib import Path

PAGE = """<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width">
<title>Screen changes</title>
<style>
  :root {{ color-scheme: light dark; }}
  body {{ margin: 0 auto; max-width: 1100px; padding: 16px; font: 15px/1.45 system-ui, sans-serif;
          background: light-dark(#efede7, #1d1d1f); }}
  .row {{ display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; }}
  figure {{ margin: 0; }}
  img {{ display: block; width: 100%; }}
  .difference {{ position: relative; isolation: isolate; filter: invert(1); }}
  .difference img + img {{ position: absolute; inset: 0; mix-blend-mode: difference; }}
</style>
<h1>Screen changes</h1>
<p>{summary}</p>
<p>From the simulator, without ghosting. Not evidence about a physical reader.</p>
{screens}
</html>
"""


def pictures(folder):
    """Name to PNG bytes. The number in front is dropped: a new screen moves the later ones."""
    return {path.stem.split("-", 1)[1]: path.read_bytes()
            for path in sorted(Path(folder).glob("[0-9]*-*.png"))}


def image(data):
    return f'<img alt="" src="data:image/png;base64,{base64.b64encode(data).decode()}">'


def compare(before_folder, after_folder, page):
    """Write the page and return one line that says which screens changed."""
    before, after = pictures(before_folder), pictures(after_folder)
    if not before or not after:
        raise ValueError(f"no pictures in {after_folder if before else before_folder}")
    parts, screens = [], []
    for kind, names in (
            ("Changed", [name for name in after if name in before and after[name] != before[name]]),
            ("New", [name for name in after if name not in before]),
            ("Gone", [name for name in before if name not in after])):
        if names:
            parts.append(f"{kind}: {', '.join(names)}.")
        for name in names:
            figures = [f"<figure>{image(folder[name])}<figcaption>{label}</figcaption></figure>"
                       for label, folder in (("Before", before), ("After", after))
                       if name in folder]
            if kind == "Changed":
                figures.append(f'<figure><div class="difference">{image(before[name])}'
                               f"{image(after[name])}</div>"
                               "<figcaption>What differs, in black</figcaption></figure>")
            screens.append(f"<h2>{escape(name)} ({kind.lower()})</h2>\n"
                           f'<div class="row">{"".join(figures)}</div>')
    summary = " ".join(parts) or f"None of the {len(after)} screens changed."
    Path(page).write_text(PAGE.format(summary=escape(summary), screens="\n".join(screens)))
    return summary
