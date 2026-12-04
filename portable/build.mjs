import {spawn} from 'node:child_process';
import {existsSync, mkdirSync, readFileSync, writeFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const root = resolve(fileURLToPath(new URL('..', import.meta.url)));
const sdk = resolve(process.env.EMSDK || resolve(root, 'tools/emsdk'));
const emcc = resolve(sdk, 'install/emscripten/emcc.py');
const outputDirectory = resolve(root, 'web/artifacts');
const output = resolve(outputDirectory, 'th95-archive.js');

if (!existsSync(emcc)) {
  throw new Error(`Emscripten compiler not found: ${emcc}. Set EMSDK to the SDK directory.`);
}

mkdirSync(outputDirectory, {recursive: true});

const exportedFunctions = [
  '_malloc',
  '_free',
  '_th95_web_open_archive',
  '_th95_web_close_archive',
  '_th95_web_entry_count',
  '_th95_web_entry_name',
  '_th95_web_entry_size',
  '_th95_web_entry_compressed_size',
  '_th95_web_extract_entry',
  '_th95_title_start', '_th95_title_tick', '_th95_title_draw', '_th95_title_stop',
  '_th95_mission_start', '_th95_mission_tick', '_th95_mission_selected', '_th95_preview_x',
  '_th95_level_status','_th95_reset_profile','_th95_title_mode','_th95_input_config','_th95_load_profile',
];

const args = [
  emcc,
  '-std=c++17',
  '-O2',
  '-Isrc',
  '-Iweb/cpp/sdl', '-sUSE_SDL=3', '-sMIN_WEBGL_VERSION=2', '-sMAX_WEBGL_VERSION=2',
  'web/cpp/sdl/GraphicsHost.cpp', 'web/cpp/sdl/TitleHost.cpp', 'src/formats/anm.cpp',
  'web/cpp/sdl/TextHost.cpp', 'web/cpp/sdl/MissionHost.cpp',
  'web/cpp/sdl/WorldHost.cpp','web/cpp/sdl/AudioHost.cpp',
  ...['mission','bestshot','score','ecl','replay','config','music_cmt'].map(name => `src/formats/${name}.cpp`),
  ...['title','help','option','music_room','mission_select','level_profile','scene_table','level_sim','level_sim_actor','level_sim_vm',
      'level_sim_tick','level_sim_laser','level_sim_photo','level_world','level_load','level_render',
      'level_update','level_replay','level_photo'].map(name => `src/scenes/${name}.cpp`),
  'web/cpp/archive_web.cpp',
  'src/archive.cpp',
  'src/crypto.cpp',
  'src/lzss.cpp',
  'src/log.cpp',
  '-sMODULARIZE=1',
  '-sEXPORT_ES6=1',
  '-sDEFAULT_TO_CXX=1',
  '-sEXPORT_NAME=createTh95ArchiveModule',
  '-sENVIRONMENT=web',
  '-sALLOW_MEMORY_GROWTH=1',
  '-sSTACK_SIZE=2097152',
  '-sSTACK_OVERFLOW_CHECK=2',
  '-sMAXIMUM_MEMORY=1073741824',
  `-sEXPORTED_FUNCTIONS=${JSON.stringify(exportedFunctions)}`,
  '-lidbfs.js','-sEXPORTED_RUNTIME_METHODS=["UTF8ToString","HEAPU8","FS","IDBFS"]',
  '-o',
  output,
];

const env = {
  ...process.env,
  EMSDK: sdk,
  EM_CONFIG: process.env.EM_CONFIG || resolve(sdk, '.emscripten'),
};

await new Promise((resolvePromise, reject) => {
  const compiler = spawn(process.env.TH_PYTHON || 'python', args, {
    cwd: root,
    env,
    stdio: 'inherit',
    windowsHide: true,
  });
  compiler.on('error', reject);
  compiler.on('exit', (code) => {
    if (code === 0) resolvePromise();
    else reject(new Error(`Emscripten exited with code ${code}`));
  });
});

const metadata = {
  output: 'web/artifacts/th95-archive.js',
  wasm: 'web/artifacts/th95-archive.wasm',
  emscripten: readFileSync(resolve(sdk, 'install/emscripten/emscripten-version.txt'), 'utf8').trim(),
};
writeFileSync(resolve(outputDirectory, 'build.json'), `${JSON.stringify(metadata, null, 2)}\n`);
console.log(`Built ${output}`);
