# Event Production Planner tutorial

[Read the Windows tutorial](https://veevee35.github.io/Event-Production-Planner/). The site is independent of the Windows installer.

## Maintain the lessons

**All tools** draws the Show Planner tabs and Operations departments from the application. Keep the native menu index, walkthrough links and any tab aliases in build.mjs in sync. A missing guide target fails the build. The release workflow leaves downloads on the public release list until both assets are available.

Edit the JSON lessons in this folder. Keep the existing IDs so links and progress saved in the browser keep working. Step text supports bold labels and inline keyboard keys. Add new screenshots to the guide folder or here. Check for real venue, customer, network and account information before committing.

Use the two synthetic sample projects under `practice`. Both contain virtual cameras with VISCA disabled. The cable example matches all 84 route IDs in the guide CSV. Keep these fixtures independent from operator projects and strip discovered sources from any replacement samples.

## Build and check

From the repository root with Node.js 22 or newer, run

```sh
node Docs/Tutorial/build.mjs
node --check Docs/Tutorial/guide.js
node Docs/Tutorial/test-downloads.mjs
python -m http.server 8732 --bind 127.0.0.1 --directory Saved/TutorialSite
```

Open http://127.0.0.1:8732/ and check the lesson navigation, search, progress, image viewer and the three practice exercises. The build checks all local links, image paths, fragment targets and project structure. It emits static HTML pages and a list of public files in `Saved/TutorialFiles.json`. No external packages or analytics are used.

## Publish

The site takes its guide version from `Build/Installer/version.txt`. Each page checks the public GitHub tag for that exact version. Once the MSI and SHA-256 file have both finished uploading to a public, stable release, the page enables direct links to that pair. A draft, an incomplete upload or an unavailable API leaves **Windows releases** pointing to the release list. Check both links in a fresh browser session after publishing.

Keep the editable source on `main`. Publish only the files in the generated manifest, preserving their paths relative to `Saved/TutorialSite`, at the root of the dedicated `gh-pages` branch. Include the empty `.nojekyll` file. Check for independent changes on the remote first and fast-forward without forcing. In **Settings → Pages**, use **Deploy from a branch** with **gh-pages** and **/ (root)**. Check the deployment and open the public site after it completes.
