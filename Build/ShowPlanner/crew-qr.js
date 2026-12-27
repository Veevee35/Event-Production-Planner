// Short, printable case identifiers. QR Model 2, version 1, level L,
// byte mode (ASCII), mask 0. Encode the show prefix and case tag only.
(function(root){
'use strict';
function parity(bytes) {
  const mul=(a,b)=>{
    let p=0;
    while(b){ if(b&1)p^=a; a=(a<<1)^(a&128?0x11d:0); b>>=1; }
    return p;
  };
  let gen=[1],factor=1;
  for(let i=0;i<7;i++){
    const next=[...gen,0];
    gen.forEach((v,k)=>next[k+1]^=mul(v,factor));
    gen=next;factor=mul(factor,2);
  }
  const buf=bytes.concat(Array(7).fill(0));
  for(let i=0;i<bytes.length;i++){
    const v=buf[i];
    gen.forEach((coef,k)=>buf[i+k]^=mul(v,coef));
  }
  return buf.slice(-7);
}
function matrix(id){
  if(!/^[A-Z0-9-]{1,17}$/.test(id))throw Error('Invalid QR case code.');
  const hex=n=>n.toString(16).padStart(2,'0');
  const data=('4'+hex(id.length)+Array.from(id,c=>hex(c.charCodeAt(0))).join('')+'0')
    .match(/../g).map(h=>parseInt(h,16));
  for(let n=0;data.length<19;n++)data.push(n%2?17:236);
  const bytes=data.concat(parity(data));
  const grid=Array.from({length:21},()=>Array(21).fill(null));
  for(const [cx,cy] of [[3,3],[17,3],[3,17]]){
    for(let y=0;y<21;y++)for(let x=0;x<21;x++){
      const d=Math.max(Math.abs(x-cx),Math.abs(y-cy));
      if(d<=4)grid[y][x]=Number(d!==2&&d!==4);
    }
  }
  for(let i=8;i<=12;i++)grid[i][6]=grid[6][i]=1-i%2;
  const bit=i=>(0x77c4>>i)&1; // L, mask 0 with format error correction
  for(let i=0;i<15;i++){
    if(i<8)grid[i<6?i:i+1][8]=bit(i);
    else grid[8][i===8?7:14-i]=bit(i);
    if(i<8)grid[8][20-i]=bit(i);
    else grid[6+i][8]=bit(i);
  }
  grid[13][8]=1;
  let k=0,up=true;
  for(let right=20;right>0;right-=2){
    if(right===6)right--;
    for(let row=0;row<21;row++){
      const y=up?20-row:row;
      for(let x=right;x>=right-1;x--)if(grid[y][x]===null){
        grid[y][x]=((bytes[k>>3]>>(7-k%8))&1)^Number((x+y)%2===0);
        k++;
      }
    }
    up=!up;
  }
  return grid;
}
function svg(id){
  let path='';
  matrix(id).forEach((row,y)=>row.forEach((dot,x)=>{if(dot)path+='M'+x+' '+y+'h1v1h-1z'}));
  return '<svg viewBox="-4 -4 29 29" role="img" aria-label="Scan '+id+'" shape-rendering="crispEdges"><rect x="-4" y="-4" width="29" height="29" fill="white"/><path d="'+path+'" fill="black"/></svg>';
}
root.TSAVCrewQR={matrix,svg};
if(typeof module!=='undefined')module.exports=root.TSAVCrewQR;
})(typeof window==='undefined'?globalThis:window);
