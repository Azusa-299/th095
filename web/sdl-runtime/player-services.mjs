export function soundHost(report) {
  let context,musicGain,effectGain,musicFile,track,musicSource,generation=0;
  let bgm=100,se=80;
  const samples=new Map(),voices=new Map();
  function volume(music,effects){
    bgm=music;se=effects;
    if(context){musicGain.gain.value=(bgm/100)**2;effectGain.gain.value=(se/100)**3;}
  }
  function stopMusic(){++generation;musicSource?.stop();musicSource=null;}
  async function music(offset,loop,end){
    stopMusic();track=[offset,loop,end];const token=generation;
    if(!context||!musicFile)return;
    try{
      if(offset+end>musicFile.size)throw Error('音乐文件与游戏 DAT 不匹配');
      const pcm=new Int16Array(await musicFile.slice(offset,offset+end).arrayBuffer());
      if(token!==generation)return;
      const buffer=context.createBuffer(2,pcm.length/2,44100);
      for(let channel=0;channel<2;++channel){const output=buffer.getChannelData(channel);for(let pos=0;pos<output.length;++pos)output[pos]=pcm[2*pos+channel]/32768;}
      musicSource=context.createBufferSource();musicSource.buffer=buffer;musicSource.loop=true;
      musicSource.loopStart=loop/176400;musicSource.loopEnd=end/176400;
      musicSource.connect(musicGain);musicSource.start();
    }catch(error){if(token===generation)report(`BGM 未播放：${error.message}`);}
  }
  function stopEffect(id){const voice=voices.get(id);voices.delete(id);voice?.source?.stop();}
  function stop(){stopMusic();track=null;for(const id of voices.keys())stopEffect(id);}
  return {volume,music,stopEffect,stop,get playing(){return !!musicSource&&context.state==='running';},
    unlock(){try{if(!context){context=new AudioContext();musicGain=context.createGain();effectGain=context.createGain();
      musicGain.connect(context.destination);effectGain.connect(context.destination);volume(bgm,se);}
      context.resume().catch(error=>report(error.message));}catch(error){report(`音频不可用：${error.message}`);}},
    file(file){musicFile=file;if(track)music(...track);},reset(){stop();samples.clear();},
    visibility(){if(!context)return;const change=document.hidden?context.suspend():context.resume();change.catch(()=>{});},
    cached:id=>samples.has(id),cache(id,bytes){if(context)samples.set(id,context.decodeAudioData(bytes.buffer).catch(()=>null));},
    async effect(id,pan,attenuation){if(!context||!samples.has(id))return;
      stopEffect(id);const voice={};voices.set(id,voice);const buffer=await samples.get(id);
      if(!buffer||voices.get(id)!==voice)return;
      const source=context.createBufferSource(),gain=context.createGain(),panner=context.createStereoPanner();
      voice.source=source;source.buffer=buffer;gain.gain.value=10**(attenuation/2000);panner.pan.value=Math.max(-1,Math.min(1,pan/192));
      source.connect(gain).connect(panner).connect(effectGain);source.onended=()=>{if(voices.get(id)===voice)voices.delete(id);};source.start();
    }};
}

export async function setupFiles(module,report){
  const fs=module.FS,base='/save',picker=document.querySelector('#local-data'),files=document.querySelector('#saved-files');
  let persistent=true;
  const sync=populate=>new Promise((resolve,reject)=>fs.syncfs(populate,error=>error?reject(error):resolve()));
  fs.mkdirTree(base);
  try{fs.mount(module.IDBFS,{autoPersist:true},base);await sync(true);}catch(error){persistent=false;report('浏览器存储不可用，本次进度请手动导出。');}
  fs.mkdirTree(`${base}/replay`);fs.mkdirTree(`${base}/bestshot`);
  const flush=async()=>{if(!persistent)return;
    const mount=fs.lookupPath(base).node.mount;
    while(mount.idbPersistState)await new Promise(resolve=>setTimeout(resolve,16));
  };
  function list(){
    files.replaceChildren();
    for(const dir of ['', 'replay/', 'bestshot/'])for(const name of fs.readdir(`${base}/${dir}`)){
      if(name.startsWith('.')||!fs.isFile(fs.stat(`${base}/${dir}${name}`).mode))continue;
      files.add(new Option(dir+name,dir+name));
    }
  }
  picker.onchange=async()=>{
    if(!document.querySelector('#title-panel').hidden){report('请先返回资源页再导入，以免覆盖运行中的进度。');picker.value='';return;}
    try{for(const file of picker.files){const name=file.name.toLowerCase();
      const dir=/^th95_(\d\d|ud[a-z0-9_]{0,4})\.rpy$/.test(name)?'replay/':/^bs_(?:\d{2}|ex)_\d+\.dat$/.test(name)?'bestshot/':['scoreth095.dat','th095.cfg'].includes(name)?'':null;
      if(dir===null||file.size>32*1024*1024)throw Error(`不支持的名称或大小：${file.name}`);
      const path=`${base}/${dir}${name}`,exists=fs.analyzePath(path).exists;
      if(exists&&!confirm(`覆盖本机 ${name}？`))continue;
      const previous=exists?fs.readFile(path):null;fs.writeFile(path,new Uint8Array(await file.arrayBuffer()));
      if(name==='scoreth095.dat'&&!module._th95_load_profile()){
        if(previous)fs.writeFile(path,previous);else fs.unlink(path);throw Error('成绩文件无效，未覆盖原成绩');
      }
    }report('本地文件已导入。');}catch(error){report(error.message);}finally{list();await flush();picker.value='';}
  };
  document.querySelector('#export-data').onclick=()=>{
    if(!files.value)return;const blob=new Blob([fs.readFile(`${base}/${files.value}`)]);
    const url=URL.createObjectURL(blob),link=document.createElement('a');link.href=url;link.download=files.value.split('/').pop();link.click();setTimeout(()=>URL.revokeObjectURL(url),2000);
  };
  list();return {list,flush,persistent};
}
