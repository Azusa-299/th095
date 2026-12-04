import {titleController} from './title.mjs';
import {setupFiles,soundHost} from './player-services.mjs';
const status = document.querySelector('#status');
const filePicker = document.querySelector('#archive-file');
const entries = document.querySelector('#entries');
const splash = document.querySelector('#splash');

const formatBytes = (value) => new Intl.NumberFormat().format(value);

function renderEntries(module) {
  let logo = null;
  const count = module._th95_web_entry_count();
  const table = document.createElement('table');
  const head = document.createElement('thead');
  head.innerHTML = '<tr><th>名称</th><th>解压大小</th><th>压缩大小</th><th>操作</th></tr>';
  const body = document.createElement('tbody');

  for (let index = 0; index < count; index += 1) {
    const row = document.createElement('tr');
    const name = module.UTF8ToString(module._th95_web_entry_name(index));
    const size = module._th95_web_entry_size(index);
    const compressedSize = module._th95_web_entry_compressed_size(index);
    if (name.toLowerCase() === 'th08logo.jpg') logo = {index, size};
    const nameCell = document.createElement('td');
    const sizeCell = document.createElement('td');
    const compressedCell = document.createElement('td');
    const actionCell = document.createElement('td');
    const downloadButton = document.createElement('button');

    nameCell.textContent = name;
    sizeCell.className = 'number';
    sizeCell.textContent = formatBytes(size);
    compressedCell.className = 'number';
    compressedCell.textContent = formatBytes(compressedSize);
    downloadButton.type = 'button';
    downloadButton.textContent = '解压并下载';
    downloadButton.disabled = size === 0;
    downloadButton.addEventListener('click', () => downloadEntry(module, index, name, size, downloadButton));
    actionCell.append(downloadButton);
    row.append(nameCell, sizeCell, compressedCell, actionCell);
    body.append(row);
  }

  table.append(head, body);
  entries.replaceChildren(table);
  status.textContent = `归档已读取：${formatBytes(count)} 个资源。`;
  return logo;
}

function extractBytes(module, index, size) {
  if (!size || size > 64 * 1024 * 1024) throw new Error('资源大小超出网页预览限制');
  const pointer = module._malloc(size);
  if (!pointer) throw new Error('WebAssembly 内存分配失败');
  try {
    const decoded = module._th95_web_extract_entry(index, pointer, size);
    if (decoded !== size) throw new Error(`资源解压失败（${decoded} / ${size} 字节）`);
    return module.HEAPU8.slice(pointer, pointer + size);
  } finally {
    module._free(pointer);
  }
}

function downloadEntry(module, index, name, size, button) {
  if (size === 0) return;

  button.disabled = true;
  status.textContent = `正在解压 ${name}…`;
  try {
    const bytes = extractBytes(module, index, size);
    const blob = new Blob([bytes], {type: 'application/octet-stream'});
    const downloadUrl = URL.createObjectURL(blob);
    const anchor = document.createElement('a');
    anchor.href = downloadUrl;
    anchor.download = name.split(/[\\/]/).pop() || 'th095-resource.bin';
    anchor.click();
    setTimeout(() => URL.revokeObjectURL(downloadUrl), 1000);
    status.textContent = `已解压并导出：${name}（${formatBytes(bytes.length)} 字节）。`;
  } catch (error) {
    status.textContent = `解压失败：${error.message}`;
  } finally {
    button.disabled = false;
  }
}

let module;
let title;
try {
  const {default: createModule} = await import('../artifacts/th95-archive.js');
  module = await createModule({
    canvas: document.querySelector('#title-screen'),
    locateFile: (path) => new URL("../artifacts/" + path, import.meta.url).href,
  });
  const report=text=>{document.querySelector('#service-status').textContent=text;};
  module.sound=soundHost(report);
  module.saveFiles=await setupFiles(module,report);
  document.querySelector('#bgm-file').onchange=event=>module.sound.file(event.target.files[0]);
  document.addEventListener('visibilitychange',()=>module.sound.visibility());
  title = titleController(module,splash,status);
  status.textContent = '就绪。选择原版 DAT 归档以读取资源目录。';
  filePicker.disabled = false;
} catch (error) {
  status.textContent = `WebAssembly 初始化失败：${error.message}`;
}

filePicker.addEventListener('change', async () => {
  const file = filePicker.files?.[0];
  if (!file || !module) return;

  status.textContent = `正在读取 ${file.name}…`;
  entries.replaceChildren();
  filePicker.disabled = true;
  title.reset();
  splash.hidden = true;

  try {
    const bytes = new Uint8Array(await file.arrayBuffer());
    const pointer = module._malloc(bytes.length);
    if (!pointer) throw new Error('WebAssembly 内存分配失败');
    try {
      module.HEAPU8.set(bytes, pointer);
      if (!module._th95_web_open_archive(pointer, bytes.length)) {
        throw new Error('归档格式无效或目录损坏');
      }
    } finally {
      module._free(pointer);
    }

    const logo = renderEntries(module);
    if (logo) {
      try {
        const bitmap = await createImageBitmap(new Blob([extractBytes(module, logo.index, logo.size)], {type:'image/jpeg'}));
        try {
          if (bitmap.width !== 640 || bitmap.height !== 480) throw new Error('启动图尺寸不符');
          splash.querySelector('canvas').getContext('2d').drawImage(bitmap, 0, 0);
          splash.hidden = false;
          splash.dataset.ready = 'true';
        } finally { bitmap.close(); }
      } catch (error) { status.textContent += ` 启动图预览失败：${error.message}`; }
    }
    title.ready();
  } catch (error) {
    status.textContent = `读取失败：${error.message}`;
    entries.replaceChildren();
  } finally {
    filePicker.disabled = false;
  }
});
