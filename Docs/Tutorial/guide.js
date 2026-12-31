"use strict";
const $=(s,p=document)=>p.querySelector(s), all=(s,p=document)=>[...p.querySelectorAll(s)];
// Until GitHub confirms both assets for this exact guide version, every page
// links to the public release list. Never substitute a different installer.
async function publicDownloads(){
  const links=all("a[data-release]");
  if(!links.length)return;
  const version=links[0].dataset.release;
  if(!/^\d+\.\d+\.\d+$/.test(version))return;
  const tag="v"+version, key="planner-release-pair-"+tag;
  let verified;
  try{verified=Number(sessionStorage.getItem(key))}catch{}
  if(!(verified>0&&verified<=Date.now()&&Date.now()-verified<60000)){
    const response=await fetch("https://api.github.com/repos/Veevee35/Event-Production-Planner/releases/tags/"+tag,
      {credentials:"omit",cache:"no-store"});
    if(!response.ok)return;
    const data=await response.json();
    if(data.tag_name!==tag||data.draft||data.prerelease||!Array.isArray(data.assets))return;
    const msi="Event-Production-Planner-"+version+"-Win64.msi";
    if(![msi,msi+".sha256"].every(name=>data.assets.some(a=>a.name===name&&a.state==="uploaded"&&a.size>0)))return;
    try{sessionStorage.setItem(key,String(Date.now()))}catch{}
  }
  for(const a of links){
    a.href=a.dataset.msi;
    $("span",a).textContent="Windows "+version+" MSI";
  }
  for(const a of all("a[data-sha]")){
    a.href=a.dataset.sha;
    a.hidden=false;
  }
  const status=$("[data-status]");
  if(status)status.textContent="Compare the MSI with its SHA-256 checksum before installing.";
}
publicDownloads().catch(()=>{});
const checklist=$("[data-checks]");
if(checklist){
  const boxes=all("input[type=checkbox]",checklist), clear=$("[data-clear]",checklist);
  const key="planner-show-checks-"+checklist.dataset.checks;
  function updateChecks(){
    const checked=boxes.filter(box=>box.checked).map(box=>box.value);
    $("[data-total]",checklist).textContent=checked.length+" of "+boxes.length+" checked";
    clear.disabled=!checked.length;
    try{sessionStorage.setItem(key,JSON.stringify(checked))}catch{}
  }
  function readChecks(){
    try{
      const saved=JSON.parse(sessionStorage.getItem(key));
      if(Array.isArray(saved))for(const box of boxes)box.checked=saved.includes(box.value);
    }catch{}
    updateChecks();
  }
  for(const box of boxes)box.addEventListener("change",updateChecks);
  clear.addEventListener("click",()=>{
    for(const box of boxes)box.checked=false;
    updateChecks();
  });
  readChecks();
  addEventListener("pageshow",event=>{if(event.persisted)readChecks()});
}
const id=document.body.dataset.lesson;
const byId=new Map(lessons.map(l=>[l.id,l]));
const sectionNumber=t=>/^\d+\.\d+$/.test(t);
const lessonLabel=l=>l.num+" · "+l.title;
const routeFor=(slug,lesson)=>lessonPaths.find(([,ids,key])=>key===slug&&ids.includes(lesson));
const route=routeFor(new URLSearchParams(location.search).get("path"),id);
const pathUrl=(id,key)=>byId.get(id).url+"?path="+key;
function openBookmark(){
 const target=document.getElementById(location.hash.slice(1))?.closest("details");
 if(target){target.open=true;target.scrollIntoView({block:"start"})}
}
openBookmark();
addEventListener("hashchange",openBookmark);
if(route){
 const [name,ids,key]=route,position=ids.indexOf(id);
 const banner=$("#pathbar"),outline=document.createElement("details"),title=document.createElement("summary");
 title.textContent=name+" · "+(position+1)+"\u00a0of\u00a0"+ids.length;
 outline.append(title);
 for(const item of ids){
  const a=document.createElement("a");
  a.href=pathUrl(item,key);a.textContent=lessonLabel(byId.get(item));
  if(item===id)a.setAttribute("aria-current","step");
  outline.append(a);
 }
 const index=document.createElement("a");
 index.href="tools.html#path-"+key;index.textContent="All guided paths";
 banner.append(outline,index);banner.hidden=false;
 all(".end a").forEach((link,i)=>{
  const item=ids[position+(i?1:-1)],span=$("span",link),small=$("small",link);
  link.href=item?pathUrl(item,key):index.href;
  small.textContent=item?(i?"Next in path":"Previous in path"):(i?"End of path":"Back to");
  span.replaceChildren(small,item?lessonLabel(byId.get(item)):"Guided paths");
 });
}
const storageKey="event-planner-tutorial.v1";
let progress={done:[],last:null};
const known=s=>lessons.some(l=>l.id===s);
function read(){
  try{
    const value=JSON.parse(localStorage.getItem(storageKey));
    if(value&&Array.isArray(value.done))progress={last:value.last,path:value.path,done:[...new Set(value.done.filter(known))]};
  }catch{}
}
function save(){try{localStorage.setItem(storageKey,JSON.stringify(progress))}catch{}}
function refresh(){
  const done=progress.done;
  if($("#counter")){
    $("#counter").textContent=`${done.length} of ${lessons.length} complete`;
    $("progress").value=done.length;
  }
  all(".row").forEach(a=>{
    const marked=done.includes(a.dataset.id);
    a.classList.toggle("done",marked);
    if(marked)a.setAttribute("aria-label",lessonLabel(byId.get(a.dataset.id))+", complete");
    else a.removeAttribute("aria-label");
  });
  const button=$(".complete");
  if(button){
    button.setAttribute("aria-pressed",done.includes(id));
    $("span",button).textContent=done.includes(id)?"Completed · Undo":"Mark complete";
  }
  const start=$("#start");
  if(start){
    const path=routeFor(progress.path,progress.last);
    const ids=path?.[1]||lessons.map(l=>l.id);
    const last=ids.indexOf(progress.last),ordered=[...ids.slice(last),...ids.slice(0,last)];
    const next=ordered.find(item=>!done.includes(item));
    start.hidden=last<0;
    if(next){
      start.href=path?pathUrl(next,path[2]):byId.get(next).url;
      $("span",start).textContent="Continue · "+lessonLabel(byId.get(next));
    }else{
      start.href=path?"tools.html#workflows":"practice.html";
      $("span",start).textContent=path?"Path complete · Choose another":"Try the practice files";
    }
  }
}
function remember(){
 progress.last=id;progress.path=route?.[2]||null;
}
read();
if(id){remember();save()}
refresh();
addEventListener("pageshow",e=>{if(e.persisted){read();refresh()}});
addEventListener("storage",e=>{if(e.key===storageKey){read();refresh()}});
$(".complete")?.addEventListener("click",()=>{
  read();remember();
  if(progress.done.includes(id))progress.done=progress.done.filter(s=>s!==id);else progress.done.push(id);
  save();refresh();
});
$("#mobile").onclick=e=>{
  const open=$("#topnav").classList.toggle("open");
  e.currentTarget.setAttribute("aria-expanded",open);
};
all(".slides button").forEach((b,i)=>b.addEventListener("click",()=>{
  all(".slides button").forEach((el,j)=>el.setAttribute("aria-pressed",i===j));
  all(".heroimg").forEach((el,j)=>{el.hidden=i!==j});
  all(".story figcaption>div").forEach((el,j)=>{el.hidden=i!==j});
}));
const search=$("#search"), query=$("#query"), hits=$("#hits");
function results(){
  const terms=query.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
  const found=lessons.map(l=>{
    const title=l.title.toLowerCase(),group=l.group.toLowerCase(),body=l.words.toLowerCase();
    const points=terms.map(t=>sectionNumber(t)?(l.num===t?50:0):title.includes(t)?10:group.includes(t)?4:body.includes(t)?1:0);
    return {l,score:points.includes(0)?-1:points.reduce((a,b)=>a+b,0)};
  }).filter(r=>r.score>=0).sort((a,b)=>b.score-a.score);
  hits.replaceChildren();
  const guideVersion=$("a[data-release]").dataset.release;
  const keywords=["windows",guideVersion,"v"+guideVersion,"pre-show","checks","checklist","update","superstage","unreal","engine"];
  const showChecks=terms.length&&terms.every(term=>keywords.includes(term));
  const summary=document.createElement("p");summary.role="status";
  summary.textContent=showChecks?`${found.length+1} result${found.length?"s":""}`:found.length?`${found.length} lesson${found.length===1?"":"s"}`:"No matches. Try a tool name like DMX or a task like seating.";
  hits.append(summary);
  if(showChecks){
    const a=document.createElement("a"), b=document.createElement("b"), small=document.createElement("small");
    a.href="pre-show.html";
    b.textContent="Pre-show checks for Windows "+guideVersion;
    small.textContent="Operator guide";
    a.append(b,small);hits.append(a);
  }
  for(const {l} of found){
    const a=document.createElement("a"), b=document.createElement("b"), small=document.createElement("small");
    a.href=l.url;b.textContent=lessonLabel(l);small.textContent=l.group;a.append(b,small);
    hits.append(a);
  }
  hits.scrollTop=0;
}
function openSearch(){
  query.value="";results();search.showModal();query.focus();
}
$("[data-search]").onclick=openSearch;query.oninput=results;
document.addEventListener("keydown",e=>{
  if(e.key==="Escape"){$("#topnav").classList.remove("open");$("#mobile").setAttribute("aria-expanded",false)}
  if(e.key==="/"&&!e.ctrlKey&&!e.metaKey&&!e.altKey&&!e.target.matches("input,textarea")&&!$("dialog[open]")){
    e.preventDefault();openSearch();
  }
});
search.addEventListener("keydown",e=>{
  if(e.key==="Enter"&&e.target===query){e.preventDefault();$("a",hits)?.click()}
  if(e.target.closest("#hits")||e.target===query){
    const links=[query,...all("#hits a")],i=links.indexOf(e.target);
    if(e.key==="ArrowDown"||e.key==="ArrowUp"){
      e.preventDefault();links[(i+links.length+(e.key==="ArrowDown"?1:-1))%links.length].focus();
    }
  }
});
const zoom=$("#zoom"), frame=$(".zoomframe"), full=$("img",frame);
function scale(on){
  frame.classList.toggle("actual",on);
  $(".size",zoom).textContent=on?"Fit image":"Actual size";
  frame.scrollTop=frame.scrollLeft=0;
}
for(const a of all(".shot"))a.onclick=e=>{
  if(e.metaKey||e.ctrlKey||e.shiftKey||e.altKey)return;
  e.preventDefault();full.src=a.href;full.alt=$("img",a).alt;
  $(".zoomhead span").textContent=full.alt;scale(false);zoom.showModal();
};
$(".size",zoom).onclick=full.onclick=()=>scale(!frame.classList.contains("actual"));
$("[data-dismiss]").onclick=()=>zoom.close();
for(const dlg of [zoom,search])dlg.addEventListener("click",e=>{
  if(e.target===dlg)dlg.close();
});
if(id==="house"){
  const buttons=all("[data-zone]"), master=$("#master"), value=$("#level");
  let current=buttons[0];
  function update(){
    current.dataset.zone=value.value;
    for(const b of buttons){
      const v=b.dataset.zone*master.value/100;
      $("b",b).textContent=Number(v.toFixed(1))+"%";
      b.style.setProperty("--power",v/100);b.setAttribute("aria-pressed",b===current);
    }
    for(const ctrl of [master,value])ctrl.nextElementSibling.value=ctrl.value+"%";
  }
  buttons.forEach(b=>b.onclick=()=>{
    current=b;value.value=b.dataset.zone;
    $("label[for=level]").textContent=b.firstChild.textContent.trim();update();
  });
  master.oninput=value.oninput=update;update();
}
if(id==="switcher"){
  const names=["CAM 1","CAM 2"];
  let pgm=0,pvw=1;
  function update(){
    all(".feed").forEach((el,i)=>{
      const source=i?pgm:pvw;
      el.classList.toggle("detail",!!source);
      $("span",el.parentElement).textContent=names[source];
    });
    all("[data-source]").forEach((btn,i)=>btn.setAttribute("aria-pressed",i===pvw));
    $(".cut").disabled=pgm===pvw;
    $(".demo [role=status]").textContent=pgm===pvw?"Select the other camera for Preview to enable CUT.":names[pgm]+" is on Program. CUT will take "+names[pvw]+" live.";
  }
  all("[data-source]").forEach((btn,i)=>btn.onclick=()=>{pvw=i;update()});
  $(".cut").onclick=()=>{[pgm,pvw]=[pvw,pgm];update()};update();
}
if(id==="backdrop"){
  const fields=all(".numbers input"),panel=$("#matrix"),result=$(".demo output");
  function update(){
    panel.hidden=!fields.every(f=>f.value&&f.validity.valid);
    if(panel.hidden){result.value="Use 1 to 100 rows or columns and 1 to 10,000 for cabinet dimensions and pixels. Enter whole numbers.";return}
    const [x,y,w,h,a,b]=fields.map(f=>Number(f.value));
    const ratio=x*w/(y*h);
    panel.style.aspectRatio=ratio;
    panel.style.width=`min(100%, ${ratio*180}px)`;
    panel.style.backgroundSize=`${100/x}% ${100/y}%`;
    result.value=`${x*y} cabinets  ·  ${x*w/1000} × ${y*h/1000} m  ·  ${x*a} × ${y*b} px`;
  }
  fields.forEach(f=>{f.oninput=update;f.required=true;f.title="1 to "+f.max});update();
}

const filterTools=$("#filtertools");
if(filterTools)filterTools.addEventListener("input",()=>{
  const terms=filterTools.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
  let count=0;
  for(const panel of all("#workflows, #menus")){
    let total=0;
    for(const section of all("details",panel)){
      const group=$("summary b",section).textContent.toLowerCase();
      let visible=0;
      for(const row of all("a",section)){
        const lesson=byId.get(row.getAttribute("href").split(".")[0]);
        const value=[group,row.textContent,lesson?.title].join(" ").toLowerCase();
        row.hidden=!terms.every(w=>sectionNumber(w)?lesson?.num===w:value.includes(w));
        if(!row.hidden)visible++;
      }
      if(terms.length){
        if(!section.hasAttribute("data-before"))section.dataset.before=section.open;
        section.open=visible>0;
      }else if(section.hasAttribute("data-before")){
        section.open=section.dataset.before==="true";
        delete section.dataset.before;
      }
      $("summary small",section).textContent=visible;
      section.hidden=!visible;
      total+=visible;
    }
    panel.hidden=!total;
    count+=total;
  }
  $("#toolcount").textContent=terms.length?(count?count+" matching "+(count===1?"link":"links"):"No matches. Try a shorter name."):"";
});
