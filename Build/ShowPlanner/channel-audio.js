// The AudioWorklet and the embedded browser fallback use the same mixer.
// A mic packet is 20 ms of signed mono PCM at 16 kHz. The relay prefixes
// received packets with the sender's 32-bit little-endian stream number.
(() => {
'use strict';
const RATE=16000,SAMPLES=320,FRAME_BYTES=2*SAMPLES,STREAMS=96;
class RadioAudio {
  constructor(rate,send){
    this.rate=rate;
    this.release=1-Math.exp(-1/(rate*.12));
    this.send=send;
    this.streams=new Map();
    this.resetCapture(null);
    this.clear();
  }
  resetCapture(token){
    this.token=token;
    this.write=this.phase=this.sum=0;
    this.pcm=new DataView(new ArrayBuffer(FRAME_BYTES));
  }
  clear(){
    this.streams.clear();
    this.gain=1;
  }
  receive(data){
    if(data instanceof ArrayBuffer){
      if(data.byteLength!==4+FRAME_BYTES)return;
      const id=new DataView(data).getUint32(0,true);
      let stream=this.streams.get(id);
      // Each talker has an independent playhead. A late packet or a burst of
      // backlogged audio from one mic must not stall the other crew members.
      if(!stream||stream.queue.length>=10){
        if(!stream&&this.streams.size>=STREAMS)return;
        stream={queue:[],position:0,wait:0,playing:false};
        this.streams.set(id,stream);
      }
      stream.queue.push(new DataView(data,4));
    }else if(data.clear)this.clear();
    else if(data.drop){for(const id of data.drop)this.streams.delete(id)}
    else if(data.token!==undefined)this.resetCapture(data.token);
  }
  capture(src){
    // Accumulate integer fractions of an input sample so 44.1 kHz and 48 kHz
    // devices both produce exactly 50 packets per second without clock drift.
    for(let i=0;i<src.length;i++){
      let left=RATE;
      while(left){
        const used=Math.min(left,this.rate-this.phase);
        this.sum+=src[i]*used;
        this.phase+=used;
        left-=used;
        if(this.phase===this.rate){
          const sample=Math.round(this.sum*32768/this.rate);
          this.pcm.setInt16(this.write,Math.max(-32768,Math.min(32767,sample)),true);
          this.write+=2;
          if(this.write===FRAME_BYTES){
            this.send(this.pcm.buffer,this.token);
            this.pcm=new DataView(new ArrayBuffer(FRAME_BYTES));
            this.write=0;
          }
          this.phase=this.sum=0;
        }
      }
    }
  }
  process(src,dest){
    if(this.token&&src)this.capture(src);
    dest.fill(0);
    for(const [id,stream] of this.streams){
      const queue=stream.queue;
      // Start at two packets, or play a single short transmission after
      // 40 ms. Never hold a lone packet until the next transmission.
      if(!stream.playing&&queue.length<2&&stream.wait<this.rate*.04){
        stream.wait+=dest.length;
        continue;
      }
      stream.playing=true;
      let pos=stream.position;
      for(let i=0;i<dest.length&&queue.length;i++){
        const head=queue[0],j=Math.floor(pos/this.rate);
        const a=head.getInt16(2*j,true);
        const b=j<SAMPLES-1?head.getInt16(2*j+2,true):queue[1]?.getInt16(0,true)??a;
        dest[i]+=(a+(b-a)*(pos-j*this.rate)/this.rate)/32768;
        pos+=RATE;
        if(pos>=SAMPLES*this.rate){pos-=SAMPLES*this.rate;queue.shift()}
      }
      if(queue.length)stream.position=pos;
      else this.streams.delete(id);
    }
    // Limit the sum rather than dividing by all open microphones. A quiet
    // room of listeners with hot mics should not drown out an active caller.
    let peak=0;
    for(let i=0;i<dest.length;i++)peak=Math.max(peak,Math.abs(dest[i]));
    const ceiling=peak>.97 ? .97/peak : 1;
    let gain=Math.min(this.gain,ceiling);
    for(let i=0;i<dest.length;i++){
      dest[i]*=gain;
      gain+=this.release*(ceiling-gain);
    }
    this.gain=gain;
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
