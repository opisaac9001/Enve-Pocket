import { chromium } from 'playwright'
import { readFileSync, writeFileSync } from 'node:fs'
import { sample } from '../sample.js'

const browser = await chromium.launch({ channel: 'chrome' })
try {
  const page = await browser.newPage()
  const faces = ['source-serif-4', 'inter'].map((name) =>
    readFileSync(
      '../node_modules/@fontsource-variable/' + name + '/files/' + name + '-latin-wght-normal.woff2',
    ).toString('base64'),
  )
  const data = await page.evaluate(async (faces) => {
    for (const [index, src] of faces.entries()) {
      const face = await new FontFace('Pocket' + index, 'url(data:font/woff2;base64,' + src + ')', {
        weight: '100 900',
      }).load()
      document.fonts.add(face)
    }
    const c = document.createElement('canvas')
    c.width = 64
    c.height = 56
    const ctx = c.getContext('2d', { willReadFrequently: true })
    return [
      [0, 26, 450],
      [0, 36, 700],
      [1, 18, 600],
    ].map(([face, size, weight]) => {
      ctx.font = weight + ' ' + size + 'px Pocket' + face
      const bytes = [],
        glyphs = []
      for (let code = 32; code < 256; code++) {
        const text = String.fromCharCode(code)
        const m = ctx.measureText(text)
        const width = Math.max(1, Math.ceil(m.actualBoundingBoxLeft + m.actualBoundingBoxRight))
        const left = Math.floor(4 - m.actualBoundingBoxLeft)
        ctx.clearRect(0, 0, c.width, c.height)
        ctx.fillText(text, 4, size)
        const pixels = ctx.getImageData(left, 0, width, size + 10).data
        glyphs.push([bytes.length, width, left - 4, Math.round(m.width)])
        for (let i = 3; i < pixels.length; i += 32) {
          let value = 0
          for (let j = 0; j < 8; j++) if (pixels[i + j * 4] >= 110) value |= 128 >> j
          bytes.push(value)
        }
      }
      return { glyphs, bytes, height: size + 10 }
    })
  }, faces)
  let output = ''
  for (const [i, font] of data.entries()) {
    output += 'static constexpr uint8_t bits' + i + '[]={' + font.bytes.join(',') + '};\n'
    output +=
      'static constexpr Glyph glyphs' +
      i +
      '[]={' +
      font.glyphs.map((g) => '{' + g.join(',') + '}').join(',') +
      '};\n'
  }
  output +=
    'static constexpr Font fonts[]={' +
    data.map((f, i) => '{glyphs' + i + ',bits' + i + ',' + f.height + '}').join(',') +
    '};\n'
  const cover = await page.evaluate(async (src) => {
    const img = new Image()
    img.src = 'data:image/svg+xml;base64,' + src
    await img.decode()
    const canvas = document.createElement('canvas')
    canvas.width = 132
    canvas.height = 190
    const ctx = canvas.getContext('2d')
    ctx.drawImage(img, 0, 0, 132, 190)
    const pixels = ctx.getImageData(0, 0, 132, 190).data
    const bytes = []
    for (let i = 0; i < pixels.length; i += 32) {
      let value = 0
      for (let j = 0; j < 8; j++) if (pixels[i + j * 4] < 145) value |= 128 >> j
      bytes.push(value)
    }
    return bytes
  }, readFileSync('../public/light.svg').toString('base64'))
  output += 'static constexpr uint8_t jacket[]={' + cover.join(',') + '};\n'
  writeFileSync('generated/fonts.inc', output)
  writeFileSync('generated/sample.epub', sample())
  writeFileSync('generated/miniz_export.h', '#pragma once\n#define MINIZ_EXPORT\n')
} finally {
  await browser.close()
}
