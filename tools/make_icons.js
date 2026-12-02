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
// The probe is a diagnostic, not a reader: it must not look like the app's
// cover (users tapped it by mistake). White on black, no logo, a large
// magnifying glass and its own label.
const probe = `<html><body style="margin:0;background:#000">
<div style="width:${W}px;height:${H}px;position:relative;background:#000;color:#fff;
            font-family:'DejaVu Sans',sans-serif">
 <svg style="position:absolute;left:110px;top:120px;width:380px;height:380px" viewBox="0 0 100 100">
  <circle cx="40" cy="40" r="27" fill="none" stroke="#fff" stroke-width="9"/>
  <line x1="60" y1="60" x2="90" y2="90" stroke="#fff" stroke-width="13" stroke-linecap="round"/></svg>
 <div style="position:absolute;left:0;right:0;top:590px;text-align:center;font-size:84px;font-weight:bold">Device</div>
 <div style="position:absolute;left:0;right:0;top:690px;text-align:center;font-size:84px;font-weight:bold">Probe</div>
 <div style="position:absolute;left:0;right:0;top:800px;text-align:center;font-size:40px">diagnostics</div>
</div></body></html>`;
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage({ viewport: { width: W, height: H }, deviceScaleFactor: 1 });
  for (const [name, html] of [['reader', cover('Reader', '')], ['probe', probe]]) {
    await p.setContent(html);
    await p.screenshot({ path: process.argv[2] + '/' + name + '.png' });
  }
  await b.close();
})();
