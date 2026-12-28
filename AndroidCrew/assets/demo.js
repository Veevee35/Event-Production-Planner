// Self-contained rehearsal. Never calls the native audio or transport layer.
window.CrewDemo = (receive) => {
  const channels=['Production','Audio','Lighting','Video','Stage','Camera'];
  const team=[['jd','Jordan','Director'],['sk','Sam','Stage'],['ar','Ari','Video']].map(([id,name,role])=>({id,name,role,quickWhisper:id!=='ar'}));
  const s={ready:true,status:'connected',showName:'Opening rehearsal',show:'demo',user:{id:'me',name:'You',role:'Camera'},
    channels,listen:['Production','Camera'],talk:['Production'],live:false,canPriority:true,
    quickSupported:true,canWhisper:true,receiveWhispers:true,incoming:[],outgoing:null,
    roster:[...team,{id:'f',name:'Desk return',feed:{label:'Program',live:true,channel:'Production'}}],
    contacts:team,whisper:null,audio:true,programs:[],programGain:.7,volumes:{},route:'Simulation',
    channel:'Production',messages:[],peer:'',thread:[],department:'Camera',tally:{program:'CAM 1',preview:'CAM 2'},
    current:{phase:'Standby',sequence:'1',title:'House to half',departments:['Camera','Lighting'],canAck:true},
    cues:['Opening sting','Host walk-on','Podium close-up'].map((title,i)=>({title,id:String(i),departments:['Camera','Stage']}))};
  let seq=1;
  const msg=(user,author,text)=>({user,author,text,seq:seq++,at:new Date().toISOString()});
  const chat=new Map([['Production',[msg('jd','Jordan','Stand by for the opening. Camera 1, hold the wide shot.')]]]);
  function publish(){
    s.messages=chat.get(s.channel)||[];
    s.thread=chat.get(s.peer)||[];
    receive(s);
  }
  function adjust(array,id,on){const a=new Set(s[array]);if(on)a.add(id);else a.delete(id);s[array]=[...a]}
  function send(c){
    const t=c.type;
    switch(t){
      case 'mic':{
        s.live=false;s.outgoing=null;s.priority=false;
        if(!c.on)break;
        if(c.whisperTo){
          const p=team.find(p=>p.id===c.whisperTo);
          if(!p?.quickWhisper||!s.canWhisper||!s.receiveWhispers||s.whisper)break;
          s.outgoing={peer:p.id,name:p.name,latch:c.latch};
        }else s.priority=c.priority;
        s.live=true;break;
      }
      case 'receiveWhispers':
        s.receiveWhispers=c.on;
        if(!c.on&&s.outgoing){s.live=false;s.outgoing=null}
        break;
      case 'talk':case 'listen':if(t==='talk'){s.live=false;s.outgoing=null}adjust(t,c.channel,c.on);break;
      case 'gain':if(c.channel)s.volumes[c.channel]=c.value;else s.programGain=c.value;break;
      case 'chat':s.channel=c.channel;break;
      case 'thread':s.peer=c.peer;break;
      case 'message':case 'direct':{
        const id=t==='message'?c.channel:c.peer;
        chat.set(id,[...(chat.get(id)||[]),msg('me','You',c.text)]);break;
      }
      case 'whisper':
        s.live=false;s.outgoing=null;
        s.whisper=c.op==='invite'?{peer:c.peer,name:team.find(p=>p.id===c.peer)?.name,state:'active',call:1}:null;
        break;
      case 'ifb':s.acceptIfb=c.on;break;
      case 'program':adjust('programs',c.peer,c.on);break;
      case 'department':s.department=c.value;break;
      case 'ack':s.current.canAck=false;s.current.answer='Ready';break;
      case 'advance':
        if(s.current.phase==='Standby'){s.current.phase='Go';s.current.canAck=false;s.current.answer='';
          const {program,preview}=s.tally;s.tally={program:preview,preview:program};}
        else if(s.cues.length)s.current={...s.cues.shift(),sequence:String(seq++),phase:'Standby',canAck:true};
        else return false;
        break;
    }
    publish();return true;
  }
  return {publish,send};
};
