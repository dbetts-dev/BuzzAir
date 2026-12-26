"""Rebuild docs/pdf/*.pdf from docs/quick-start.md and docs/manual.md.

Needs: pip install markdown, and Node with Playwright (Chromium).
Run from the repo root:  python tools/docs_pdf/build.py
"""
import pathlib, re, subprocess, tempfile, markdown

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = pathlib.Path(__file__).resolve().parent
GH = "https://github.com/dbetts-dev/BuzzAir/blob/main/"
DOCS = [("BuzzAir-Quick-Start", "quick-start.md", "q", "quick start"),
        ("BuzzAir-Operating-Manual", "manual.md", "m", "operating manual")]


def convert(name, prefix):
    s = (ROOT / "docs" / name).read_text(encoding="utf-8")
    s = re.sub(r"^# .*\n", "", s, count=1)
    slug = lambda t, sep: prefix + "-" + re.sub(r"[^a-z0-9 -]", "", t.lower()).strip().replace(" ", "-")
    h = markdown.Markdown(extensions=["tables", "fenced_code", "toc"],
                          extension_configs={"toc": {"slugify": slug}}).convert(s)

    def fix(m):
        href = m.group(1)
        if href.startswith("#"):
            return f'href="#{prefix}-{href[1:]}"'
        if href.startswith("manual.md"):
            return f'href="BuzzAir-Operating-Manual.pdf#m-{href.split("#")[1]}"' if "#" in href else 'href="BuzzAir-Operating-Manual.pdf"'
        if href.startswith("quick-start.md"):
            return 'href="BuzzAir-Quick-Start.pdf"'
        if href.startswith("http"):
            return m.group(0)
        p, base = href, "docs/"
        while p.startswith("../"):
            p, base = p[3:], ""
        return f'href="{GH}{base}{p}"'

    h = re.sub(r'href="([^"]+)"', fix, h)
    return h.replace("<table>", '<div class="scroll"><table class="stack">').replace("</table>", "</table></div>")


def main():
    tpl = (HERE / "template.html").read_text(encoding="utf-8")
    svg = re.sub(r"<\?xml.*?\?>", "", (ROOT / "design" / "buzzair-mark.svg").read_text(encoding="utf-8"))
    head = tpl.split("<body>")[0].replace(":root{color-scheme:light dark;", ":root{color-scheme:light;")
    head = re.sub(r"light-dark\(([^,]+),[^)]+\)", r"\1", head)
    head = head.replace("</style>", "@page{size:Letter}header{padding:20px 16px 0;-webkit-print-color-adjust:exact;"
                        "print-color-adjust:exact}nav,.top,footer{display:none}h2,h3{break-after:avoid}"
                        "tr,pre,blockquote{break-inside:avoid}table{font-size:13px}body{font-size:14.5px}</style>")
    hdr = re.search(r"<header>.*?</header>", tpl, re.S).group(0).replace("%SVG%", svg)
    out = ROOT / "docs" / "pdf"
    out.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        jobs = []
        for pdf, md, prefix, sub in DOCS:
            h = hdr.replace("<h1>BuzzAir</h1>", f"<h1>BuzzAir {sub}</h1>").replace("Quick start and operating manual · ", "")
            page = head.replace("<title>BuzzAir quick start and manual</title>", f"<title>BuzzAir {sub}</title>")
            html = pathlib.Path(tmp) / f"{pdf}.html"
            html.write_text(page + "<body>" + h + '<main class="wrap">' + convert(md, prefix) + "</main></body></html>", encoding="utf-8")
            jobs.append((html.as_uri(), str(out / f"{pdf}.pdf"), pdf.replace("-", " ")))
        subprocess.run(["node", str(HERE / "pdf.js"), *[x for j in jobs for x in j]], check=True)
    print("wrote", ", ".join(str(out / f"{d[0]}.pdf") for d in DOCS))


if __name__ == "__main__":
    main()
