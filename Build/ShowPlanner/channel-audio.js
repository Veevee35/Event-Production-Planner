// The AudioWorklet and the embedded browser fallback use the same mixer.
// A mixer packet is 20 ms of signed mono PCM at 16 kHz. Opus compression
// happens outside the render thread. A four-byte prefix identifies the sender.
(() => {
'use strict';
const RATE=16000,SAMPLES=320,FRAME_BYTES=2*SAMPLES,STREAMS=128;
// WinMM hands us unprocessed PCM instead of a browser's WebRTC track.
// Keep a quarter second of local playback for a single-reflection echo
// estimate. Accept only correlated reference energy, so nearby voices can
// interrupt each other without a half-duplex "mute while listening" gate.
class NativeVoice {
  constructor(options){
    this.options=options;
    this.ref=new Float32Array(4096);
    this.head=this.phase=0;
    this.gain=1;
    this.work=new Float32Array(SAMPLES);
  }
  reference(left,right,rate){
    if(!this.options.echo)return;
    for(let i=0;i<left.length;i++){
      this.phase+=RATE;
      if(this.phase>=rate){
        this.phase-=rate;
        this.ref[this.head]=(left[i]+(right?.[i]??left[i]))*.5;
        this.head=(this.head+1)&4095;
      }
    }
  }
  process(pcm){
    const data=new Int16Array(pcm), x=this.work, ref=this.ref;
    let energy=0;
    for(let i=0;i<SAMPLES;i++){x[i]=data[i]/32768;energy+=x[i]*x[i]}
    if(this.options.echo&&energy>.0001){
      const base=this.head-SAMPLES;
      let best=0,offset=0,factor=0;
      // Coarse search (0.5 ms steps), then refine within one step.
      const scan=(start,end,step,stride)=>{
        let power=1e-9;
        for(let j=0;j<SAMPLES;j+=stride)power+=x[j]*x[j];
        for(let k=start;k<=end;k+=step){
          let dot=0,p=1e-8;
          for(let j=0;j<SAMPLES;j+=stride){
            const v=ref[(base-k+j)&4095];
            dot+=x[j]*v;p+=v*v;
          }
          const quality=dot*dot/(p*power);
          if(p>.0001&&quality>best){best=quality;offset=k;factor=Math.max(-1.5,Math.min(1.5,dot/p))}
        }
      };
      scan(0,3520,8,4);
      const center=offset;
      best=0;
      scan(Math.max(0,center-7),center+7,1,1);
      if(best>.14)for(let i=0;i<SAMPLES;i++)x[i]-=factor*ref[(base-offset+i)&4095];
    }
    let sum=0;
    for(const v of x)sum+=v*v;
    const rms=Math.sqrt(sum/SAMPLES);
    const gate=this.options.noise?Math.min(1,(rms/.004)**2):1;
    const target=this.options.agc?Math.min(4,.14/Math.max(.035,rms)):1;
    this.gain+=(target-this.gain)*(target<this.gain?.5:.035);
    for(let i=0;i<SAMPLES;i++)data[i]=Math.max(-32768,Math.min(32767,Math.round(x[i]*32768*gate*this.gain)));
    return pcm;
  }
}
// Both the browser capture and WinMM path enter here before Opus encoding.
// Store sidetone locally and erase it whenever the talk destination changes.
class MicStrip65 {
  constructor(options){
    const bound=(n,a,b,d)=>Number.isFinite(n)?Math.max(a,Math.min(b,n)):d;
    const power=x=>10**(x/20);
    this.input=power(bound(options.gain,-24,18,0));
    this.threshold=power(bound(options.threshold,-36,0,-18));
    this.ratio=bound(options.ratio,1,8,1);
    this.limit=power(bound(options.limit,-18,0,0));
    this.gate=options.gate<=-72?0:power(bound(options.gate,-72,-18,-72));
    this.side=bound(options.side,0,40,0)/100;
    this.reset();
  }
  reset(){
    this.hold=this.open=this.phase=0;
    this.scale=1;
    this.monitor=[];
    this.last=0;
  }
  process(buffer,token){
    if(token!==this.last){this.reset();this.last=token}
    const samples=new Int16Array(buffer);
    let energy=0;
    for(const v of samples)energy+=v*v;
    const rms=this.input*Math.sqrt(energy/SAMPLES)/32768;
    if(!this.gate||rms>=this.gate){this.open=1;this.hold=5}
    else if(this.hold>0)this.hold--;
    else this.open*=.4;
    const reduction=rms>this.threshold?(rms/this.threshold)**(1/this.ratio-1):1;
    this.scale+=(reduction-this.scale)*(reduction<this.scale?1:.13);
    const mul=this.input*this.open*this.scale,max=Math.floor(32767*this.limit);
    for(let i=0;i<SAMPLES;i++)samples[i]=Math.min(max,Math.max(-max,Math.round(samples[i]*mul)));
    if(this.side&&token>0){
      if(this.monitor.length>=3){this.monitor.shift();this.phase=0}
      this.monitor.push(samples.slice());
    }
  }
  listen(left,right,rate){
    for(let i=0;i<left.length&&this.monitor.length;i++){
      const sample=this.monitor[0][Math.floor(this.phase/rate)]*this.side/32768;
      left[i]+=sample;
      if(right)right[i]+=sample;
      this.phase+=RATE;
      if(this.phase>=SAMPLES*rate){this.phase-=SAMPLES*rate;this.monitor.shift()}
    }
  }
}
class RadioAudio {
  constructor(rate,send,report){
    this.report=report;
    this.lastReport=0;
    this.rate=rate;
    this.release=1-Math.exp(-1/(rate*.12));
    this.send=send;
    this.streams=new Map();
    this.clock=0;
    this.timings=new Map();
    this.mix=null;
    this.buffer=2;
    this.duck=1;
    this.normal={left:1,right:1};
    this.resetCapture(null);
    this.clear();
  }
  resetCapture(token){
    this.token=token;
    this.strip?.reset();
    this.write=this.phase=this.sum=0;
    this.pcm=new DataView(new ArrayBuffer(FRAME_BYTES));
  }
  clear(){
    this.streams.clear();
    this.timings.clear();
    this.ifbGain=1;
    this.gain=1;
    this.duck=1;
  }
  transmit(pcm,token){
    this.strip?.process(pcm,token);
    this.send(pcm,token);
  }
  // Delay estimates are private to each received stream. Increase fast on bursts,
  // relax after stable delivery. Never hold every voice for one bad connection.
  arrival(id){
    if(!this.dynamic)return;
    let t=this.timings.get(id);
    const now=this.clock*1000/this.rate;
    if(!t||now-t.at>800){
      if(this.timings.size>=STREAMS)this.timings.delete(this.timings.keys().next().value);
      t={target:this.minimum,smooth:0,stable:0,at:now};
      this.timings.set(id,t);
      return;
    }
    const delta=now-t.at;t.at=now;
    if(delta>170)return;
    const change=Math.abs(delta-20);
    t.smooth+=(change-t.smooth)/12;
    const next=Math.min(5,this.minimum+Math.max(
      t.smooth>19?3:t.smooth>11?2:t.smooth>6?1:0,change>65?3:change>36?2:change>20?1:0));
    if(next>=t.target){t.target=next;t.stable=0}
    else if(++t.stable>=90){t.target--;t.stable=0}
  }
  receive(data){
    if(data instanceof ArrayBuffer){
      if(data.byteLength!==4+FRAME_BYTES)return;
      const id=new DataView(data).getUint32(0,true);
      if(this.mix&&!this.mix.has(id))return;
      this.arrival(id);
      let stream=this.streams.get(id);
      // Each talker has an independent playhead. A late packet or a burst of
      // backlogged audio from one mic must not stall the other crew members.
      if(!stream||stream.queue.length>=10){
        if(!stream&&this.streams.size>=STREAMS)return;
        stream={queue:[],position:0,wait:0,playing:false};
        this.streams.set(id,stream);
      }
      stream.queue.push(new DataView(data,4));
    }else if(data.mix){
      this.mix=new Map(data.mix.map(route=>[route.id,route]));
      for(const id of this.streams.keys())if(!this.mix.has(id))this.streams.delete(id);
      this.buffer=Math.min(5,Math.max(1,Math.round(data.buffer)||2));
      this.dynamic=data.dynamic===true;
      this.minimum=Math.min(5,Math.max(1,Math.round(data.minimum)||this.buffer));
      for(const id of this.timings.keys())if(!this.dynamic||!this.mix.has(id))this.timings.delete(id);
    }else if(data.strip65){
      this.strip=new MicStrip65(data.strip65);
    }else if(data.nativeOptions){
      this.native=new NativeVoice(data.nativeOptions);
    }else if(data.nativePCM){
      if(this.native&&data.token&&data.nativePCM.byteLength===640)this.transmit(this.native.process(data.nativePCM),data.token);
    }else if(data.clear)this.clear();
    else if(data.drop){for(const id of data.drop){this.streams.delete(id);this.timings.delete(id)}}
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
            this.transmit(this.pcm.buffer,this.token);
            this.pcm=new DataView(new ArrayBuffer(FRAME_BYTES));
            this.write=0;
          }
          this.phase=this.sum=0;
        }
      }
    }
  }
  process(src,dest,right){
    this.clock+=dest.length;
    if(this.token&&src)this.capture(src);
    dest.fill(0);
    right?.fill(0);
    let priority=false,interrupt=false;
    if(this.mix)for(const id of this.streams.keys()){
      const route=this.mix.get(id);
      if(route?.priority&&(route.left||route.right))priority=true;
      if(route?.ifb)interrupt=true;
    }
    const target=priority?.2:1;
    const duck=this.duck;
    this.duck=target+(duck-target)*Math.exp(-dest.length/(this.rate*(priority?.008:.16)));
    const slope=(this.duck-duck)/dest.length;
    const pgm=this.ifbGain,want=interrupt?.2:1;
    this.ifbGain=want+(pgm-want)*Math.exp(-dest.length/(this.rate*(interrupt?.008:.16)));
    const pgmSlope=(this.ifbGain-pgm)/dest.length;
    for(const [id,stream] of this.streams){
      const queue=stream.queue;
      const route=this.mix?.get(id)||this.normal;
      const reduce=!route.priority&&!route.whisper&&!route.ifb;
      // Play very short transmissions even if they never fill the buffer.
      const adaptive=this.timings.get(id);
      const depth=adaptive?Math.max(this.minimum,adaptive.target):this.buffer;
      if(!stream.playing&&queue.length<depth&&stream.wait<this.rate*.02*depth){
        stream.wait+=dest.length;
        continue;
      }
      stream.playing=true;
      let pos=stream.position;
      const step=!adaptive?RATE:queue.length>depth+1?RATE*1.02:queue.length<depth-1?RATE*.98:RATE;
      for(let i=0;i<dest.length&&queue.length;i++){
        const head=queue[0],j=Math.floor(pos/this.rate);
        const a=head.getInt16(2*j,true);
        const b=j<SAMPLES-1?head.getInt16(2*j+2,true):queue[1]?.getInt16(0,true)??a;
        const gain=reduce?duck+i*slope:1;
        const sample=(a+(b-a)*(pos-j*this.rate)/this.rate)/32768*(route.program?Math.min(gain,pgm+i*pgmSlope):gain);
        dest[i]+=sample*route.left;
        if(right)right[i]+=sample*route.right;
        pos+=step;
        if(pos>=SAMPLES*this.rate){pos-=SAMPLES*this.rate;queue.shift()}
      }
      if(queue.length)stream.position=pos;
      else this.streams.delete(id);
    }
    if(this.report&&this.clock-this.lastReport>=this.rate*.5){
      this.lastReport=this.clock;
      const depths=[];
      for(const t of this.timings.values())if(this.clock*1000/this.rate-t.at<600)depths.push(t.target*20);
      this.report(depths);
    }
    if(this.strip?.side)this.native?.reference(dest,right,this.rate);
    this.strip?.listen(dest,right,this.rate);
    // Limit the sum rather than dividing by all open microphones. A quiet
    // room of listeners with hot mics should not drown out an active caller.
    let peak=0;
    for(let i=0;i<dest.length;i++)peak=Math.max(peak,Math.abs(dest[i]),right?Math.abs(right[i]):0);
    const ceiling=peak>.97 ? .97/peak : 1;
    let gain=Math.min(this.gain,ceiling);
    for(let i=0;i<dest.length;i++){
      dest[i]*=gain;
      if(right)right[i]*=gain;
      gain+=this.release*(ceiling-gain);
    }
    this.gain=gain;
    if(!this.strip?.side)this.native?.reference(dest,right,this.rate);
  }
}
if(typeof registerProcessor==='function'){
  registerProcessor('planner-voice',class extends AudioWorkletProcessor {
    constructor(){
      super();
      this.io=new RadioAudio(sampleRate,(pcm,token)=>this.port.postMessage({pcm,token},[pcm]),depths=>this.port.postMessage({depths}));
      this.port.onmessage=e=>this.io.receive(e.data);
    }
    process(inputs,outputs){
      this.io.process(inputs[0]?.[0],outputs[0][0],outputs[0][1]);
      return true;
    }
  });
}else{
  globalThis.TSAVRadioAudio=RadioAudio;
  const codec={codec:'opus',numberOfChannels:1,sampleRate:RATE};
  const compression={...codec,bitrate:24000,opus:{frameDuration:20000}};
  // Never share encoder state between presses or destinations. Opus has
  // look-ahead, so flushing a private encoder onto a public bus would leak
  // the end of the call. Close without flushing on every route transition.
  globalThis.TSAVRadioCodec=class {
    static async supported(){
      try{
        if(typeof AudioData!=='function'||typeof EncodedAudioChunk!=='function')return false;
        const [enc,dec]=await Promise.all([AudioEncoder.isConfigSupported(compression),AudioDecoder.isConfigSupported(codec)]);
        return enc.supported&&dec.supported;
      }catch{return false}
    }
    constructor(send,play,onError){
      this.send=send;
      this.play=play;
      this.onError=onError;
      this.decoders=new Map();
    }
    stop(){
      const encoder=this.encoder;
      this.encoder=null;
      if(encoder&&encoder.state!=='closed')encoder.close();
    }
    clear(keep){
      for(const [id,entry] of this.decoders){
        if(keep?.has(id))continue;
        this.decoders.delete(id);
        if(entry.decoder.state!=='closed')entry.decoder.close();
      }
    }
    encode(pcm,token,call,bitrate=24000){
      if(!this.encoder||this.token!==token||this.bitrate!==bitrate){
        this.bitrate=bitrate;
        this.stop();
        this.token=token;
        this.timestamp=0;
        const encoder=this.encoder=new AudioEncoder({
          output:chunk=>{
            if(encoder!==this.encoder)return;
            if(chunk.byteLength<1||chunk.byteLength>500||chunk.duration!==20000){
              this.stop();this.onError();return;
            }
            const bytes=new Uint8Array(chunk.byteLength+4);
            new DataView(bytes.buffer).setUint32(0,call,true);
            chunk.copyTo(bytes.subarray(4));
            this.send(bytes,token);
          },
          error:()=>{if(encoder===this.encoder){this.stop();this.onError()}}
        });
        encoder.configure({...compression,bitrate});
      }
      if(this.encoder.encodeQueueSize>5)return;
      const audio=new AudioData({format:'s16',sampleRate:RATE,numberOfChannels:1,
        numberOfFrames:SAMPLES,timestamp:this.timestamp,data:pcm});
      this.timestamp+=20000;
      try{this.encoder.encode(audio)}finally{audio.close()}
    }
    decode(bytes,id){
      let item=this.decoders.get(id);
      if(!item){
        if(this.decoders.size>=STREAMS)return;
        item={timestamp:0,samples:new Float32Array(960)};
        const error=()=>{
          if(this.decoders.get(id)!==item)return;
          this.decoders.delete(id);
          if(item.decoder.state!=='closed')item.decoder.close();
          this.onError();
        };
        const decoder=item.decoder=new AudioDecoder({error,output:data=>{
          try{
            if(this.decoders.get(id)!==item)return;
            // WebCodecs often decodes Opus at 48 kHz even with a 16 kHz
            // config. Reduce an integral number of samples per mixer frame.
            const step=data.numberOfFrames/SAMPLES;
            if(![1,2,3].includes(step)||data.sampleRate!==RATE*step)return;
            data.copyTo(item.samples,{planeIndex:0,format:'f32-planar'});
            const pcm=new ArrayBuffer(644), view=new DataView(pcm);
            view.setUint32(0,id,true);
            for(let i=0,j=0;i<SAMPLES;i++){
              let sum=0;
              for(let k=0;k<step;k++)sum+=item.samples[j++];
              view.setInt16(4+2*i,Math.max(-32768,Math.min(32767,Math.round(sum*32768/step))),true);
            }
            this.play(pcm);
          }catch{error()}finally{data.close()}
        }});
        this.decoders.set(id,item);
        decoder.configure(codec);
      }
      if(item.decoder.decodeQueueSize>5)return;
      item.decoder.decode(new EncodedAudioChunk({type:'key',timestamp:item.timestamp,duration:20000,
        data:new Uint8Array(bytes,4)}));
      item.timestamp+=20000;
    }
  };
}
})();
