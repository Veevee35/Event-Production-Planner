// Build with node Docs/Tutorial/build.mjs. Only explicitly referenced files are published.
import {readFileSync, writeFileSync, mkdirSync, existsSync, readdirSync} from "node:fs";
import {dirname, resolve, join, basename} from "node:path";
import {fileURLToPath} from "node:url";
import assert from "node:assert/strict";
import {chapterArt,openingViews} from "./artwork.mjs";
import {checks} from "./checks.mjs";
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
// Keep the lesson files independent of how readers browse them.
const files=["first66","basics","stage","lighting","video","production","review","operations","people","warehouse",
 "signals","engineering","finance","connected","productionlive","design62","intercom62","caller62","av62","purchasing62",
 "readiness63","intercom63","spatial63","caller63","workflow63","reliability64","intercom64","hardware64","av64",
 "company64","workspace65","comms65","studio65","broadcast65","planning65"];
const data=Object.fromEntries(files.map(key=>[key,JSON.parse(read(key+".json"))]));
const {topics,routes}=JSON.parse(read("directory.json"));
const source=Object.values(data).flat();
const byId=new Map(source.map(l=>[l.id,l]));
const lessons=[];
const webVersion=version+"-checks1";
const groups=topics.map(({name,key,ids},i)=>{
  const items=ids.map(id=>{assert(byId.has(id),"Unknown lesson "+id);return byId.get(id)});
  const section={name,key,n:i+1,items,aliases:[]};
  for(const [j,l] of section.items.entries()){
    assert(/^[a-z][a-z0-9]*$/.test(l.id)&&!lessons.some(m=>m.id===l.id));
    assert(l.steps.length>=4&&l.caption&&l.check&&l.image&&l.title&&l.intro,l.id);
    l.group=section;l.index=lessons.length;l.num=section.n+"."+(j+1);l.url=l.id+".html";lessons.push(l);
  }
  return section;
});
assert.equal(lessons.length,source.length,"List every lesson once in directory.json");
for(const items of [groups.map(g=>g.key),routes.map(r=>r[2])]){
  assert.equal(new Set(items).size,items.length);
  assert(items.every(k=>/^[a-z][a-z0-9]*$/.test(k)));
}
for(const [name,ids] of routes)assert(ids.length&&new Set(ids).size===ids.length&&ids.every(id=>byId.has(id)),name);
// Old chapter bookmarks open the topic containing their first lesson.
for(const key of files)if(!groups.some(g=>g.key===key))data[key][0].group.aliases.push(key);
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
const search=`<dialog id="search"><form method="dialog">${icon("search")}<input type="search" id="query" placeholder="Search by number, topic or command" aria-label="Find a lesson" autocomplete="off"><button aria-label="Close search">${icon("close")}</button></form><div id="hits"></div></dialog>`;
const zoom=`<dialog id="zoom"><div class="zoomhead"><span></span><button class="size" aria-label="Toggle actual size">${icon("zoom")} Actual size</button><button aria-label="Close image" data-dismiss>${icon("close")}</button></div><div class="zoomframe"><img alt=""></div></dialog>`;
const releaseBase=repo+"/releases";
const windowsMsi=releaseBase+"/download/v"+version+"/Event-Production-Planner-"+version+"-Win64.msi";
const installer=(style="")=>`<a class="${style}" data-release="${version}" data-msi="${windowsMsi}" href="${releaseBase}">${icon("download")}<span>Windows releases</span></a>`;
const checksum=`<a data-sha="${windowsMsi}.sha256" hidden>SHA-256</a>`;
const footer=`<footer><div class="wrap"><span>Event Production Planner <i> / </i> Windows guide · ${version}</span><a href="pre-show.html">Pre-show checks ${icon("right")}</a>${installer()}${checksum}<a href="${repo}/issues">Report an issue ${icon('external')}</a></div></footer>`;
function page(file,name,desc,html,active="Tutorial",id=""){
  const title=name+" · Event Production Planner";
  emit(file,`<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>${esc(title)}</title><meta name="description" content="${esc(desc)}"><meta name="theme-color" content="#0a0c12">
<link rel="icon" href="media/AppIcon.png"><meta property="og:title" content="${esc(title)}"><meta property="og:description" content="${esc(desc)}"><meta property="og:image" content="${baseURL}${media(byId.get(id)?.image||"Opening66.png")}">
<link rel="stylesheet" href="guide.css?v=${webVersion}"><script>document.documentElement.classList.add('enabled')</script>
<script defer src="catalog.js?v=${webVersion}"></script><script defer src="guide.js?v=${webVersion}"></script></head>
<body data-lesson="${id}">${header(active)}<main id="main">${html}</main>${footer}${search}${zoom}</body></html>\n`);
}
const row=(l,current)=>`<a class="row" href="${l.url}" data-id="${l.id}" ${l===current?'aria-current="step"':''}><span>${l.num}</span><b>${esc(l.title)}</b>${icon("next")}</a>`;
const progress=`<div class="progress js"><span id="counter" aria-live="polite"></span><progress aria-label="Completed lessons" value="0" max="${lessons.length}"></progress></div>`;
const framedImage=([file,alt,width,x,y],attrs)=> {
 assert(width>0&&width<=100&&x>=width/2&&x<=100-width/2&&y>0&&y<100,file);
 const frame=`--w:${10000/width}%;--x:${50-x*100/width}%;--y:-${y}%`;
 return `<img ${attrs} style="${frame}" src="${media(file)}" alt="${esc(alt)}">`;
};
assert.deepEqual(Object.keys(chapterArt).sort(),groups.map(g=>g.key).sort());
assert.equal(new Set(Object.values(chapterArt).map(a=>a[0])).size,groups.length);
const slides=openingViews.map(({art},i)=>framedImage(art,`class="heroimg" ${i?'hidden':'fetchpriority="high"'}`)).join("");
const story=`<figure class="story">
  <div class="slides js" aria-label="Stages of the opening" role="group">${openingViews.map(({title},i)=>`<button aria-pressed="${i===0}">${esc(title)}</button>`).join("")}</div>
  <div class="visual">${slides}</div>
  <figcaption aria-live="polite">${openingViews.map(({caption,lesson},i)=>{
    const l=byId.get(lesson);
    return `<div ${i?"hidden":""}>${esc(caption)} <a href="${l.url}">Lesson ${l.num} ${icon("right")}</a></div>`;
  }).join("")}</figcaption></figure>`;
const chapters=groups.map(g=>`<details id="${g.key}" class="chapter">
  <summary class="cover">${g.aliases.map(a=>`<span id="${a}"></span>`).join("")}
    <span class="chapter-art">${framedImage(chapterArt[g.key],'loading="lazy"')}</span>
    <span class="tag">Chapter ${g.n}<span>${g.items.length} lessons</span></span>
    <h3>${esc(g.name)}${icon("down")}</h3>
  </summary><div>${g.items.map(l=>row(l)).join("")}</div></details>`).join("");
const intro="Build a 500-seat conference in Advanced start, program a lighting chase and cut between two cameras for the host’s walk-on. No 3D experience needed.";
page("index.html","The complete Windows tutorial",intro,`
<section class="hero">
<div class="wrap"><div class="headline">
<div class="eyebrow"><span class="signal" aria-hidden="true"><i></i><i></i><i></i><i></i><i></i></span>Windows tutorial<span class="dot"></span>First event</div>
<h1>Build your <br>first show<span>.</span></h1>
<p>${intro}</p>
<div class="buttons"><a class="primary" href="opening66.html?path=opening">Start the opening ${icon("right")}</a><a class="download" href="#chapters">Browse lessons ${icon("down")}</a></div>
<a href="pre-show.html" class="newchecks"><span>Windows ${version}</span> Pre-show checks ${icon("right")}</a></div>
${story}</div></section>
<section class="wrap index" id="chapters">
<a class="resume" id="start" hidden><span></span>${icon("right")}</a>
<nav class="quick" aria-label="Suggested lessons and paths">
<a href="patterns66.html?path=screens"><small>Video check</small>Identify screens &amp; LED ports ${icon("right")}</a>
<a href="start.html"><small>Build from scratch</small>Plan a 120-seat conference ${icon("right")}</a>
<a href="tools.html#workflows"><small>${routes.length} guided paths</small>Follow a production task ${icon("right")}</a>
</nav>
<div class="section-title"><h2>All lessons by topic</h2><a class="directorylink" href="tools.html#menus">Browse by menu ${icon("right")}</a>${progress}</div>
<div class="chapters">${chapters}</div>
<div class="info" id="downloads"><strong>Windows ${version}</strong> &nbsp; <span data-status>Look for v${version} in the public releases. The installer and checksum appear here once both are available.</span> ${installer()}${checksum}</div>
<div class="info">Written for <strong>Windows ${version}</strong>. Select any lesson image to open it at full size. <a href="practice.html">Practice with a sample show ${icon("right")}</a></div></section>`);

function photo(image,caption,prime=false){
  return `<figure><a class="shot" href="${media(image)}" aria-label="Enlarge image. ${esc(caption)}"><img src="${media(image)}" alt="${esc(caption)}" ${prime?'fetchpriority="high"':'loading="lazy"'}><span>${icon("zoom")}</span></a><figcaption>${fmt(caption)}</figcaption></figure>`
}
const checkFor=new Map();
for(const item of checks){
  for(const [id] of item.links){
    assert(byId.has(id)&&!checkFor.has(id),"Invalid checklist lesson "+id);
    checkFor.set(id,item);
  }
}
const checkHeading="Pre-show checks for Windows "+version;
const checkIntro="Use a practice booking with external outputs disarmed. Work through these checks before you hand the show to the crew.";
page("pre-show.html",checkHeading,checkIntro,`<article class="wrap resource showchecks" data-checks="${version}">
  <div class="eyebrow">Windows ${version} / Operator guide</div>
  <h1>Pre-show checks</h1><p class="intro">${checkIntro} <a href="practice.html">Get a sample show</a></p>
  <div class="setup" id="setup"><strong>Do I need Unreal Engine or SuperStage?</strong>
  <p>The Windows installer runs on its own. Lighting, patching, camera switching and Crew work without the editor. UE 5.8 is only needed for the separate SuperStage editor workflow.</p>
  <div class="info"><span data-status>The Windows ${version} installer and checksum appear here once both are public.</span> ${installer()}${checksum}</div></div>
  <nav class="checknav" aria-label="Jump to a check">${checks.map((item,i)=>`<a href="#${item.id}"><span>0${i+1}</span>${esc(item.title)}</a>`).join("")}</nav>
  <div class="checktools js"><strong role="status" data-total></strong><button type="button" data-clear>Reset checks</button><button type="button" onclick="print()">${icon("print")} Print</button></div>
  <p class="checkscope js">These marks belong to this browser tab. Reset them before starting another show.</p>
  ${checks.map(({id,title,links,steps,caption,done},i)=>`<section id="${id}">
    <div><div class="eyebrow">Check 0${i+1}</div><h2>${esc(title)}</h2>
    ${steps.map(step=>`<p>${fmt(step)}</p>`).join("")}
    <label><input type="checkbox" value="${id}" autocomplete="off"> ${esc(done)}</label></div>
    <div>${photo(byId.get(links[0][0]).image,caption,!i)}
    <nav aria-label="${esc(title)} lessons">${links.map(([key,text])=>`<a href="${byId.get(key).url}">${esc(text)} ${icon("right")}</a>`).join("")}</nav></div>
  </section>`).join("")}
  <a class="checkback" href="#main">${icon("left")} Return to checklist</a>
</article>`);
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
 <aside><div class="side"><a href="./#chapters">${icon("left")} All topics</a>${progress}<nav aria-label="Lessons">${nav}</nav></div></aside>
 <article><div id="pathbar" hidden></div><div class="breadcrumbs"><a href="./#${l.group.key}">Chapter ${l.group.n} · ${esc(l.group.name)}</a> ${icon('next')} Lesson ${l.num}<button onclick="print()" class="js" aria-label="Print lesson">${icon("print")}</button></div>
 <h1>${esc(l.title)}</h1><p class="intro">${fmt(l.intro)}</p>
 ${notices[l.id]?`<p class="version"><strong>Tip</strong> ${notices[l.id]}</p>`:""}
 <div class="walk"><ol>${l.steps.map(s=>`<li><h2>${esc(s.title)}</h2><p>${fmt(s.body)}</p></li>`).join("")}</ol>
 <div class="ref">${photo(l.image,l.caption,true)}
  ${l.id==="opening66"?'<figure><figcaption>Walk-on rock cue · 120 BPM · 12 seconds · starts at 4 s</figcaption><audio aria-label="Preview the host entrance music" controls preload="none" style="width:100%" src="media/WalkOn67.mp3"></audio><a href="media/WalkOn67.mp3" download>Download the walk-on track (MP3)</a></figure>':""}
 ${l.gallery?.length?`<div class="gallery">${l.gallery.map(g=>photo(g.image,g.caption)).join("")}</div>`:""}
 ${["cables","scenes"].includes(l.id)?`<a class="sample" href="practice.html#${l.id}">${icon('file')} Open the practice files ${icon('right')}</a>`:""}</div></div>
 ${demos[l.id]?`<section class="demo js" id="try"><div class="eyebrow">Browser exercise · Simulation only</div>${demos[l.id]}</section>`:""}
 <div class="check"><h2>${icon("check")} Check your work</h2><p>${fmt(l.check)}</p><button class="complete js" aria-pressed="false">${icon("check")} <span>Mark complete</span></button></div>
 ${checkFor.has(l.id)?`<a class="newchecks" href="pre-show.html#${checkFor.get(l.id).id}"><span>Pre-show check</span> ${esc(checkFor.get(l.id).title)} ${icon("right")}</a>`:""}
 <nav class="end" aria-label="Continue tutorial">
 <a href="${prev?.url||"./#chapters"}">${icon("left")}<span><small>Previous${prev?" · "+prev.num:""}</small>${esc(prev?.title||"All topics")}</span></a>
 <a href="${next?.url||"practice.html"}"><span><small>Next${next?" · "+next.num:""}</small>${esc(next?.title||"Practice files")}</span>${icon("right")}</a></nav></article></div>`;
 page(l.url,l.num+" · "+l.title,l.intro,content,"Tutorial",l.id);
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
 ["First event and the 500-seat opening","opening66"],["Quick start and Advanced start","start"],["Open, save and edit a show","workspace"],["Settings, graphics and keybinds","workspace"],["3D view, navigation and Present","workspace"],["Tabs and separate windows","workspace"],["Import a venue and set boundaries","venue"],["Seating and custom furniture","seating"],["Stage decks, stairs and risers","stage"],["Truss and motors","truss"],["Drape and masking","drape"],["Front of house","foh"],["Screens and projection","screens"],["LED backdrop, pixel map + ports","backdrop"],["PA and front fills","audio"],["Event calendar","calendar"],["Show inventory","stock"]
]);
section("Operate & rehearse",[
 ["Test patterns and LED port maps","patterns66"],["Fixture library and gallery","fixtures"],["Light console, groups and aiming","aim"],["House lights","house"],["Light show and scene stacks","scenes"],["Programming, blind edit and effects","programming"],["DMX patch and Art-Net","exchange"],["Laser preview","lasers"],["Camera control and recording","cameras"],["Video switcher and external sources","switcher"],["Multiview","switcher"],["Camera operators","operators"],["Timeline, MIDI, holds and playback","timeline"],["Blocking and props","blocking"],["Rehearsal and sync reports","rehearse"],["Present and save images","review"]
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
section("Shared planning",[["Shared 3D layouts","sharedlayout"],["Engineering tools","studies"],["Server monitoring and recovery","continuity"]]);
section("Shared services & accounts",[["Crew and Join crew server","crew69"],["Rehearsal mode and camera feeds","monitor69"],["Production server setup","server"],["Full-duplex crew channels, assignments and text","intercom"],["Headset, priority and detached beltpack","beltpack"],["Whisper mode and direct messages","whisper"],["Roles and access keys","accesskeys"],["Field reports and offline queue","fieldreports"],["Client approval portal","clientreview"],["Server backup and recovery","serverbackup"],["Vendor bills and reconciliation","bills"]]);
// Include specialist tools that have no separate top-level menu entry.
for(const g of groups){
 const extra=g.items.filter(l=>!l.tools).map(l=>[l.title,l.id]);
 if(extra.length)section(g.name,extra);
}
const lessonLink=(id,title,path)=>{
 const l=byId.get(id);
 return `<a href="${l.url}${path?"?path="+path:""}"><span>${l.num}</span>${esc(title||l.title)}${icon("next")}</a>`;
};
const menuCards=(name,links,key="")=>`<details ${key?'id="path-'+key+'"':""}><summary><b>${esc(name)}</b><small>${links.length}</small>${icon("down")}</summary>${links.join("")}</details>`;
page("tools.html","All tools and workflows","Find a control by menu or follow a production task from design through payment.",
 `<article class="wrap resource toolbox"><div class="eyebrow">Windows ${version} / Tool directory</div><h1>All tools</h1>
 <p class="intro">Choose a <a href="#workflows">guided path</a> to work through a task or <a href="#menus">browse by menu</a> to find an individual tool.</p>
 <div class="toolsearch js"><label for="filtertools">Filter the directory</label><input type="search" id="filtertools" placeholder="Try 1.2, LED or camera"><span role="status" id="toolcount"></span></div>
 <div id="workflows"><h2>Guided paths</h2><div class="toolgrid">${routes.map(([name,ids,key])=>menuCards(name,ids.map(id=>lessonLink(id,null,key)),key)).join("")}</div></div>
 <div id="menus"><h2>Browse by menu</h2><div class="toolgrid" id="toolmenu">${directory.map(d=>menuCards(d.name,d.items.map(([title,id])=>lessonLink(id,title)))).join("")}</div></div></article>`,"All tools");
console.log(plannerItems.length+" planner tabs, "+deskCount+" Operations tabs, "+routes.length+" walkthrough paths");
const entries=lessons.map(l=>({id:l.id,num:l.num,url:l.url,title:l.title,group:l.group.name,words:[...(l.tools||[]),l.intro,...l.steps.map(s=>s.title+" "+s.body),l.check].join(" ").replace(/[*\x60]/g,"")}));
emit("catalog.js","const lessons="+JSON.stringify(entries)+";\nconst lessonPaths="+JSON.stringify(routes)+";\n");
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
emit("media/WalkOn67.mp3",readFileSync(resolve(src,"WalkOn67.mp3")));
emit("media/WalkOn66.mp3",readFileSync(resolve(src,"WalkOn66.mp3")));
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
