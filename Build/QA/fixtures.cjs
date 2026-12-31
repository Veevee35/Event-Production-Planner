// Old interactive test pages report errors in their own DOM, even on HTTP success.
'use strict';
const {chromium} = require('playwright');
const fs = require('node:fs'), path = require('node:path');
const {pathToFileURL} = require('node:url');
const folder = path.join(__dirname, '../ShowPlannerTests');

(async () => {
  const browser = await chromium.launch();
  try {
    const files = fs.readdirSync(folder).filter(file => file.endsWith('.html')).sort();
    if (!files.length) throw Error('Missing HTML tests');
    await Promise.all(files.map(async file => {
      const page = await browser.newPage({viewport:{width:1440, height:900}});
      const errors = [];
      page.on('pageerror', e => errors.push(e.message));
      page.on('requestfailed', r => errors.push(r.url()));
      const status = page.locator('#result, #report').first();
      try {
        await page.route(/^https?:/, route => route.abort());
        await page.goto(pathToFileURL(path.join(folder, file)).href);
        await page.waitForFunction(() => /PASS|FAIL/i.test(document.querySelector('#result,#report')?.textContent),
          null, {timeout:15000});
        const result = (await status.innerText()).trim();
        if (!/^(?:(?:COVERAGE|TRUCK)_UI_)?PASS(?:ED)?(?:\s|$)/i.test(result)) errors.push(result);
        if (!errors.length) console.log(file, result);
      } catch (e) {
        errors.push(e.message);
      } finally {
        if (errors.length) {
          console.error(file, errors.join('\n'));
          process.exitCode = 1;
        }
        await page.close();
      }
    }));
  } finally {
    await browser.close();
  }
})().catch(e => {console.error(e); process.exitCode = 1});
