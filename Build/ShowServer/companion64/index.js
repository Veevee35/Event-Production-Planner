'use strict';
const {InstanceBase,InstanceStatus,runEntrypoint,combineRgb}=require('@companion-module/base');
const keys={standby:'Standby next',go:'GO',hold:'Hold',cancel:'Cancel',activity:'Crew activity',mute:'Mute microphone'};
const variables={cue:'Current cue',phase:'Call status',program:'Program',preview:'Preview',code:'Timecode',last:'Last action'};
const flags={armed:'Remote keys enabled',mic:'Microphone live',paired:'Matching playback files',simulation:'Simulated switcher'};
const navy=combineRgb(16,35,53),green=combineRgb(20,112,89),orange=combineRgb(154,70,32),white=combineRgb(250,253,255);
class Planner extends InstanceBase{
 getConfigFields(){
  return [{type:'number',id:'port',label:'Local bridge port',width:4,default:16301,min:1,max:65535,required:true},
   {type:'secret-text',id:'token',label:'Bridge pairing token',width:8,required:true}];
 }
 async init(config,first,secrets){
  this.setVariableDefinitions(Object.entries(variables).map(([variableId,name])=>({variableId,name})));
  const actions={},feedbacks={},presets={};
  for(const [id,name] of Object.entries(keys)){
   actions[id]={name,options:[],callback:async()=>{
    try{
     if(!this.data?.armed)throw Error('Enable remote keys on the caller first.');
     await this.call('/press/'+id,'POST');
    }catch(e){this.log('warn',e.message)}
   }};
   const fb=['standby','go','hold','cancel'].includes(id)?id:id==='mute'?'mic':'armed';
   presets[id]={type:'button',category:'Show caller',name,style:{text:name,size:'auto',color:white,bgcolor:navy},
    steps:[{down:[{actionId:id,options:{}}],up:[]}],feedbacks:[{feedbackId:fb,options:{},style:{bgcolor:['hold','mic'].includes(fb)?orange:green}}]};
  }
  for(const [key,label] of Object.entries({...flags,standby:'Standing by',go:'GO active',hold:'Held',cancel:'Cancelled'})){
   feedbacks[key]={type:'boolean',name:label,options:[],defaultStyle:{bgcolor:key==='mic'?orange:green,color:white},
    callback:()=>Object.hasOwn(flags,key)?!!this.data?.[key]:this.data?.phase?.toLowerCase()===key};
  }
  this.setActionDefinitions(actions);this.setFeedbackDefinitions(feedbacks);this.setPresetDefinitions(presets);
  await this.configUpdated(config,secrets);
 }
 async call(path,method='GET'){
  const r=await fetch('http://127.0.0.1:'+this.port+path,{method,headers:{Authorization:'Bearer '+this.pairing},
   redirect:'error',signal:AbortSignal.timeout(1600)});
  if(!r.ok)throw Error(r.status===403?'Pair the bridge again.':r.status===409?'Review current cue and remote access.':'Bridge unavailable.');
  return r.json();
 }
 clearState(){
  this.data=null;this.checkFeedbacks();
  this.setVariableValues(Object.fromEntries(Object.keys(variables).map(id=>[id,''])));
 }
 async configUpdated(config,secrets){
  await this.destroy();
  this.clearState();
  this.port=Number(config.port);this.pairing=secrets?.token?.trim()||'';
  if(!Number.isInteger(this.port)||this.port<1||this.port>65535||!/^[0-9a-f]{40}$/.test(this.pairing)){
   this.updateStatus(InstanceStatus.BadConfig,'Set the bridge port and pairing token.');return;
  }
  this.updateStatus(InstanceStatus.Connecting);
  const generation=this.generation;
  const poll=async()=>{
   try{
    const data=await this.call('/status');
    if(generation!==this.generation)return;
    this.data=data;
    this.setVariableValues(Object.fromEntries(Object.keys(variables).map(id=>[id,data[id]||''])));
    this.checkFeedbacks();this.updateStatus(InstanceStatus.Ok);
   }catch(e){
    if(generation!==this.generation)return;
    this.clearState();this.updateStatus(InstanceStatus.ConnectionFailure,e.message);
   }
   if(generation===this.generation)this.timer=setTimeout(poll,500);
  };
  void poll();
 }
 async destroy(){
  clearTimeout(this.timer);this.generation=(this.generation||0)+1;this.data=null;this.pairing='';
 }
}
runEntrypoint(Planner,[]);
