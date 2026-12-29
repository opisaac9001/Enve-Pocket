import { fromBufferPromise } from 'yauzl'
import { DOMParser } from '@xmldom/xmldom'
import { dirname, join } from 'node:path/posix'
import { buffer } from 'node:stream/consumers'

export function xml(source) {
  if (/<!ENTITY/i.test(source)) throw Error('XML entity declarations are unsupported.')
  return new DOMParser({
    onError(level) {
      if (level !== 'warning') throw Error('Invalid XML')
    },
  }).parseFromString(source.replaceAll('&nbsp;', '&#160;'), 'application/xml')
}

export const tags = (node, name) => Array.from(node.getElementsByTagNameNS('*', name))
const children = (node) => Array.from(node.childNodes).filter((c) => c.nodeType === 1)
const step = (element) => (children(element.parentNode).indexOf(element) + 1) * 2

function extract(doc, prefix) {
  const body = tags(doc, 'body')[0]
  if (!body) return []
  const blocks = []
  let runs = []
  function flush(heading) {
    if (runs.some((r) => r.text.trim())) blocks.push({ heading, runs })
    runs = []
  }
  function walk(node, path, heading, depth) {
    if (depth > 100) throw Error('Chapter nesting is too deep.')
    let index = 0,
      offset = 0
    for (const c of Array.from(node.childNodes)) {
      if (c.nodeType === 3 || c.nodeType === 4) {
        runs.push({ text: c.data, path: path + '/' + (index + 1), offset })
        offset += c.data.length
      } else if (c.nodeType === 1) {
        index += 2
        offset = 0
        const name = c.localName.toLowerCase()
        if (/^(script|style|svg|audio|video|noscript|iframe|math)$/.test(name) || c.hasAttribute('hidden'))
          continue
        const title = /^h[1-6]$/.test(name)
        const block =
          title ||
          /^(address|article|aside|blockquote|br|div|figcaption|header|hr|li|p|pre|section|tr)$/.test(name)
        if (block) flush(heading)
        walk(c, path + '/' + index, title || heading, depth + 1)
        if (block) flush(title || heading)
      }
    }
  }
  walk(body, prefix + '/' + step(body), false, 0)
  flush(false)
  return blocks
}

export async function parseEpub(bytes) {
  const zip = await fromBufferPromise(bytes)
  const entries = new Map()
  let remaining = 32 * 1024 * 1024
  async function read(name) {
    const entry = entries.get(name)
    if (!entry || entry.isEncrypted()) throw Error('Missing or encrypted EPUB content.')
    remaining -= entry.uncompressedSize
    if (remaining < 0 || entry.uncompressedSize > 6 * 1024 * 1024)
      throw Error('EPUB text exceeds simulator limits.')
    return xml((await buffer(await zip.openReadStreamPromise(entry))).toString('utf8'))
  }
  try {
    if (zip.entryCount > 15000) throw Error('Too many EPUB entries.')
    for await (const entry of zip.eachEntry()) entries.set(entry.fileName, entry)
    const container = await read('META-INF/container.xml')
    const opf = tags(container, 'rootfile')[0]?.getAttribute('full-path')
    const pkg = await read(opf)
    const spine = tags(pkg, 'spine')[0]
    const items = new Map(tags(pkg, 'item').map((i) => [i.getAttribute('id'), i]))
    const chapters = []
    let length = 0
    for (const [i, ref] of children(spine).entries()) {
      const item = items.get(ref.getAttribute('idref'))
      if (!item || !/html/.test(item.getAttribute('media-type')) || ref.getAttribute('linear') === 'no')
        continue
      const href = join(dirname(opf), decodeURIComponent(item.getAttribute('href').split('#')[0]))
      const doc = await read(href)
      const prefix = '/' + step(spine) + '/' + (2 * i + 2) + '!'
      const blocks = extract(doc, prefix)
      if (!blocks.length) continue
      const size = blocks.reduce((n, b) => n + b.runs.reduce((s, r) => s + r.text.length, 0), 0)
      const title =
        blocks
          .find((b) => b.heading)
          ?.runs.map((r) => r.text)
          .join('') || tags(doc, 'title')[0]?.textContent
      chapters.push({
        href,
        prefix,
        blocks,
        start: length,
        size,
        title: title?.trim().replace(/\s+/g, ' ').slice(0, 120) || 'Section ' + (i + 1),
      })
      length += size
    }
    if (!length) throw Error('No readable text in this EPUB.')
    return {
      title: tags(pkg, 'title')[0]?.textContent.trim() || 'Untitled',
      author: tags(pkg, 'creator')
        .map((a) => a.textContent.trim())
        .join(', '),
      length,
      chapters,
    }
  } finally {
    zip.close()
  }
}

export function parseText(bytes, name) {
  const text = new TextDecoder('utf-8', { fatal: true }).decode(bytes)
  if (!text.trim() || text.includes('\0')) throw Error('Choose a UTF-8 text file.')
  const blocks = text
    .split(/\r?\n/)
    .filter((line) => line.trim())
    .map((line, i) => ({
      heading: false,
      runs: [{ text: line, path: '/6/2!/4/' + (i * 2 + 2) + '/1', offset: 0 }],
    }))
  return {
    title: name.replace(/\.txt$/i, ''),
    author: 'Plain text',
    length: text.length,
    chapters: [{ title: name, href: name, prefix: '/6/2!', start: 0, size: text.length, blocks }],
  }
}
