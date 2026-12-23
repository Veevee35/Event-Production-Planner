// Run after build.mjs. Exercise generated links without querying a draft release.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import {runInNewContext} from "node:vm";

const read=path=>readFileSync(new URL("../../"+path,import.meta.url),"utf8");
const files=JSON.parse(read("Saved/TutorialFiles.json")).filter(f=>f.endsWith(".html"));
const version=read("Build/Installer/version.txt").trim(), tag="v"+version;
const repo="Veevee35/Event-Production-Planner";
const base="https://github.com/"+repo+"/releases";
const name="Event-Production-Planner-"+version+"-Win64.msi";
const msi=base+"/download/"+tag+"/"+name;
const asset=name=>({name,state:"uploaded",size:123});
const pair={tag_name:tag,assets:[asset(name),asset(name+".sha256")],draft:false,prerelease:false};
const script=read("Saved/TutorialSite/guide.js");
const resolver=script.slice(0,script.indexOf("publicDownloads().catch"))+"publicDownloads()";

async function test(page,response,ready){
  const html=read("Saved/TutorialSite/"+page);
  assert(!html.includes("/releases/latest"),page);
  const buttons=[...html.matchAll(/data-release="([^"]+)" data-msi="([^"]+)" href="([^"]+)"/g)]
    .map(([,release,msi,href])=>({dataset:{release,msi},href,querySelector:()=>({})}));
  const checks=[...html.matchAll(/data-sha="([^"]+)" hidden/g)]
    .map(([,sha])=>({dataset:{sha},hidden:true}));
  assert(buttons.length&&checks.length,page);
  const document={
    querySelector:()=>null,
    querySelectorAll:selector=>selector==="a[data-release]"?buttons:checks
  };
  const fetch=async url=>{
    assert.equal(url,"https://api.github.com/repos/"+repo+"/releases/tags/"+tag);
    return {ok:!!response,json:async()=>response};
  };
  await runInNewContext(resolver,{document,fetch});
  for(const link of buttons){
    assert.equal(link.dataset.msi,msi,page);
    assert.equal(link.href,ready?msi:base,page);
  }
  for(const link of checks){
    assert.equal(link.dataset.sha,msi+".sha256",page);
    assert.equal(link.href,ready?msi+".sha256":undefined,page);
    assert.equal(link.hidden,!ready,page);
  }
}

assert(files.includes("index.html"));
for(const page of files){
  await test(page,pair,true);
  await test(page,{...pair,draft:true},false);
}
for(const response of [
  null, {...pair,tag_name:"v0.0.1"}, {...pair,prerelease:true}, {...pair,assets:[asset(name)]},
  {...pair,assets:[asset(name),{...asset(name+".sha256"),size:0}]},
  {...pair,assets:[{...asset(name),state:"new"},asset(name+".sha256")]}
])await test("index.html",response,false);
console.log(tag+" download and checksum verified on "+files.length+" pages. Draft, missing, incomplete and mismatched releases held back.");
