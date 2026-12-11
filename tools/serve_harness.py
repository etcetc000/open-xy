"""Read-only localhost server. Exposes preview sources only, never repository inputs."""
import argparse
import json
import socket
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tooling.formats import require
from tooling.machines import machine_at
from tooling.preview import preview_bundle

ALLOWED = {
    '/sdk/browser/controls.mjs': 'sdk/browser/controls.mjs',
    '/sdk/browser/engine.mjs': 'sdk/browser/engine.mjs',
    '/sdk/browser/processor.mjs': 'sdk/browser/processor.mjs',
    '/sdk/browser/send.mjs': 'sdk/browser/send.mjs',
    '/sdk/browser/effect_engine.mjs': 'sdk/browser/effect_engine.mjs',
    '/sdk/browser/effect_processor.mjs': 'sdk/browser/effect_processor.mjs',
    '/harness/effect_processor.mjs': 'harness/effect_processor.mjs',
    '/sdk/browser/display.mjs': 'sdk/browser/display.mjs',
    '/sdk/browser/encoder_activity.mjs': 'sdk/browser/encoder_activity.mjs',
    '/sdk/browser/graphics.mjs': 'sdk/browser/graphics.mjs',
    '/harness/graphics.mjs': 'harness/graphics.mjs',
    '/harness/graphics.css': 'harness/graphics.css',
    '/': 'harness/index.html',
    '/harness/': 'harness/index.html',
    **{f'/harness/{name}': f'harness/{name}' for name in
       ('index.html', 'style.css', 'theme.mjs', 'knobs.mjs', 'audio-activation.mjs', 'audio-output.mjs', 'app.mjs', 'screen.mjs', 'processor.mjs', 'send.mjs', 'artifacts.mjs')},
}
MIME = {'.html': 'text/html', '.css': 'text/css', '.mjs': 'text/javascript'}
# The page asks for it to learn whether a send effect is served; without one, 204 No Content.
EFFECT_MANIFEST = '/effect/manifest.json'

def resolve_public_path(url):
    name = ALLOWED.get(unquote(urlsplit(url).path))
    if name is None:
        return None
    path = ROOT / name
    # Reject symlinks/junctions even when their target happens to be inside the repo.
    if path.resolve() != path.absolute() or not path.is_file():
        return None
    return path

def bundle_is_effect(bundle, prefix):
    """Whether an authenticated bundle previews a send effect (a custom preview never does)."""
    manifest = json.loads(bundle[prefix + 'manifest.json'][1])
    return manifest.get('kind') == 'cpp-browser-preview' and machine_at(manifest['root']).kind == 'effect'


def load_bundles(preview, effect):
    """Authenticated preview artifacts: a synth's under /preview/ and a send effect's under /effect/."""
    files = {}
    if preview:
        files.update(preview_bundle(preview))
        require(not bundle_is_effect(files, '/preview/'),
                '--preview expects a synth, drum kit or player preview; pass an effect preview with --effect')
    if effect:
        bundle = preview_bundle(effect, prefix='/effect/')
        require(bundle_is_effect(bundle, '/effect/'), '--effect expects a send effect preview; pass a synth preview with --preview')
        files.update(bundle)
    return files


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        self.respond(False)

    def do_HEAD(self):
        self.respond(True)

    def respond(self, head):
        name = unquote(urlsplit(self.path).path)
        artifact = self.server.preview.get(name)
        if not artifact and name == EFFECT_MANIFEST:
            self.send_response(204)
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            return
        if artifact:
            content_type, data = artifact
        else:
            path = resolve_public_path(self.path)
            if path is None:
                self.send_error(404)
                return
            content_type, data = MIME[path.suffix] + '; charset=utf-8', path.read_bytes()
        self.send_response(200)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Content-Security-Policy', "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self'; img-src 'self' data:; connect-src 'self'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'")
        self.end_headers()
        if not head:
            self.wfile.write(data)

class PreviewServer(ThreadingHTTPServer):
    allow_reuse_address = False
    # The page loads its modules at once, each on a connection of its own; the default
    # backlog of 5 refuses some of them.
    request_queue_size = 32
    preview = {}

    def server_bind(self):
        if hasattr(socket, 'SO_EXCLUSIVEADDRUSE'):
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        super().server_bind()

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=8917)
    parser.add_argument('--preview', type=Path, help='Fresh C++ preview built by sdk.py preview')
    parser.add_argument('--effect', type=Path, help='Fresh C++ send effect preview, heard after the synth')
    args = parser.parse_args()
    if args.effect and not args.preview:
        parser.error('--effect needs --preview')
    try:
        bundle = load_bundles(args.preview, args.effect)
    except ValueError as error:
        parser.exit(1, f'FAIL: {error}\n')
    try:
        server = PreviewServer(('127.0.0.1', args.port), Handler)
    except OSError as error:
        parser.exit(1, f'Port {args.port} is unavailable ({error.strerror or error}). '
                       f'Stop the other server or pass --port {args.port + 20}.\n')
    server.preview = bundle
    print(f'OP-XY workbench: http://127.0.0.1:{server.server_port}', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
