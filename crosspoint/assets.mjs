import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { PNG } from 'pngjs'
import { sample } from '../sample.js'

const { width, height, data } = PNG.sync.read(readFileSync(new URL('mark.png', import.meta.url)))
if (width !== 200 || height !== 200) throw new Error('Expected a 200 × 200 logo')
const pixels = Buffer.alloc(width * height / 8)
for (let i = 0; i < width * height; i++) {
  if (data[4 * i] < 128) pixels[i >> 3] |= 128 >> (i & 7)
}
mkdirSync(new URL('build/', import.meta.url), { recursive: true })
writeFileSync(new URL('build/mark.raw', import.meta.url), pixels)
writeFileSync(new URL('build/sample.epub', import.meta.url), sample())
