# Event Production Planner tutorial

[Read the Windows tutorial](https://veevee35.github.io/Event-Production-Planner/). The site is independent of the Windows installer.

## Find your way

Choose **First event** on the Windows start screen and follow the highlights in **Advanced start** to build a 500-seat opening. Program the chase in **Light Show** and store cuts in the **Video switcher**. **Lessons** in Show Planner and Show Operations opens the library. Use **All topics** to browse, **Guided paths** to follow a task or the search field to look inside the lessons. **Guide** still opens help for your current tool.

On the site, select LED check, Preview, Walk-on or Lectern to follow the same opening from setup to the host’s first line. Each view links to its lesson. Lessons start at .1 in each chapter. For example, search for `11.1` to find the first crew lesson. **All tools** has paths and a menu index. A path lets you jump between lessons without marking them complete. The resume link on the home page remembers your last lesson and path in that browser. The installed **Start Here** manual includes a shorter task index.

## Maintain the lessons

The [pre-show checklist](https://veevee35.github.io/Event-Production-Planner/pre-show.html) is a web-only companion to the numbered lessons. Edit `checks.mjs` to change its tasks. Each section uses the first linked lesson’s image and adds a return link to every listed lesson. Checklist marks last within the browser tab and do not change lesson progress. Run `node Docs/Tutorial/test-checks.cjs` after building the site with the [browser test dependencies](../../Build/QA/README.md) installed.

Website numbers follow the chapter order and the position of each lesson in `directory.json`. Keep IDs stable so that bookmarks and progress still work. Choose one representative screenshot per chapter in `artwork.mjs`. Set its visible width and horizontal and vertical center as percentages of the source image. Check the framing at desktop and phone sizes. For new captures use sample shows without personal details, invitation codes or credentials.

**All tools** draws the Show Planner tabs and Operations departments from the application. Keep the native menu index, walkthrough links and any tab aliases in build.mjs in sync. A missing guide target fails the build. The release workflow leaves downloads on the public release list until both assets are available.

Edit the JSON lessons in this folder. Keep the existing IDs so links and progress saved in the browser keep working. Step text supports bold labels and inline keyboard keys. Add new screenshots to the guide folder or here. Check for real venue, customer, network and account information before committing.

The Windows library and website share `directory.json`. Each lesson ID must belong to exactly one topic. Each guided path lists its name, ordered lesson IDs and a permanent URL slug. Keep published IDs and slugs stable. Register new source files in the `files` array in `build.mjs`. Run `python Build/Pack-Guide65.py` from the repository root after changing a lesson or the directory.

Use the two synthetic sample projects under `practice`. Both contain virtual cameras with VISCA disabled. The cable example matches all 84 route IDs in the guide CSV. Keep these fixtures independent from operator projects and strip discovered sources from any replacement samples.

## Refresh screenshots

Capture the same synthetic show and panel shown in each lesson. For the front-row seating example, use the development build with `-TSAVSample=Conference -TSAVAdvanced -TSAVOutdoor -TSAVScreens -TSAVCrowdView -TSAVCrowdDistance=156` at 1920 × 1080. Review the resulting Audience.png before replacing Docs/Guide/Crowd.png. Check the two monitor crops in the switcher exercise if the monitor positions change.

The build counts screenshots across the website and the installed HTML manuals, including text links to full-size views. It checks filenames with exact casing. Check the count against the reviewed captures and confirm the example in each image matches its caption.

## Build and check

From the repository root with Node.js 22 or newer, run

```sh
node Docs/Tutorial/build.mjs
node --check Docs/Tutorial/guide.js
node Docs/Tutorial/test-downloads.mjs
python -m http.server 8732 --bind 127.0.0.1 --directory Saved/TutorialSite
```

Open http://127.0.0.1:8732/ and check the lesson navigation, search, progress, image viewer and the three practice exercises. The build checks all local links, image paths, fragment targets and project structure. It emits static HTML pages and a list of public files in `Saved/TutorialFiles.json`. No external packages or analytics are used.

For a browser check with Playwright and Chromium installed, run `node Build/ShowPlannerTests/tutorial66-browser.cjs` after building the site. After packing the Windows guide, run `node Build/ShowPlannerTests/workspace65-browser.cjs` to check both in-app libraries.

## Publish

The site takes its guide version from `Build/Installer/version.txt`. Each page checks the public GitHub tag for that exact version. Once the MSI and SHA-256 file have both finished uploading to a public, stable release, the page enables direct links to that pair. A draft, an incomplete upload or an unavailable API leaves **Windows releases** pointing to the release list. Check both links in a fresh browser session after publishing.

Keep the editable source on `main`. Publish only the files in the generated manifest, preserving their paths relative to `Saved/TutorialSite`, at the root of the dedicated `gh-pages` branch. Include the empty `.nojekyll` file. Check for independent changes on the remote first and fast-forward without forcing. In **Settings → Pages**, use **Deploy from a branch** with **gh-pages** and **/ (root)**. Check the deployment and open the public site after it completes.
