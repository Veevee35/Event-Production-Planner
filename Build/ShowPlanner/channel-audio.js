// Same voice codec for the audio thread and older embedded browsers. On the
// wire each packet is exactly 20 ms of signed mono PCM, 16 kHz, little endian.
(() => {
'use strict';
class RadioAudio {
  constructor(rate,send){
    this.step=rate/16000;
    this.send=send;
    this.resetCapture(null);
    this.clear();
  }
  resetCapture(token){
    this.token=token;
    this.write=this.phase=this.sum=0;
    this.pcm=new DataView(new ArrayBuffer(640));
  }
  clear(){
    this.queue=[];
    this.offset=0;
    this.playing=false;
  }
  receive(data){
    if(data instanceof ArrayBuffer){
      if(data.byteLength!==640)return;
      // Prime a small jitter buffer and shed late frames instead of playing
      // old cues after a network stall or a suspended audio device.
      if(this.queue.length>=10)this.clear();
      this.queue.push(new DataView(data));
    }else if(data.clear)this.clear();
    else this.resetCapture(data.token);
  }
  process(src,dest){
    if(this.token&&src){
      for(let i=0;i<src.length;i++){
        const room=Math.min(1,this.step-this.phase);
        this.sum+=src[i]*room;
        this.phase+=room;
        if(this.phase>=this.step){
          const sample=Math.round(this.sum*32768/this.step);
          this.pcm.setInt16(this.write,Math.max(-32768,Math.min(32767,sample)),true);
          this.write+=2;
          if(this.write===640){
            this.send(this.pcm.buffer,this.token);
            this.pcm=new DataView(new ArrayBuffer(640));
            this.write=0;
          }
          this.phase=1-room;
          this.sum=src[i]*this.phase;
        }
      }
    }
    dest.fill(0);
    if(!this.playing&&this.queue.length<2)return;
    this.playing=true;
    for(let i=0;i<dest.length;i++){
      const head=this.queue[0];
      if(!head){this.playing=false;break}
      const j=Math.floor(this.offset),a=head.getInt16(2*j,true);
      const b=j<319?head.getInt16(2*j+2,true):this.queue[1]?.getInt16(0,true)??a;
      dest[i]=(a+(b-a)*(this.offset-j))/32768;
      this.offset+=1/this.step;
      if(this.offset>=320){this.offset-=320;this.queue.shift()}
    }
  }
}
if(typeof registerProcessor==='function'){
  registerProcessor('planner-voice',class extends AudioWorkletProcessor {
    constructor(){
      super();
      this.io=new RadioAudio(sampleRate,(pcm,token)=>this.port.postMessage({pcm,token},[pcm]));
      this.port.onmessage=e=>this.io.receive(e.data);
    }
    process(inputs,outputs){
      this.io.process(inputs[0]?.[0],outputs[0][0]);
      return true;
    }
  });
}else globalThis.TSAVRadioAudio=RadioAudio;
})();
