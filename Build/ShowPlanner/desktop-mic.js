// Only loaded inside Show Operations. Native mic is a fallback for embedded CEF.
// A unique request ID and press counter prevent an old buffer crossing a release,
// channel switch or sign-out. No audio is written to disk.
(() => {
'use strict';
let call,active;
let pending=Promise.resolve();
function request(payload){
  const op=pending.then(()=>call('microphone',payload));
  pending=op.catch(()=>{});
  return op;
}
window.TSAVNativeMic={
  init(fn){call=fn},
  async devices(){return (await request({action:'devices'})).devices||[]},
  beltpack(action,pair){return call('desk/beltpack',{action,pair})},
  async open(send,failed,device){
    if(!call||active)throw Error('Microphone busy.');
    const {id}=await request({action:'open',...(device?{index:device.index,label:device.label}:{})});
    if(!id)throw Error('Microphone unavailable.');
    let seq=0;
    const entry=active={id,send,press:0};
    const refresh=()=>{
      if(entry!==active)return;
      request({action:'state',id,press:entry.press}).catch(()=>{
        if(entry===active){stop();failed()}
      });
    };
    const timer=setInterval(refresh,1500);
    function stop(){
      if(active!==entry)return;
      active=null;entry.press=0;
      clearInterval(timer);
      void request({action:'close',id}).catch(()=>{});
    }
    return {
      native:true,
      set enabled(on){
        if(entry!==active||!!entry.press===!!on)return;
        entry.press=on?++seq:0;
        refresh();
      },
      get enabled(){return !!entry.press},
      stop
    };
  },
  receive(id,press,frames){
    if(!press||active?.id!==id||active.press!==press)return;
    for(const frame of frames)active.send(Uint8Array.from(atob(frame),c=>c.charCodeAt(0)).buffer);
  }
};
})();
