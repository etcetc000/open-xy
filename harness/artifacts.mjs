// A served preview's artifacts, each checked against its manifest before use. prefix is
// where the server keeps the bundle: '/preview/' for the synth, '/effect/' for a send effect.
export async function sha256(bytes) {
  return Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes)), byte => byte.toString(16).padStart(2, '0')).join('');
}

// The compiled engine module and its digest.
export async function loadEngine(prefix, expected) {
  const response = await fetch(prefix + 'engine.wasm');
  if (!response.ok) throw new Error('Compiled preview is unavailable.');
  const bytes = await response.arrayBuffer();
  const digest = await sha256(bytes);
  if (digest !== expected) throw new Error('Preview identity mismatch.');
  return { module: await WebAssembly.compile(bytes), digest };
}

// The page's artwork, with its grayscale variant when the manifest declares one: the choice
// sdk/browser/graphics.mjs selectArtwork reads.
export async function loadArtwork(prefix, graphics) {
  const paths = [prefix + 'panel.svg', ...(graphics.grayscale_sha256 ? [prefix + 'panel.grayscale.svg'] : [])];
  const responses = await Promise.all(paths.map(path => fetch(path)));
  if (responses.some(response => !response.ok)) throw new Error('Artwork is unavailable.');
  const [artwork, grayscale] = await Promise.all(responses.map(response => response.arrayBuffer()));
  if (await sha256(artwork) !== graphics.asset_sha256) throw new Error('Artwork identity mismatch.');
  if (grayscale && await sha256(grayscale) !== graphics.grayscale_sha256) throw new Error('Grayscale artwork identity mismatch.');
  const choice = { artwork: new TextDecoder().decode(artwork), preview: { graphics } };
  if (grayscale) choice.grayscaleArtwork = new TextDecoder().decode(grayscale);
  return choice;
}
