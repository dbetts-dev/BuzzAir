// Called by build.py: node pdf.js <url> <out.pdf> <footer name> [...]
const { chromium } = require("playwright");
(async () => {
  const a = process.argv.slice(2), b = await chromium.launch(), p = await b.newPage();
  for (let i = 0; i < a.length; i += 3) {
    await p.goto(a[i]); await p.waitForTimeout(1500);
    await p.pdf({ path: a[i + 1], format: "Letter", printBackground: true, displayHeaderFooter: true,
      headerTemplate: "<span></span>",
      footerTemplate: `<div style="font-size:8px;width:100%;text-align:center;color:#6b6358">${a[i + 2]} · page <span class="pageNumber"></span> of <span class="totalPages"></span></div>`,
      margin: { top: "14mm", bottom: "16mm", left: "14mm", right: "14mm" } });
  }
  await b.close();
})();
