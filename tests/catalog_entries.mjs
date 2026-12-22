import {readdirSync, readFileSync} from 'node:fs';

export function machineEntries() {
  const folder = new URL('../catalog/machines/', import.meta.url);
  return readdirSync(folder, {withFileTypes: true})
    .filter(file => !(file.isFile() && ['.DS_Store', 'Thumbs.db'].includes(file.name)))
    .map(file => {
      if (!file.isFile() || !file.name.endsWith('.json')) throw new Error(`Invalid catalog file: ${file.name}`);
      return JSON.parse(readFileSync(new URL(file.name, folder), 'utf8'));
    });
}
