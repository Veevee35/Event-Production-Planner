// Build with node Docs/Tutorial/build.mjs. Only explicitly referenced files are published.
import {readFileSync, writeFileSync, mkdirSync, existsSync, readdirSync} from "node:fs";
import {dirname, resolve, join, basename} from "node:path";
import {fileURLToPath} from "node:url";
import assert from "node:assert/strict";
const src=dirname(fileURLToPath(import.meta.url)), root=resolve(src,"../..");
const read=f=>readFileSync(join(src,f),"utf8").replace(/^\uFEFF/,"");
const out=resolve(root,"Saved/TutorialSite");
mkdirSync(join(out,"media"),{recursive:true});
const published=new Set();
function emit(name,data){
  assert(!published.has(name),"Duplicate file "+name);
  published.add(name);
  writeFileSync(join(out,name),data);
}
const repo="https://github.com/Veevee35/Event-Production-Planner";
const version=readFileSync(join(root,"Build/Installer/version.txt"),"utf8").trim();
assert(/^\d+\.\d+\.\d+$/.test(version));
const courses=[["First steps","Workspace.png","basics"],["Stage & venue","StageBuild.png","stage"],["Lighting","LightGobo.png","lighting"],["Video & cameras","LEDRig.png","video"],["Audio & cabling","AudioGallery.png","production"],["Show planning","truck.png","review"],
  ["Production desk","Impact6.png","operations"],
  ["People & logistics","Roster6.png","people"],
  ["Warehouse & fleet","Warehouse6.png","warehouse"],
  ["Signal & labels","Network6.png","signals"],
  ["Engineering","Engineering6.png","engineering"],
  ["Sales & finance","Budget6.png","finance"],
  ["Connected teams","Server6.png","connected"],
  ["Live production","Caller.png","productionlive"],
  ["Design, review & strike","Drawing62.png","design62"],
  ["Intercom controls","ConsoleKeys62.png","intercom62"],
  ["Show calling & rehearsal","Presenter62.png","caller62"],
  ["Video, lighting & network","AVWall62.png","av62"],
  ["Purchasing decisions","Purchasing62.png","purchasing62"],
  ["Readiness & web companion","Stations63.png","readiness63"],
  ["Broadcast communications","Matrix63.png","intercom63"],
  ["Spatial studies","SeatView63.png","spatial63"],
  ["Direct a show","Command63.png","caller63"],
  ["Company workflows","Turnaround63.png","workflow63"],
  ["Server reliability","Standby64.png","reliability64"],
  ["Crew communications","Director64.png","intercom64"],
  ["Hardware control","Atem64.png","hardware64"],
  ["A/V systems","Receivers64.png","av64"],
  ["Tour management","Tour64.png","company64"],
  ["Workspace","Dashboard65.png","workspace65"],
  ["Network and intercom","Qualify65.png","comms65"],
  ["Design studio","Drawing65.png","studio65"],
  ["Broadcast","Outputs65.png","broadcast65"],
  ["Advanced planning","Builder65.png","planning65"]];
const data=Object.fromEntries(courses.map(([, ,key])=>[key,JSON.parse(read(key+".json"))]));
data.review.unshift(...data.production.splice(3));
const lessons=[];
const pad=n=>String(n).padStart(2,"0");
const groups=courses.map(([name,cover,key],i)=>{
  const section={name,cover,key,n:pad(i+1),items:data[key]};
  for(const l of section.items){
    assert(/^[a-z][a-z0-9]*$/.test(l.id)&&!lessons.some(m=>m.id===l.id));
    assert(l.steps.length>=4&&l.caption&&l.check&&l.image&&l.title&&l.intro,l.id);
    l.group=section;l.index=lessons.length;l.num=pad(l.index+1);l.url=l.id+".html";lessons.push(l);
  }
  return section;
});
const paths={
  right:"M5 12h14m-6-6 6 6-6 6",left:"M19 12H5m6-6-6 6 6 6",next:"m9 6 6 6-6 6",down:"m6 9 6 6 6-6",
  search:"M18 10.5a7.5 7.5 0 1 1-15 0 7.5 7.5 0 0 1 15 0Zm-2 5.5 5 5",
  download:"M12 3v12m-5-5 5 5 5-5M4 16v4h16v-4",close:"M5 5l14 14M5 19 19 5",
  zoom:"M4 9V4h5m6 0h5v5M4 15v5h5m6 0h5v-5",check:"m5 12 5 5 9-10",
  book:"M12 6Q7 3 2 5v14q5-2 10 1 5-3 10-1V5q-5-2-10 1v14",
  list:"M4 6h1m4 0h11M4 12h1m4 0h11M4 18h1m4 0h11", menu:"M3 6h18M3 12h18M3 18h18",
  external:"M14 4h6v6m0-6L10 14m-1-9H4v15h15v-5",
  file:"M6 3h8l5 5v13H6zM14 3v6h5m-10 4h7m-7 4h5",
  print:"M7 8V3h10v5M6 18H3V8h18v10h-3m-11-4h10v7H7zM17 11h1",
  plus:"M5 12h14M12 5v14",minus:"M5 12h14"
};
function icon(name){return `<svg class="icon" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="${paths[name]}"/></svg>`}
const gh='<svg width="21" height="21" viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M12 1a11.2 11.2 0 0 0-3.55 21.83c.56.1.77-.24.77-.54v-2.13c-3.12.67-3.78-1.33-3.78-1.33-.51-1.3-1.25-1.64-1.25-1.64-1-.7.08-.69.08-.69 1.13.08 1.72 1.16 1.72 1.16 1 1.72 2.63 1.22 3.27.93.1-.72.39-1.22.71-1.5-2.5-.28-5.12-1.25-5.12-5.55 0-1.22.44-2.23 1.16-3.02-.12-.28-.5-1.42.1-2.98 0 0 .94-.3 3.08 1.15a10.85 10.85 0 0 1 5.62 0c2.14-1.45 3.08-1.15 3.08-1.15.6 1.56.22 2.7.1 2.98a4.35 4.35 0 0 1 1.16 3.02c0 4.31-2.63 5.26-5.13 5.54.4.36.76 1.05.76 2.11v3.1c0 .3.2.65.77.54A11.2 11.2 0 0 0 12 1Z"/></svg>';
const esc=s=>String(s).replaceAll("&","&amp;").replaceAll("<","&lt;").replaceAll(">","&gt;").replaceAll('"',"&quot;");
const fmt=s=>esc(s).replace(/\*\*(.+?)\*\*/g,(_,v)=>"<strong>"+v.replaceAll(" &gt; "," → ")+"</strong>").replace(/\x60(.+?)\x60/g,"<kbd>$1</kbd>");
const imgs=new Set();
function media(name){
  assert(name===basename(name)&&/^[A-Za-z0-9.-]+\.(svg|png)$/.test(name),name);
  imgs.add(name);return "media/"+name+"?v="+version;
}
const baseURL="https://veevee35.github.io/Event-Production-Planner/";
const header=(active)=>`<a class="skip" href="#main">Skip to content</a>
<header><div class="wrap bar"><a class="brand" href="./"><img src="${media("AppIcon.png")}" width="38" height="38" alt="">Event Production Planner</a>
<nav id="topnav" aria-label="Site">${[["Tutorial","./"],["All tools","tools.html"],["Practice files","practice.html"],["Shortcuts","shortcuts.html"]].map(([name,path])=>`<a href="${path}" ${active===name?'aria-current="page"':''}>${name}</a>`).join("")}</nav>
<div class="tools"><button data-search class="find js" aria-label="Search the tutorial">${icon("search")}<span>Search lessons</span><kbd>/</kbd></button><a class="github" href="${repo}" aria-label="GitHub repository" title="GitHub repository">${gh}</a><button id="mobile" aria-label="Navigation" aria-controls="topnav" aria-expanded="false">${icon("menu")}</button></div></div></header>`;
const search=`<dialog id="search"><form method="dialog">${icon("search")}<input type="search" id="query" placeholder="Search lessons, commands or equipment" aria-label="Find a lesson" autocomplete="off"><button aria-label="Close search">${icon("close")}</button></form><div id="hits"></div></dialog>`;
const zoom=`<dialog id="zoom"><div class="zoomhead"><span></span><button class="size" aria-label="Toggle actual size">${icon("zoom")} Actual size</button><button aria-label="Close image" data-dismiss>${icon("close")}</button></div><div class="zoomframe"><img alt=""></div></dialog>`;
const releaseBase=repo+"/releases";
const windowsMsi=releaseBase+"/download/v"+version+"/Event-Production-Planner-"+version+"-Win64.msi";
const installer=(style="")=>`<a class="${style}" data-release="${version}" data-msi="${windowsMsi}" href="${releaseBase}">${icon("download")}<span>Windows releases</span></a>`;
const checksum=`<a data-sha="${windowsMsi}.sha256" hidden>SHA-256</a>`;
const footer=`<footer><div class="wrap"><span>Event Production Planner <i> / </i> Windows guide · ${version}</span>${installer()}${checksum}<a href="${repo}/issues">Report an issue ${icon('external')}</a></div></footer>`;
function page(file,name,desc,html,active="Tutorial",id=""){
  const title=name+" · Event Production Planner";
  emit(file,`<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>${esc(title)}</title><meta name="description" content="${esc(desc)}"><meta name="theme-color" content="#0a0c12">
<link rel="icon" href="media/AppIcon.png"><meta property="og:title" content="${esc(title)}"><meta property="og:description" content="${esc(desc)}"><meta property="og:image" content="${baseURL}${media("UplightsRoom.png")}">
<link rel="stylesheet" href="guide.css?v=${version}"><script>document.documentElement.classList.add('enabled')</script>
<script defer src="catalog.js?v=${version}"></script><script defer src="guide.js?v=${version}"></script></head>
<body data-lesson="${id}">${header(active)}<main id="main">${html}</main>${footer}${search}${zoom}</body></html>\n`);
}
const row=(l,current)=>`<a class="row" href="${l.url}" data-id="${l.id}" ${l===current?'aria-current="step"':''}><span>${l.num}</span><b>${esc(l.title)}</b>${icon("next")}</a>`;
const progress=`<div class="progress js"><span id="counter" aria-live="polite"></span><progress aria-label="Completed lessons" value="0" max="${lessons.length}"></progress></div>`;
const slideList=[["UplightsRoom.png","Audience view"],["FrontFills.png","Stage sightline"],["BackdropOpening.png","LED backdrop"]];
const slides=slideList.map(([file,title],i)=>`<img class="heroimg" src="${media(file)}" alt="${title} in a 3D show" ${i?'hidden loading="lazy"':'fetchpriority="high"'}>`).join("");
const chapters=groups.map(g=>`<section id="${g.key}" class="chapter"><a class="cover ${g.key}" href="${g.items[0].url}"><img loading="lazy" src="${media(g.cover)}" alt=""><span class="tag">Chapter ${g.n}</span><h3>${esc(g.name)}</h3></a><div>${g.items.map(l=>row(l)).join("")}</div></section>`).join("");
const intro="Build a 120-seat conference in 3D. Trace design changes, prepare the crew, rehearse the show and close the books.";
page("index.html","The complete Windows tutorial",intro,`
<section class="hero"><div class="visual">${slides}</div>
<div class="wrap"><div class="headline">
<div class="eyebrow"><span class="signal" aria-hidden="true"><i></i><i></i><i></i><i></i><i></i></span>Windows tutorial<span class="dot"></span>${lessons.length} lessons</div>
<h1>Build your <br>first show<span>.</span></h1>
<p>${intro}</p>
<div class="buttons"><a class="primary" id="start" href="start.html"><span>Start tutorial</span>${icon("right")}</a>${installer("download")}</div></div>
<div class="slides js"><span aria-live="polite" id="viewName">Audience view</span>${slideList.map(([,title],i)=>`<button aria-label="${title}" aria-pressed="${i===0}"></button>`).join("")}</div></div></section>
<section class="wrap index" id="chapters"><div class="section-title"><h2>Tutorial chapters</h2><a class="directorylink" href="tools.html">Browse all tools ${icon("right")}</a>${progress}</div>
<div class="chapters">${chapters}</div>
<div class="info" id="downloads"><strong>Windows ${version}</strong> &nbsp; <span data-status>Look for v${version} in the public releases. The installer and checksum appear here once both are available.</span> ${installer()}${checksum}</div>
<div class="info">Written for <strong>Windows ${version}</strong>. Select any lesson image to open it at full size. <a href="practice.html">Practice with a sample show ${icon("right")}</a></div></section>`);

function photo(image,caption,prime=false){
  return `<figure><a class="shot" href="${media(image)}" aria-label="Enlarge image. ${esc(caption)}"><img src="${media(image)}" alt="${esc(caption)}" ${prime?'fetchpriority="high"':'loading="lazy"'}><span>${icon("zoom")}</span></a><figcaption>${fmt(caption)}</figcaption></figure>`
}
const notices={
 workspace:"Use Edit show to reopen the setup. Settings is on the top bar and under File.",
 fixtures:"A mixed slider moves each light from its current level. Type an exact percentage to match the group.",
 aim:"Check the SVG gobo slot and color tuning before you export a fixture. The viewer can be 500 ft from a projection. Fixture throw is measured separately.",
 switcher:"Select NDI and Spout inputs under External sources. Open Camera control for joystick moves. LB and RB adjust the last control you moved. For fast pans, try Sharp video under Graphics.",
 scenes:"Turn on Blind edit before adjusting a look while the rig is live. Check the scene transition before leaving Blind edit.",
 timeline:"Record camera tracks under Video > Camera control. Rehearse your controller, receiving app and timecode source with external outputs disarmed.",
 blocking:"Use F or the right stick button for Free cam. Press C or click the left stick to lock your shot and move the performer."
};
const demos={
  house:`<h3>Balance the room</h3><p>Set the master to 50%. A zone at 80% now receives a 40% level. Click a zone to change it. These are control levels, not measured light output.</p>
  <div class="fader"><label for="master">House master</label><input id="master" type="range" value="100"><output for="master">100%</output></div><div class="zones">${["Front left","Front right","Middle left","Middle right","Rear left","Rear right"].map((n,i)=>`<button aria-pressed="${i===0}" data-zone="${[15,15,100,100,65,65][i]}">${n} <b></b></button>`).join("")}</div>
  <div class="fader"><label for="level">Front left</label><input id="level" type="range" value="15"><output for="level">15%</output></div>`,
  switcher:`<h3>Rehearse a cut</h3><p>Change the green Preview source, then take it to Program. Notice what happens to the previous live shot.</p><div class="monitors">${["Preview","Program"].map(t=>`<div><div class="feed"></div><b>${t} · <span></span></b></div>`).join("")}</div><div class="sources"><button data-source="0">CAM 1 · Wide</button><button data-source="1">CAM 2 · Detail</button><button class="cut">CUT</button></div><p role="status"></p>`,
  backdrop:`<h3>Calculate a flat LED canvas</h3><p>Try 12 columns of 500 mm cabinets, each 192 pixels wide. Change the row count to see how it affects resolution and physical size.</p>
  <div class="numbers">${["Columns","Rows","Cabinet width (mm)","Cabinet height (mm)","Pixels wide","Pixels high"].map((label,i)=>`<label>${label}<input type="number" min="1" max="${i<2?100:10000}" value="${[12,6,500,500,192,192][i]}"></label>`).join("")}</div><div id="matrix" aria-hidden="true"></div><output role="status"></output><p>Assumes a full rectangular grid. A curve changes the footprint. Leaving an opening changes the installed count.</p>`
};
function lesson(l){
 const prev=lessons[l.index-1],next=lessons[l.index+1];
 const nav=groups.map(g=>`<details ${g===l.group?"open":""}><summary><span>${g.n}</span>${esc(g.name)}${icon("down")}</summary>${g.items.map(m=>row(m,l)).join("")}</details>`).join("");
 const content=`<div class="wrap reader">
 <aside><div class="side"><a href="./#chapters">${icon("left")} All chapters</a>${progress}<nav aria-label="Lessons">${nav}</nav></div></aside>
 <article><div class="breadcrumbs"><a href="./#${l.group.key}">${esc(l.group.name)}</a> ${icon('next')} Lesson ${l.num} of ${lessons.length}<button onclick="print()" class="js" aria-label="Print lesson">${icon("print")}</button></div>
 <h1>${esc(l.title)}</h1><p class="intro">${fmt(l.intro)}</p>
 ${notices[l.id]?`<p class="version"><strong>Tip</strong> ${notices[l.id]}</p>`:""}
 <div class="walk"><ol>${l.steps.map(s=>`<li><h2>${esc(s.title)}</h2><p>${fmt(s.body)}</p></li>`).join("")}</ol>
 <div class="ref">${photo(l.image,l.caption,true)}
 ${l.gallery?.length?`<div class="gallery">${l.gallery.map(g=>photo(g.image,g.caption)).join("")}</div>`:""}
 ${["cables","scenes"].includes(l.id)?`<a class="sample" href="practice.html#${l.id}">${icon('file')} Open the practice files ${icon('right')}</a>`:""}</div></div>
 ${demos[l.id]?`<section class="demo js" id="try"><div class="eyebrow">Browser exercise · Simulation only</div>${demos[l.id]}</section>`:""}
 <div class="check"><h2>${icon("check")} Check your work</h2><p>${fmt(l.check)}</p><button class="complete js" aria-pressed="false">${icon("check")} <span>Mark complete</span></button></div>
 <nav class="end" aria-label="Continue tutorial">
 <a href="${prev?.url||"./#chapters"}">${icon("left")}<span><small>Previous</small>${esc(prev?.title||"All chapters")}</span></a>
 <a href="${next?.url||"practice.html"}"><span><small>Next</small>${esc(next?.title||"Practice files")}</span>${icon("right")}</a></nav></article></div>`;
 page(l.url,l.title,l.intro,content,"Tutorial",l.id);
}
lessons.forEach(lesson);
const download=(path,label)=>`<a class="primary" href="${path}" download>${icon("download")} ${label}</a>`;
page("practice.html","Practice files","Two example projects for lighting playback and FOH cable routes.",`<article class="wrap resource"><div class="eyebrow">Practice files</div><h1>Rehearse with a sample show</h1>
<p class="intro">Download a project, then choose <strong>Open → Show folder</strong> in Event Production Planner. Copy the .tsav file into that folder, choose <strong>Refresh</strong> and open the example. Use <strong>Save as</strong> before editing. Use ${version} for the full tutorial.</p>
<section id="scenes"><div><h2>Lighting playback</h2><p>In <strong>Quick tools → Light show and scenes</strong>, start <strong>Perimeter → Chase 120 BPM</strong>. Then trigger <strong>Stage → Walk on</strong>. Watch the eight stage lights fade up over half a second and hold for eight seconds. The next look should follow automatically while the perimeter chase continues.</p>
${download("Scene-Stack-Practice.tsav","Lighting show · .tsav")}<a href="scenes.html">Follow the scene lesson ${icon("right")}</a></div>${photo("SceneStack.png","Open a stack to see its saved scenes, timing and playback controls.")}</section>
<section id="cables"><div><h2>Stage-right cable pull</h2><p>Open <strong>Quick tools → Top-down cable map</strong> in this 96-seat example. Trace a DMX cable from FOH along the stage-right wall. Follow a truss pickup to its drop. Compare the route, allowances and selected stock length with the sample schedule before changing one bend.</p>
${download("FOH-Cable-Practice.tsav","Cable show · .tsav")}${download("FOH-Cable-Practice.csv","Schedule · CSV")}<a href="cables.html">Follow the cable lesson ${icon("right")}</a></div>${photo("cable.png","The selected run shows the path to follow and its length allowances.")}</section>
<h2>Try it in the browser</h2><div class="resources">${Object.keys(demos).map(id=>`<a href="${id}.html#try">${({house:"Balance house zones",switcher:"Practice a live cut",backdrop:"Calculate an LED canvas"})[id]} ${icon('right')}</a>`).join("")}</div></article>`,"Practice files");
const keys=[
 ["Production search",["Ctrl + K","Find a tool in the 3D window or search records and lessons in Show Planner and Show Operations"],["Up / Down","Move through search results"],["Enter","Open the selected result"],["Esc","Close search or the current guide"]],
 ["Move around the room",["Home","Fit the room"],["F","Focus on the selection"],["Wheel","Zoom in place"],["Shift + wheel","Zoom in finer steps"],["Ctrl + 0","Reset the lens in place"],["Middle drag","Pan"],["Alt + left drag","Orbit"],["Right mouse + W A S D","Move through the room"],["Right mouse + Q / E","Move down or up"],["Right mouse + wheel","Adjust flight speed"],["Esc","Leave presentation view"]],
 ["Edit objects",["W","Move the selection"],["E","Rotate"],["R","Scale"],["Shift after grabbing","Bypass snapping"],["Ctrl or Shift + click","Toggle an object in the room selection"],["Ctrl + D","Duplicate the selection"],["Del","Delete the selection"],["Ctrl + Z / Ctrl + Y","Undo or redo"]],
 ["Light console and aiming",["Ctrl + click","Select one fixture exclusively in the Light console"],["Shift + click","Select a range of fixtures or groups"],["Ctrl + Aim","Aim one light at a time, stage right to stage left"],["Shift + drag","Draw a target line in aim mode"],["Esc","End an aiming sequence"]],
 ["Cable routes",["Ctrl + click","Cycle through overlapping routes in 3D"],["Shift + click","Add a bend"],["Backspace","Go back one point"],["Enter","Finish the route"],["Esc","Stop routing and keep completed links"]],
 ["Show timeline",["Enter","Seek to the value in Go to time"],["Wheel","Zoom at the pointer"],["Shift + wheel","Pan along the timeline"],["Left drag","Move a cue or scrub the ruler"]],
 ["Blocking",["WASD / Left stick","Walk in Follow or Locked cam"],["Mouse / Right stick","Turn the performer in Follow or Locked cam"],["Shift / RT","Walk faster"],["R / A","Start recording or keep the take"],["Backspace / X","Discard the current take"],["Home / Y","Rewind while stopped"],["Esc / B","Keep and return to the timeline"]],
 ["Camera control",["Click a Multiview tile","Move active camera control to that feed"],["D-pad Up / Down","Control the next / previous available camera in Multiview order between takes"],["Right stick","Pan and tilt"],["Left stick up / down","Zoom in / out"],["Left stick left / right","Open / close iris"],["LT / RT","Focus nearer / farther"],["R3 (right stick click)","Toggle continuous autofocus. Either trigger returns to manual."],["LB / RB","Slow down / speed up the last control you moved"],["Settings > Camera control","Choose a controller, dead zone, sensitivities and directions"]],
 ["Free cam in Blocking",["F / R3 (right stick click)","Enter Free cam or return to Follow"],["C / L3 (left stick click)","Lock the view to move the performer. Press again to move the camera."],["WASD / Left stick","Fly while the performer holds position"],["Mouse / Right stick","Aim camera"],["Q, E / LB, RB","Lower or raise camera"],["Shift / RT","Fly faster"]],
 ["Projects",["Ctrl + S","Save"],["Ctrl + Shift + S","Save as"],["Ctrl + O","Open a project"]]];
page("shortcuts.html","Keyboard shortcuts","Room, object, aiming, cable, project and Blocking controls for Windows.",`<article class="wrap resource"><div class="eyebrow">Windows reference</div><h1>Keyboard shortcuts</h1><p class="intro">These are the defaults. Choose <a href="workspace.html">Settings</a> on the top bar or <strong>File &gt; Settings</strong>. Under <strong>Keybinds</strong>, choose <strong>3D viewer &amp; editing</strong> for room shortcuts or <strong>Blocking</strong> for keyboard and gamepad buttons.</p><div class="keys">${keys.map(([name,...rows])=>`<section><h2>${name}</h2><dl>${rows.map(([k,v])=>`<div><dt><kbd>${k}</kbd></dt><dd>${v}</dd></div>`).join("")}</dl></section>`).join("")}</div></article>`,"Shortcuts");
// Generate the menu guide from the same tabs as the desktop app. Unknown tabs fail the build.
const appText=file=>readFileSync(resolve(root,"Build/ShowPlanner",file),"utf8");
const desk=appText("desk.html");
const directory=[];
function section(name,items){
  for (const [title,id] of items){
    const l=lessons.find(k=>k.id===id);
    assert(l,"Missing lesson for "+name+" / "+title+" ("+id+")");
    (l.tools??=[]).push(title,name);
  }
  directory.push({name,items});
}
section("Start & design",[
 ["Quick start and Advanced start","start"],["Open, save and edit a show","workspace"],["Settings, graphics and keybinds","workspace"],["3D view, navigation and Present","workspace"],["Tabs and separate windows","workspace"],["Import a venue and set boundaries","venue"],["Seating and custom furniture","seating"],["Stage decks, stairs and risers","stage"],["Truss and motors","truss"],["Drape and masking","drape"],["Front of house","foh"],["Screens and projection","screens"],["LED backdrop, processors and mapping","backdrop"],["PA and front fills","audio"],["Event calendar","calendar"],["Show inventory","stock"]
]);
section("Operate & rehearse",[
 ["Fixture library and gallery","fixtures"],["Light console, groups and aiming","aim"],["House lights","house"],["Light show and scene stacks","scenes"],["Programming, blind edit and effects","programming"],["DMX patch and Art-Net","exchange"],["Laser preview","lasers"],["Camera control and recording","cameras"],["Video switcher and external sources","switcher"],["Multiview","switcher"],["Camera operators","operators"],["Timeline, MIDI, holds and playback","timeline"],["Blocking and props","blocking"],["Rehearsal and sync reports","rehearse"],["Present and save images","review"]
]);
const plannerTabs=appText("app.js").match(/const tabs=\{([^}]+)\}/)[1];
const aliases={overview:"inventory",cable:"cables",pa:"audio",analysis:"checks"};
const plannerItems=[...plannerTabs.matchAll(/(\w+):'([^']+)'/g)].map(([,k,v])=>[v,aliases[k]||k]);
assert.equal(plannerItems.length,plannerTabs.split(",").length);
section("Show Planner",plannerItems);
section("Engineering studies",[["Sound","engineering"],["Obstacles","obstacles"],["Rigging","reactions"],["Electrical","voltage"],["Routing","routing"],["Evidence","evidence"]]);
const deskNames=Object.fromEntries([...desk.matchAll(/<button id="(\w+)"[^>]*>([^<]+)<\/button>/g)].map(([,k,v])=>[k,v.replaceAll("&amp;","&")]));
let deskCount=0;
for (const [,tabs,name] of desk.matchAll(/<button data-tabs="([^"]+)">([^<]+)<\/button>/g)){
  section(name.replaceAll("&amp;","&"),tabs.split(" ").map(k=>{
    const title=deskNames[k==="team"?"openTeam":k];
    assert(title,"Missing desk tab "+k);
    deskCount++;
    return [title,k==="inventory"?"stock":k];
  }));
}
assert(deskCount>=45);
for(const g of groups.filter(g=>/6[2-5]$/.test(g.key)))section(g.name,g.items.map(l=>[l.title,l.id]));
section("New production tools",[["Shared 3D layouts","sharedlayout"],["Engineering tools","studies"],["Server monitoring and recovery","continuity"]]);
section("Shared services & accounts",[["Production server setup","server"],["Full-duplex crew channels, assignments and text","intercom"],["Headset, priority and detached beltpack","beltpack"],["Whisper mode and direct messages","whisper"],["Roles and access keys","accesskeys"],["Field reports and offline queue","fieldreports"],["Client approval portal","clientreview"],["Server backup and recovery","serverbackup"],["Vendor bills and reconciliation","bills"]]);
const routes=[
 ["Set up an operator station",["role65","dashboard65","layout65","search65","guide65","qualify65","processing65","jitter65"]],
 ["Take a brief through to the production book",["builder65","predict65","drawing65","scenic65","audience65","render65","client65","optimize65","critical65","book65"]],
 ["Rehearse a broadcast before doors",["ndi65","graphics65","director65","outputs65","stream65","gateway65","incident65"]],
 ["Rehearse a caller takeover",["distributed64","inspector64","resolve64","priority64","roles64","huddle64","director64","pins64","handoff64","backup64"]],
 ["Check the video chain",["receivers64","blend64","fiber64","sync64","heat64","atem64","companionkeys64","osc64","timecode64","playbackpair64"]],
 ["Advance a tour",["venues64","tour64","rider64","margin64","package64"]],
 ["Rehearse a connected crew",["station63","matrix63","program63","tally63","rejoin63","soak63","gateway63"]],
 ["Call a multi-room event",["companion63","preflight63","presenters63","command63","rooms63","rules63","activity63"]],
 ["Turn a ballroom",["standards63","scantrace63","seatview63","shotlist63","clashes63","flip63","scores63"]],
 ["Approve and install a room",["designsync","designhistory","drawings","designreview","asbuilt","strike"]],
 ["Prepare for doors",["designmedia","intercomcheck","rundown62","presenter62","replay62","rehearsal62"]],
 ["Plan a show",["start","stage","backdrop","cables","checks","calendar","stock"]],
 ["Revise an approved design",["impact","engineering","budget","changes","sheets","clientreview"]],
 ["Prepare a truck",["assets","kits","picking","access","fleet","docks","ready"]],
 ["Call the crew",["calendar","roster","handoff","messages","sheets","mobile"]],
 ["Run a rehearsal",["programming","switcher","blocking","timeline","rehearse","lipsync"]],
 ["Close out the job",["assets","maintenance","timecards","bills","invoices","report"]]
];
const lessonLink=(id,title)=>{const l=lessons.find(x=>x.id===id);assert(l,id);return '<a href="'+l.url+'"><span>'+l.num+'</span>'+esc(title||l.title)+icon("next")+'</a>'};
const menuCards=(name,links)=>'<section><h3>'+esc(name)+'</h3>'+links.join("")+'</section>';
page("tools.html","All tools and workflows","Find an Event Production Planner control by menu, or follow a job from design through payment.",
 '<article class="wrap resource toolbox"><div class="eyebrow">Windows '+version+' / Tool directory</div><h1>All tools</h1>'+
 '<p class="intro">Start with a workflow or find the menu you have open. Each link leads to a walkthrough with a final check.</p>'+
 '<div class="toolsearch js"><label for="filtertools">Find a tool</label><input type="search" id="filtertools" placeholder="Try cable, invoice or camera"><span role="status" id="toolcount"></span></div>'+
 '<div id="workflows"><h2>Follow a workflow</h2><div class="toolgrid">'+routes.map(([name,ids])=>menuCards(name,ids.map(id=>lessonLink(id)))).join("")+'</div></div>'+
 '<h2>Browse by menu</h2><div class="toolgrid" id="toolmenu">'+directory.map(d=>menuCards(d.name,d.items.map(([title,id])=>lessonLink(id,title)))).join("")+'</div></article>',"All tools");
console.log(plannerItems.length+" planner tabs, "+deskCount+" Operations tabs, "+routes.length+" walkthrough paths");
const entries=lessons.map(l=>({id:l.id,url:l.url,title:l.title,group:l.group.name,words:[...(l.tools||[]),l.intro,...l.steps.map(s=>s.title+" "+s.body),l.check].join(" ").replace(/[*\x60]/g,"")}));
emit("catalog.js","const lessons="+JSON.stringify(entries)+";\n");
emit(".nojekyll","");
emit("guide.js",read("guide.js"));
emit("guide.css",read("guide.css").replaceAll("media/Switcher.png",media("Switcher.png")));
for(const file of imgs){
 const folder=file==="AppIcon.png"?resolve(root,"Build/ShowPlanner"):existsSync(join(src,file))?src:resolve(src,"../Guide");
 assert(readdirSync(folder).includes(file),"Missing or incorrect image case "+file);
 emit("media/"+file,readFileSync(join(folder,file)));
}
// The installed manuals also open full-size captures through text links.
// Check those files without adding the offline-only images to the public site.
const screenshots=new Set([...imgs].filter(n=>n.endsWith(".png")&&n!=="AppIcon.png"));
const offline=new Set(), guideFiles=new Set(readdirSync(resolve(src,"../Guide")));
for(const page of readdirSync(resolve(src,"..")).filter(n=>n.endsWith(".html"))){
  for(const [,file] of read("../"+page).matchAll(/(?:src|href)=["']Guide\/([^"'?#]+\.png)\b/gi)){
    assert(guideFiles.has(file),page+" references missing or incorrectly cased image "+file);
    screenshots.add(file);
    offline.add(file);
  }
}
console.log(screenshots.size+" screenshots across both guides, including "+offline.size+" linked from the offline manuals");
for(const name of ["Scene-Stack-Practice","FOH-Cable-Practice"]){
 const text=read("practice/"+name+".json"), state=JSON.parse(text);
 assert(state.formatVersion===1&&state.objects.length===50&&JSON.parse(state.showPlan).state.cable.runs.length);
 assert(!/ndi:\/\/|[a-z]:\\\\|\\Users\\|\.local\b|192\.168/i.test(text),"Check practice media");
 emit(name+".tsav",text);
}
emit("FOH-Cable-Practice.csv",readFileSync(resolve(src,"../Guide/FOH-Cable-Practice.csv")));
let links=0;
for(const file of published)if(file.endsWith(".html")){
 const html=readFileSync(join(out,file),"utf8");
 assert(!html.includes("undefined")&&!html.includes("\uFFFD"),file);
 for(const [,url] of html.matchAll(/(?:href|src)="([^"]+)"/g)){
   if(url.startsWith("https://"))continue;
   let [target,anchor]=url.split("#");
   target=target.split("?")[0];
   target=target==="./"?"index.html":target||file;
   assert(published.has(target),file+" → "+target);
   if(anchor)assert(readFileSync(join(out,target),"utf8").includes('id="'+anchor+'"'),url);
   links++;
 }
}
console.log(lessons.length+" lessons, "+lessons.reduce((n,l)=>n+l.steps.length,0)+" steps, "+imgs.size+" images, "+links+" relative links checked");
writeFileSync(resolve(out,"../TutorialFiles.json"),JSON.stringify([...published].sort()));
