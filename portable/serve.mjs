import {createServer} from 'node:http';
import {readFile, stat} from 'node:fs/promises';
import {extname, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const root = resolve(fileURLToPath(new URL('..', import.meta.url)));
const port = Number(process.env.PORT || 8135);
const contentTypes = {
  '.html': 'text/html; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.wasm': 'application/wasm',
};

const entry = '/web/sdl-runtime/th95.html';
const publicPaths = new Set([entry, '/web/sdl-runtime/shell.mjs', '/web/sdl-runtime/title.mjs', '/web/artifacts/th95-archive.js', '/web/artifacts/th95-archive.wasm']);

publicPaths.add('/web/sdl-runtime/player-services.mjs');
createServer(async (request, response) => {
  try {
    const path = new URL(request.url, 'http://localhost').pathname;
    if (path === '/') return response.writeHead(302, {Location: entry}).end();
    if (!publicPaths.has(path)) return response.writeHead(404).end('Not found');
    const target = resolve(root, `.${path}`);
    const details = await stat(target);
    if (!details.isFile()) throw new Error('Not a file');
    const body = await readFile(target);
    response.writeHead(200, {
      'Content-Type': contentTypes[extname(target).toLowerCase()] || 'application/octet-stream',
      'Content-Length': body.length,
      'X-Content-Type-Options': 'nosniff',
    });
    response.end(body);
  } catch {
    response.writeHead(404, {'Content-Type': 'text/plain; charset=utf-8'}).end('Not found');
  }
}).listen(port, '127.0.0.1', () => {
  console.log(`TH095 web migration bootstrap: http://127.0.0.1:${port}`);
});
