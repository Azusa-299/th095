export async function verifyPhotoRun(fixtures, audit) {
  document.querySelector('#leave-title').click();
  const oldCanvas=document.querySelector('#title-screen');
  const canvas=oldCanvas.cloneNode(false); oldCanvas.replaceWith(canvas);
  const {default:create}=await import('/web/artifacts/th95-archive.js');
  const module=await create({canvas});
  const gl=canvas.getContext('webgl2');
  const readPixels=gl.readPixels.bind(gl);let texturedPhotos=0;
  gl.readPixels=(x,y,width,height,format,type,pixels,...rest)=>{
    readPixels(x,y,width,height,format,type,pixels,...rest);
    if(!(pixels instanceof Uint8Array)||width<12||height<12)return;
    const colors=new Set(),base=rest[0]||0;
    for(let row=5;row<height-5;row+=5)for(let col=5;col<width-5;col+=5){
      const offset=base+4*(row*width+col);
      colors.add((pixels[offset]<<16)|(pixels[offset+1]<<8)|pixels[offset+2]);
    }
    if(colors.size>8)++texturedPhotos;
  };
  const bytes=new Uint8Array(await document.querySelector('#archive-file').files[0].arrayBuffer());
  const ptr=module._malloc(bytes.length);
  module.HEAPU8.set(bytes,ptr);
  const opened=module._th95_web_open_archive(ptr,bytes.length); module._free(ptr);
  if(!opened || module._th95_title_start()!==1)throw Error('Level fixture load failed');
  const tick=(pressed=0,held=0)=>module._th95_mission_tick(pressed,held,0);
  if(audit){
    const failures=[];let loaded=0,cleared=0,matched=0;
    for(const {mission,required} of audit.scenes){
      try{
        module.FS.writeFile('/save/scoreth095.dat',Uint8Array.from(audit.profile));
        const trace=audit.traces[mission];
        if(!module._th95_load_profile()||!module._th95_mission_start(trace?.seed??1))throw Error('profile or selection load');
        for(let frame=0;frame<32;++frame)tick();
        for(let group=0;group<Math.floor(mission/10);++group){tick(8);for(let wait=0;wait<12;++wait)tick();}
        for(let row=0;row<mission%10;++row){tick(2);tick();}
        tick(16);let result=1;
        for(let frame=0;result!==2&&frame<60;++frame)result=tick();
        if(result!==2||module._th95_mission_selected()!==mission||module._th95_level_status()>>>24!==required)throw Error('incorrect scene or goal');
        module._th95_title_draw();++loaded;
        let change=0,held=0,previous=0,state=0;
        for(let frame=1;frame<(trace?trace.frames+240:120);++frame){
          while(trace&&change<trace.changes.length&&frame>=trace.changes[change][0]){
            const mask=trace.changes[change++][1];held=((mask>>4)&15)|((mask&1)?64:0)|((mask&2)?4096:0);
          }
          if(tick(held&~previous,held)!==2)throw Error(`exit at ${frame}`);
          previous=held;state=module._th95_level_status();
          if(((state>>16)&15)===2||(state&0x600000))module._th95_title_draw();
          if(state&0x600000)break;
        }
        if(trace){if((state&255)!==trace.photos||!!(state&0x200000)!==trace.cleared)throw Error(`outcome ${state.toString(16)} expected ${trace.photos}/${required}, clear=${trace.cleared}`);
          ++matched;if(trace.cleared)++cleared;}
      }catch(error){failures.push(`${mission}: ${error.message}`);}
    }
    module._th95_title_stop();module._th95_web_close_archive();
    return {loaded,matched,cleared,failures};
  }
  function run({mission,changes,seed,required,frames},nextMission) {
    module._th95_reset_profile();texturedPhotos=0;
    if(!module._th95_mission_start(seed))throw Error('Mission selection failed');
    for(let frame=0;frame<32;++frame)tick();
    for(let row=0;row<mission;++row){tick(2);tick();}
    tick(16);let result=1;
    for(let frame=0;result!==2 && frame<60;++frame)result=tick();
    if(result!==2||module._th95_mission_selected()!==mission||(module._th95_level_status()>>>24)!==required)throw Error(`Incorrect LV1-${mission+1} scene or goal`);
    const buttons=mask=>((mask>>4)&15)|((mask&1)?64:0)|((mask&2)?4096:0);
    let index=0,held=0,previous=0,state=0;
    const captured=new Set();
    for(let frame=1;frame<frames+240;++frame){
      while(index<changes.length && frame>=changes[index][0])held=buttons(changes[index++][1]);
      if(tick(held&~previous,held)!==2)throw Error(`Unexpected exit at ${frame}`);
      previous=held;state=module._th95_level_status();
      if(frame%16===0 || ((state>>16)&15)===2 || (state&0x600000))module._th95_title_draw();
      if((state&0x100000)&&(state&255))captured.add(state&255);
      if(state&0x600000)break;
    }
    if(!(state&0x200000)||captured.size!==required)throw Error(`LV1-${mission+1}: no verified clear: status ${state.toString(16)}, photo readbacks ${[...captured]}`);
    for(let frame=0;frame<12;++frame)tick();
    if(texturedPhotos<required)throw Error(`Only ${texturedPhotos} nonblank photo readbacks`);
    if(nextMission){tick(1);tick();}
    tick(16);
    for(let frame=0;frame<8;++frame)result=tick();
    if(!nextMission){
      for(let frame=0;result===4&&frame<60;++frame)result=tick();
      if(result!==1||module._th95_mission_selected()!==mission)throw Error('Default result row did not restore selection');
    }else{
      const next=mission===5?10:mission+1;
      if(result!==2||module._th95_mission_selected()!==next)throw Error('Next mission did not start');
      module._th95_title_draw();tick(1024);
      for(let frame=0;frame<12;++frame)tick();
      tick(1);tick();tick(16);
      for(let frame=0;frame<12;++frame)result=tick();
      if(![1,4].includes(result)||module._th95_mission_selected()!==next)throw Error('Next mission lost selection on return');
    }
    return `LV1-${mission+1}: ${captured.size} photos, clear, ${!nextMission?'default return':mission===5?'next level and return':'next mission and return'} OK`;
  }
  const summary=fixtures.map(fixture=>run(fixture,true));
  summary.push(run(fixtures[0],false));
  module._th95_title_stop();module._th95_web_close_archive();
  return summary.join('\n');
}
