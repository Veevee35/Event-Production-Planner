"use strict";
const $=(s,p=document)=>p.querySelector(s), all=(s,p=document)=>[...p.querySelectorAll(s)];
// A draft has no public URL. Keep /latest as the no-script or offline fallback.
// Link to a version only once its installer and checksum are both published.
async function publicDownloads(){
  const links=all("a[data-release]");
  if(!links.length)return;
  const {release}=links[0].dataset;
  const remote="Veevee35/Event-Production-Planner";
  const base="https://github.com/"+remote+"/releases";
  const box=$("[data-downloads]");
  const key="planner-release-"+release;
  let entry;
  try{
    const previous=JSON.parse(sessionStorage.getItem(key));
    if(previous && Date.now()-previous.checked<60000)entry=previous;
  }catch{}
  if(!entry){
    const response=await fetch("https://api.github.com/repos/"+remote+"/releases/latest",{credentials:"omit"});
    if(!response.ok)return;
    const data=await response.json();
    if(data.draft || data.prerelease || !/^v\d+\.\d+\.\d+$/.test(data.tag_name))return;
    entry={version:data.tag_name.slice(1),assets:data.assets.filter(a=>a.state==="uploaded"&&a.size>0).map(a=>a.name),checked:Date.now()};
    try{sessionStorage.setItem(key,JSON.stringify(entry))}catch{}
  }
  const version=entry.version;
  if(!/^\d+\.\d+\.\d+$/.test(version))return;
  const msi="Event-Production-Planner-"+version+"-Win64.msi";
  if(![msi,msi+".sha256"].every(f=>entry.assets.includes(f)))return;
  const current=version.localeCompare(release,"en",{numeric:true})>=0;
  if(current)for(const a of links)a.href=base+"/tag/v"+version;
  if(!box)return;
  box.hidden=false;
  box.textContent=current?"Windows "+version+"   ·   ":"Windows "+version+" is available. Features marked "+release+" will be available when that release is published. ";
  for(const [label,file] of [["Download MSI",msi],["SHA-256",msi+".sha256"]]){
    const a=document.createElement("a");
    a.textContent=label;
    a.href=base+"/download/v"+version+"/"+file;
    box.append(a," ");
  }
}
publicDownloads().catch(()=>{});
const id=document.body.dataset.lesson;
const storageKey="event-planner-tutorial.v1";
let progress={done:[],last:null};
const known=s=>lessons.some(l=>l.id===s);
function read(){
  try{
    const value=JSON.parse(localStorage.getItem(storageKey));
    if(value&&Array.isArray(value.done))progress={last:value.last,done:[...new Set(value.done.filter(known))]};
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
    if(marked)a.setAttribute("aria-label",a.querySelector("b").textContent+", complete");
    else a.removeAttribute("aria-label");
  });
  const button=$(".complete");
  if(button){
    button.setAttribute("aria-pressed",done.includes(id));
    $("span",button).textContent=done.includes(id)?"Completed · Undo":"Mark complete";
  }
  const start=$("#start");
  if(start){
    const next=lessons.find(l=>l.id===progress.last&&!done.includes(l.id))||lessons.find(l=>!done.includes(l.id));
    start.href=(next||lessons[0]).url;
    $("span",start).textContent=!next?"Review tutorial":(done.length||known(progress.last))?"Resume tutorial":"Start tutorial";
  }
}
read();
if(id){progress.last=id;save()}
refresh();
addEventListener("pageshow",e=>{if(e.persisted){read();refresh()}});
addEventListener("storage",e=>{if(e.key===storageKey){read();refresh()}});
$(".complete")?.addEventListener("click",()=>{
  read();progress.last=id;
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
  $("#viewName").textContent=b.getAttribute("aria-label");
}));
const search=$("#search"), query=$("#query"), hits=$("#hits");
function results(){
  const terms=query.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
  const found=lessons.map(l=>{
    const title=l.title.toLowerCase(),group=l.group.toLowerCase(),body=l.words.toLowerCase();
    const points=terms.map(t=>title.includes(t)?10:group.includes(t)?4:body.includes(t)?1:0);
    return {l,score:points.includes(0)?-1:points.reduce((a,b)=>a+b,0)};
  }).filter(r=>r.score>=0).sort((a,b)=>b.score-a.score);
  hits.replaceChildren();
  const summary=document.createElement("p");summary.role="status";
  summary.textContent=found.length?`${found.length} lesson${found.length===1?"":"s"}`:"No matches. Try a tool name like DMX or a task like seating.";
  hits.append(summary);
  for(const {l} of found){
    const a=document.createElement("a"), b=document.createElement("b"), small=document.createElement("small");
    a.href=l.url;b.textContent=l.title;small.textContent=l.group;a.append(b,small);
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
