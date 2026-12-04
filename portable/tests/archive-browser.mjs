import assert from 'node:assert/strict';
import {resolve} from 'node:path';
import {access,readFile,readdir} from 'node:fs/promises';
import {verifyPhotoRun} from './lv1-photo.mjs';
import fixture from './lv1-input.json';

if (!process.argv[2]) throw new Error('Usage: bun portable/tests/archive-browser.mjs <th095.dat>');
const file = resolve(process.argv[2]);
await access(file);
const site = process.env.TH95_TEST_URL || 'http://127.0.0.1:8135/';
const debug = process.env.TH95_TEST_CDP || 'http://127.0.0.1:9229';
const version = await (await fetch(new URL('/json/version', debug))).json();
const socket = new WebSocket(version.webSocketDebuggerUrl);
await new Promise((ok, fail) => { socket.onopen = ok; socket.onerror = fail; });
const pending = new Map();
let sequence = 0;
socket.onmessage = ({data}) => {
  const {id, result, error, method, params} = JSON.parse(data);
  if (method==='Runtime.exceptionThrown') console.error(params.exceptionDetails.exception?.description || params.exceptionDetails.text);
  if (method==='Runtime.consoleAPICalled' && params.type==='error') console.error(...params.args.map(arg=>arg.value));
  const item = pending.get(id);
  if (!item) return;
  pending.delete(id);
  error ? item.fail(new Error(error.message)) : item.ok(result);
};
function send(method, params = {}, sessionId) {
  return new Promise((ok, fail) => {
    pending.set(++sequence, {ok, fail});
    socket.send(JSON.stringify({id:sequence, method, params, sessionId}));
  });
}
const {browserContextId}=await send('Target.createBrowserContext');
const {targetId} = await send('Target.createTarget', {url:'about:blank',browserContextId});
try {
  const {sessionId} = await send('Target.attachToTarget', {targetId, flatten:true});
  const page = (method, params) => send(method, params, sessionId);
  await page('Runtime.enable');
  async function evaluate(expression) {
    const {result, exceptionDetails} = await page('Runtime.evaluate', {expression, returnByValue:true, awaitPromise:true});
    if (exceptionDetails) throw new Error(exceptionDetails.exception?.description || exceptionDetails.text);
    return result.value;
  }
  async function waitFor(expression) {
    const deadline = Date.now() + 15000;
    while (Date.now() < deadline) {
      if (await evaluate(expression)) return;
      await new Promise(ok => setTimeout(ok, 100));
    }
    throw new Error(`Timed out: ${expression}; ${await evaluate("[document.querySelector('#status')?.textContent,document.querySelector('#title-message')?.textContent,JSON.stringify(document.querySelector('#title-screen')?.dataset)].join('; ')")}`);
  }
  await page('Page.navigate', {url:site});
  await waitFor("document.querySelector('#archive-file')?.disabled === false");
  const {root} = await page('DOM.getDocument');
  const {nodeId} = await page('DOM.querySelector', {nodeId:root.nodeId, selector:'#archive-file'});
  await page('DOM.setFileInputFiles', {nodeId, files:[file]});
  await waitFor("document.querySelector('#splash').hidden === false");
  const count = await evaluate("document.querySelectorAll('tbody tr').length");
  assert.ok(count > 0);
  await evaluate("document.querySelector('tbody button:not(:disabled)').click()");
  await waitFor("document.querySelector('#status').textContent.startsWith('已解压并导出')");
  console.log(`${count} entries; startup image OK; ${await evaluate("document.querySelector('#status').textContent")}`);
  await page('Page.bringToFront');
  const selection = index => waitFor(`document.querySelector('#title-screen').dataset.selection === '${index}'`);
  async function press(key, code) {
    await page('Input.dispatchKeyEvent', {type:'keyDown', key, code});
    await page('Input.dispatchKeyEvent', {type:'keyUp', key, code});
  }
  await evaluate("document.querySelector('#enter-title').click()");
  await selection(0);
  const sampleColors = () => evaluate(`new Promise(done => requestAnimationFrame(() => {
    const canvas = document.createElement('canvas'); canvas.width=32; canvas.height=24;
    const ctx=canvas.getContext('2d'); ctx.drawImage(document.querySelector('#title-screen'),0,0,32,24);
    done(new Set(new Uint32Array(ctx.getImageData(0,0,32,24).data.buffer)).size);
  }))`);
  const colors = await sampleColors();
  assert.ok(colors>32, `Title has only ${colors} distinct sampled colors`);
  await press('ArrowUp','ArrowUp'); await selection(5);
  await press('ArrowDown','ArrowDown'); await selection(0);
  const canvas = "document.querySelector('#title-screen')";
  const missionsReady = () => waitFor(`${canvas}.dataset.scene==='missions' && ${canvas}.dataset.ready==='true'`);
  await press('z','KeyZ'); await missionsReady(); await selection(0);
  assert.ok(await sampleColors()>32, 'Mission selection canvas is blank');
  await press('ArrowRight','ArrowRight'); await selection(10); await missionsReady();
  await press('z','KeyZ'); await waitFor("document.querySelector('#title-message').textContent.includes('尚未解锁')");
  await press('ArrowLeft','ArrowLeft'); await selection(0); await missionsReady();
  await press('ArrowDown','ArrowDown'); await selection(1);
  await press('Escape','Escape'); await waitFor(`${canvas}.dataset.scene==='title'`); await selection(0);
  await press('Enter','Enter'); await missionsReady(); await selection(1);
  await press('ArrowUp','ArrowUp'); await selection(0);
  await press('ArrowUp','ArrowUp'); await selection(5);
  await press('z','KeyZ'); await waitFor(`${canvas}.dataset.scene==='level'`);
  await waitFor("document.querySelector('#title-message').textContent.includes('LV1-6 · 有效照片 0/5')");
  await page('Input.dispatchKeyEvent', {type:'keyDown',key:'ArrowRight',code:'ArrowRight'});
  await waitFor(`Number(${canvas}.dataset.playerX)>5`);
  await page('Input.dispatchKeyEvent', {type:'keyUp',key:'ArrowRight',code:'ArrowRight'});
  assert.ok(await sampleColors()>16, 'LV1-6 canvas is blank');
  await press('Escape','Escape'); await waitFor(`Number(${canvas}.dataset.levelStatus)&(1<<23)`);
  await new Promise(done=>setTimeout(done,500));
  await press('ArrowUp','ArrowUp'); await press('Enter','Enter'); await missionsReady(); await selection(5);
  await press('Escape','Escape'); await waitFor(`${canvas}.dataset.scene==='title'`); await selection(0);
  await press('Escape','Escape'); await selection(5);
  await press('Enter','Enter'); await waitFor("document.querySelector('#title-panel').hidden");
  await evaluate("document.querySelector('#enter-title').click()"); await selection(0);
  console.log(`Title: ${colors} sampled colors; mission navigation, LV1-6 goal, movement, return, quit and re-entry OK`);
  if(process.argv[3]==='--services'){
    const upload=async(selector,file)=>{
      const {root}=await page('DOM.getDocument');const {nodeId}=await page('DOM.querySelector',{nodeId:root.nodeId,selector});
      await page('DOM.setFileInputFiles',{nodeId,files:[resolve(file)]});
    };
    const mode=index=>waitFor(`${canvas}.dataset.mode==='${index}'`);
    const key=async(code)=>{await press(code,code);await new Promise(done=>setTimeout(done,150));};
    const settle=()=>new Promise(done=>setTimeout(done,1300));
    await evaluate("document.querySelector('#leave-title').click()");
    await upload('#local-data',process.argv[5]);
    await waitFor("Array.from(document.querySelector('#saved-files').options).some(item=>item.value==='replay/th95_01.rpy')");
    await settle();await evaluate('window.beforeReload=true');await page('Page.reload',{ignoreCache:true});
    await waitFor("!window.beforeReload && document.querySelector('#archive-file')?.disabled === false && Array.from(document.querySelector('#saved-files').options).some(item=>item.value==='replay/th95_01.rpy')");
    await evaluate(`(() => {window.audioStarts=[];const start=AudioBufferSourceNode.prototype.start;
      AudioBufferSourceNode.prototype.start=function(...args){window.audioStarts.push([this.loop,this.buffer.length]);return start.apply(this,args);};})()`);
    await upload('#bgm-file',process.argv[4]);await upload('#archive-file',file);
    await waitFor("document.querySelector('#enter-title').hidden===false");
    await page('Runtime.evaluate',{expression:"document.querySelector('#enter-title').click()",userGesture:true});
    await selection(0);await key('Enter');await missionsReady();await selection(5);
    await key('Escape');await waitFor(`${canvas}.dataset.scene==='title'`);await selection(0);
    await key('ArrowDown');await selection(1);await key('Enter');await mode(1);await settle();await key('Enter');
    await waitFor(`${canvas}.dataset.scene==='level'`);await selection(0);
    await key('Escape');await waitFor(`Number(${canvas}.dataset.levelStatus)&(1<<23)`);await settle();
    await key('ArrowUp');await key('Enter');await waitFor(`${canvas}.dataset.scene==='title'`);await mode(1);await settle();await key('Escape');await mode(0);await settle();
    await key('ArrowDown');await selection(2);await key('Enter');await mode(2);await settle();
    const songs='window.audioStarts.filter(([loop])=>loop)';await waitFor(`${songs}.length>0`);
    const tracks=await evaluate(`${songs}.length`);await key('ArrowDown');await key('Enter');
    await waitFor(`${songs}.length>${tracks}`);await waitFor('window.audioStarts.some(([loop])=>!loop)');await settle();
    await key('Escape');await mode(0);await settle();await key('ArrowDown');await selection(3);await key('Enter');await mode(3);await settle();
    await page('Input.dispatchKeyEvent',{type:'keyDown',key:'q',code:'KeyQ'});await settle();await page('Input.dispatchKeyEvent',{type:'keyUp',key:'q',code:'KeyQ'});
    for(let row=0;row<3;++row)await key('ArrowDown');await key('ArrowRight');await key('ArrowDown');await key('ArrowLeft');await key('ArrowDown');await key('ArrowDown');await key('Enter');
    await waitFor(`${canvas}.dataset.display==='window'`);
    await mode(0);await settle();await key('ArrowDown');await selection(4);await key('Enter');await mode(4);await settle();
    await key('Enter');await settle();assert.ok(await sampleColors()>32);await key('Escape');await settle();await key('Escape');await mode(0);
    await settle();await evaluate("document.querySelector('#leave-title').click()");
    const config=await evaluate(`(async()=>{let file;const click=HTMLAnchorElement.prototype.click;HTMLAnchorElement.prototype.click=function(){file=fetch(this.href).then(reply=>reply.arrayBuffer());};
      try{document.querySelector('#saved-files').value='th095.cfg';document.querySelector('#export-data').click();const bytes=new Uint8Array(await file);return [bytes.length,bytes[2],bytes[175],bytes[181]];}finally{HTMLAnchorElement.prototype.click=click;}})()`);
    assert.deepEqual(config,[200,16,1,95]);
    await evaluate("document.querySelector('#enter-title').click()");await selection(0);await press('q','KeyQ');await missionsReady();
    console.log('Score and Replay restored after reload; Replay playback and return, Music Room BGM/SE, Help navigation, exported config and rebound confirm OK');
  }else if(process.argv[3]==='--all'){
    const definitions=await readFile(new URL('../../src/scenes/mission_data.hpp',import.meta.url),'utf8');
    const scenes=Array.from(definitions.matchAll(/^\s*\{(\d+), \d+, (\d+), \d+\},/gm),match=>({mission:+match[1],required:+match[2]}));
    assert.equal(scenes.length,93);
    const profile=[...Buffer.from((await readFile(new URL('./scene-profile.hex',import.meta.url),'utf8')).trim(),'hex')];
    const traces={};
    for(const dir of process.argv.slice(4))for(const name of (await readdir(dir)).filter(name=>name.endsWith('.jsonl'))){
      const rows=(await readFile(resolve(dir,name),'utf8')).trim().split('\n').map(line=>JSON.parse(line));
      const {seed,mission,inputTicks:frames}=rows[0],{photos,cleared}=rows.at(-1),changes=[];
      for(const row of rows)if(row.type==='tick'&&row.input.held!==changes.at(-1)?.[1])changes.push([row.tick,row.input.held]);
      traces[mission]={seed,frames,photos,cleared,changes};
    }
    for(let mission=110;mission<=117;++mission)if(!traces[mission]&&traces[mission-10])traces[mission]=traces[mission-10];
    const summary=await evaluate(`(${verifyPhotoRun})([],${JSON.stringify({scenes,profile,traces})})`);
    console.log(JSON.stringify(summary));assert.deepEqual(summary.failures,[]);assert.equal(summary.loaded,93);
  }else console.log(await evaluate(`(${verifyPhotoRun})(${JSON.stringify(fixture)})`));
} finally {
  await send('Target.disposeBrowserContext', {browserContextId});
  socket.close();
}
