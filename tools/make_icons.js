// Render the scriptlet icons (scriptlets/icons/*.png) from CrossPoint's logo
// (firmware src/images/logo.svg, MIT): 600x900 portrait "covers", the 2:3
// shape of the book covers next to them in the Kindle Library, with the logo
// large and the name underneath. Needs Node with Playwright and Chromium; run
// once when the logo changes, then check in the PNGs:
//   node tools/make_icons.js <out dir> ../crosspoint-reader/src/images/logo.svg
// The PNGs are then reduced to 16 grays (PIL quantize) to keep the scriptlets
// small; tools/package.sh embeds them (scriptlets/*.sh "# Icon:").
const { chromium } = require('playwright');
const fs = require('fs');
const svg = fs.readFileSync(process.argv[3], 'utf8');
const W = 600, H = 900;
// The logo is 162x180: 400 wide keeps its proportions at 444 tall.
const cover = (title, extra) => `<html><body style="margin:0;background:#fff">
<div style="width:${W}px;height:${H}px;position:relative;background:#fff;box-sizing:border-box;
            border:10px solid #000;font-family:'DejaVu Sans',sans-serif">
 <div style="position:absolute;left:90px;top:120px;width:400px;height:444px">${svg.replace('<svg ', '<svg style="width:100%;height:100%" ')}</div>
 ${extra}
 <div style="position:absolute;left:0;right:0;top:640px;text-align:center;font-size:78px;font-weight:bold">CrossPoint</div>
 <div style="position:absolute;left:0;right:0;top:745px;text-align:center;font-size:54px">${title}</div>
</div></body></html>`;
// Magnifying glass for the probe, with a white halo so it stands off the logo.
const glass = `<svg style="position:absolute;left:300px;top:340px;width:250px;height:250px" viewBox="0 0 100 100">
 <circle cx="40" cy="40" r="28" fill="#fff" stroke="#fff" stroke-width="22"/><line x1="61" y1="61" x2="92" y2="92" stroke="#fff" stroke-width="26" stroke-linecap="round"/><circle cx="40" cy="40" r="28" fill="#fff" stroke="#000" stroke-width="10"/>
 <line x1="61" y1="61" x2="92" y2="92" stroke="#000" stroke-width="14" stroke-linecap="round"/></svg>`;
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage({ viewport: { width: W, height: H }, deviceScaleFactor: 1 });
  for (const [name, title, extra] of [['reader', 'Reader', ''], ['probe', 'Probe', glass]]) {
    await p.setContent(cover(title, extra));
    await p.screenshot({ path: process.argv[2] + '/' + name + '.png' });
  }
  await b.close();
})();
