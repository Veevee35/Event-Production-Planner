'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
const {timing,clock,wordAt}=require('../ShowPlanner/live-ui.js');

test('Overruns ripple up to protected starts, not into fixed deadlines',()=>{
 const board={air:{id:'a',start:1000,seconds:50},clock:{start:1000,duration:50000,elapsed:0,cue:'a'},
  cues:[{seconds:20},{seconds:30,fixed:81000},{seconds:30}]};
 const early=timing(board,11000);
 assert.equal(early.rows[0].start,51000);
 assert.equal(early.rows[1].gap,10000);
 assert.equal(early.end,141000);
 const late=timing(board,70000);
 assert.equal(late.rows[0].start,70000);
 assert.equal(late.rows[1].cut,9000);
 assert.equal(late.rows[1].start,81000);
 assert.equal(late.end,141000);
 assert.equal(late.largest,9000);
 assert.equal(clock(board.clock,70000).digits,'+00:00:19');
});

test('Pauses delay the projected finish and a standby preserves the duration',()=>{
 const board={air:{id:'a',start:1000,seconds:50},clock:{start:null,duration:50000,elapsed:10000,cue:'a'},
  current:{id:'b',phase:'Standby',seconds:20},cues:[{seconds:30}]};
 assert.equal(timing(board,25000).end,115000);
 assert.equal(timing(board,45000).end,135000);
 board.current.phase='Cancel';
 assert.equal(timing(board,45000).end,115000);
});

test('Routing recomputes only the proposed cue path',()=>{
 const board={cues:[{seconds:20,path:'Main'},{seconds:30,path:'Delay'},{seconds:7},{seconds:40,path:'Delay'}]};
 assert.equal(timing(board,1000).end,28000);
 board.route='Delay';
 assert.equal(timing(board,1000).end,78000);
 assert.equal(board.cues.length,4);
});

test('Prompter word position uses server time, including stalled and delayed clients',()=>{
 const d={start:5000,rate:120,word:17};
 assert.equal(wordAt(d,3000),17);
 assert.equal(wordAt(d,7250),21.5);
 assert.equal(wordAt({...d,start:0},50000),17);
});
