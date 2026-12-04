const labels = ['Game Start', 'Replay', 'Music Room', 'Option', 'Help', 'Quit'];
const tickMs = 1000 / 60;

export function titleController(module, splash, status) {
  const panel = document.querySelector('#title-panel');
  const screen = document.querySelector('#title-screen');
  const message = document.querySelector('#title-message');
  const enter = document.querySelector('#enter-title');
  const held = new Map();
  const edges = new Set();
  const keys=new Set();
  let customKeys=[];
  function applyConfig(){
    const config=module._th95_input_config();
    customKeys=[0,8,16].map(shift=>dik[(config>>>shift)&255]||null);
    screen.dataset.display=(config>>>24)?'window':'fit';
  }
  const dik=['','Escape','Digit1','Digit2','Digit3','Digit4','Digit5','Digit6','Digit7','Digit8','Digit9','Digit0','Minus','Equal','Backspace','Tab','KeyQ','KeyW','KeyE','KeyR','KeyT','KeyY','KeyU','KeyI','KeyO','KeyP','BracketLeft','BracketRight','Enter','ControlLeft','KeyA','KeyS'];
  let handle = 0, previous = null, elapsed = 0, selected = -1, running = false;
  const bindings = {ArrowUp:'up', ArrowDown:'down', ArrowLeft:'left', ArrowRight:'right', Enter:'confirm',
    KeyZ:'confirm', Escape:'cancel', KeyX:'cancel', ShiftLeft:'focus', ShiftRight:'focus',
    ControlLeft:'skip', ControlRight:'skip', KeyS:'rate', KeyL:'lock'};
  const actions = ['up','down','left','right','confirm','cancel','focus','skip','rate','lock','pause','focusX','shutter'];
  function binding(code) {
    const slot=customKeys.indexOf(code);
    if(screen.dataset.scene==='level') {
      if(code==='Escape'||slot===2)return 'pause';
      if(code==='KeyX'||slot===1)return 'focusX';
      if(code==='KeyZ'||slot===0)return 'shutter';
    }else if(screen.dataset.mode!=='3'){
      if(slot===0)return 'confirm';if(slot===1||slot===2)return 'cancel';
    }
    return bindings[code];
  }
  function bits(check) { return actions.reduce((mask,action,index) => mask | (Number(check(action))<<index),0); }
  function resetInput() { held.clear(); edges.clear();keys.clear(); }
  screen.addEventListener('keydown', event => {
    keys.add(event.code);
    const action = binding(event.code);
    if (!action) return;
    event.preventDefault();
    if (!event.repeat && !held.has(action)) { held.set(action, 1); edges.add(action); }
  });
  screen.addEventListener('keyup', event => {
    keys.delete(event.code);const action=binding(event.code);
    if(![...keys].some(code=>binding(code)===action))held.delete(action);
  });
  screen.addEventListener('blur', resetInput);
  document.querySelector('#fullscreen').onclick=async()=>{
    try{if(document.fullscreenElement)await document.exitFullscreen();else await screen.requestFullscreen();}
    catch{message.textContent='浏览器未允许全屏。';}screen.focus();
  };
  document.addEventListener('visibilitychange', () => { resetInput(); previous=null; elapsed=0; });
  function stop() {
    if (running) {module._th95_title_stop();module.sound.stop();module.saveFiles.list();module.saveFiles.flush();}
    running=false; cancelAnimationFrame(handle); resetInput(); previous=null; elapsed=0; selected=-1;
    panel.hidden=true; delete screen.dataset.selection; delete screen.dataset.scene; delete screen.dataset.levelStatus;
    delete screen.dataset.ready; delete screen.dataset.playerX;
  }
  function leave() {
    stop(); splash.hidden = splash.dataset.ready !== 'true'; enter.hidden=false; enter.focus();
  }
  function direction(action) {
    const age=held.get(action);
    return edges.has(action) || (age>=26 && (age-26)%8===0);
  }
  function changeScene(name) {
    screen.dataset.scene=name; resetInput(); selected=-1; delete screen.dataset.selection; delete screen.dataset.levelStatus;
    delete screen.dataset.ready; delete screen.dataset.playerX;
  }
  function stepMission() {
    const result=module._th95_mission_tick(bits(action=>edges.has(action)),bits(action=>held.has(action)),bits(direction));
    if (result===0 || result<0) {
      if (module._th95_title_start()!==1) { leave(); status.textContent='无法重新载入标题资源。'; return; }
      changeScene('title'); message.textContent=result<0?'任务资源无法载入，已返回标题。':'返回标题菜单…';
    } else if(result===6){changeScene('title');message.textContent='返回 Replay 列表…';
    } else if (result===2) {
      const mission=module._th95_mission_selected();
      if (screen.dataset.scene!=='level'||selected!==mission) {
        changeScene('level'); selected=mission; screen.dataset.selection=String(mission);
      }
      const state=module._th95_level_status();
      const previousState=Number(screen.dataset.levelStatus ?? -1);
      if(state!==previousState) screen.dataset.levelStatus=String(state);
      if((state & 0xffe000ff)!==(previousState & 0xffe000ff)) {
        const label=state&(1<<21)?' · 任务成功':state&(1<<22)?' · 任务失败':state&(1<<23)?' · 暂停':'';
        message.textContent=`LV${1+Math.floor(mission/10)}-${1+mission%10}${label} · 有效照片 ${state&255}/${state>>>24}`;
      }
      const position=String(module._th95_preview_x());
      if (screen.dataset.playerX!==position) screen.dataset.playerX=position;
    } else {
      if (screen.dataset.scene!=='missions') changeScene('missions');
      const mission=module._th95_mission_selected();
      if (mission!==selected) {
        selected=mission; screen.dataset.selection=String(mission);
        message.textContent=`任务选择：LV${1+Math.floor(mission/10)}-${1+mission%10}`;
      }
      screen.dataset.ready=String(result!==4 && result!==5);
      if (result===3) message.textContent='本等级尚未解锁。请完成前面任务，或导入已有成绩。';
      if (result===5) message.textContent='已到场景表最后一场，返回任务列表。';
    }
  }
  function frame(time) {
    if (!running) return;
    if (previous!==null) elapsed+=Math.min(time-previous, 100);
    previous=time;
    while (elapsed>=tickMs) {
      if (screen.dataset.scene!=='title') {
        stepMission(); if (!running) return;
        for (const [action, age] of held) held.set(action,age+1);
        edges.clear(); elapsed-=tickMs; continue;
      }
      const keyIndex=dik.findIndex(code=>keys.has(code));
      const next=module._th95_title_tick(bits(action=>edges.has(action)),bits(direction),keyIndex<0?32:keyIndex);
      for (const [action, age] of held) held.set(action,age+1);
      edges.clear(); elapsed-=tickMs;
      if (next<6 && next!==selected) {
        selected=next; screen.dataset.selection=String(next); message.textContent=labels[next];
      }
      const mode=module._th95_title_mode();
      if(mode!==3&&screen.dataset.mode==='3')applyConfig();
      if(screen.dataset.mode!==String(mode)) {screen.dataset.mode=String(mode);message.textContent=labels[mode||selected]||'标题动画加载中…';}
      if(next===6){leave();return;}
      if(next===7){
        if (module._th95_mission_start(crypto.getRandomValues(new Uint16Array(1))[0])) { changeScene('missions'); message.textContent='正在进入任务选择…'; }
        else message.textContent='任务选择资源缺失或无效。';
      }else if(next===8){changeScene('level');message.textContent='正在播放 Replay…';}
      else if(next===9){message.textContent='无法读取 Replay 或其关卡资源。';}
    }
    module._th95_title_draw();
    handle=requestAnimationFrame(frame);
  }
  enter.addEventListener('click', () => {
    module.sound.unlock();
    panel.hidden=false;
    const result=module._th95_title_start();
    if (result!==1) {
      panel.hidden=true;
      status.textContent=result===-1?'无法创建 SDL3 / WebGL2 图形环境。':'标题资源缺失或无效（title.anm / title_v.anm）。';
      return;
    }
    applyConfig();enter.hidden=true; splash.hidden=true; running=true; message.textContent='标题动画加载中…';
    changeScene('title'); screen.focus(); handle=requestAnimationFrame(frame);
  });
  document.querySelector('#leave-title').addEventListener('click',leave);
  return {reset() { stop();module.sound.reset();module._th95_reset_profile(); enter.hidden=true; delete splash.dataset.ready; }, ready() {module._th95_load_profile();enter.hidden=false;}};
}
