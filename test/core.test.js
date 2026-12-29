import { test } from 'node:test'
import assert from 'node:assert/strict'
import { sample } from '../sample.js'
import { parseEpub, parseText } from '../epub.js'
import { sectionFor, pageFor, paginate } from '../public/layout.js'
import { syncBook } from '../catalog.js'

test('EPUB spine and CFI anchors round-trip through reflow', async () => {
  const book = await parseEpub(sample())
  assert.equal(book.chapters.length, 3)
  const chapter = book.chapters[1]
  const pages = paginate(chapter.blocks, 25, (s, size) => s.length * size * 0.5)
  assert.equal(pages[0].cfi, 'epubcfi(/6/4!/4/2/1:0)')
  assert(pages.length > 1)
  for (const [i, page] of pages.entries()) {
    assert.equal(sectionFor(book, page), 1)
    assert.equal(pageFor(pages, chapter, book, page), i)
    const bigger = paginate(chapter.blocks, 36, (s, size) => s.length * size * 0.5)
    const n = pageFor(bigger, chapter, book, page)
    assert(bigger[n].offset <= page.offset && (!bigger[n + 1] || bigger[n + 1].offset > page.offset))
  }
})

test('Grimmory range resumes at the first visible character including dotted IDs', () => {
  const pages = [{ paths: new Map([['/6/8!/4/2/20/1', 250]]), offset: 0 }, { offset: 400 }, { offset: 600 }]
  const pos = { cfi: 'epubcfi(/6/8[ch.2]!/4/2[pgepubid00004],/20/1:207,/30/3:346)', percentage: 90 }
  const chapter = { prefix: '/6/8!', start: 0 }
  assert.equal(pageFor(pages, chapter, { length: 1000 }, pos), 1)
})

test('invalid files fail without rendering active content', async () => {
  await assert.rejects(parseEpub(Buffer.from('not a zip')))
  assert.throws(() => parseText(Buffer.from([255, 0]), 'bad.txt'))
})

test('long words fit and emoji pairs stay intact', () => {
  const text = '😀'.repeat(200)
  const book = parseText(Buffer.from(text), 'emoji.txt')
  const pages = paginate(book.chapters[0].blocks, 32, (s) => s.length * 15)
  const lines = pages.flatMap((p) => p.lines.map((l) => l.text))
  assert.equal(lines.join(''), text)
  assert(lines.every((l) => l.length <= 28 && l.isWellFormed()))
})

test('conflict resolution rechecks server and preserves an offline change on error', async () => {
  const book = { fileId: 12, baseline: 'old', dirty: true, position: { cfi: 'local' } }
  let current = 'remote'
  const client = {
    book: async () => ({ fileId: 12, position: { cfi: current } }),
    save: async () => {
      throw Error('offline')
    },
  }
  const conflict = await syncBook(client, book)
  assert(conflict.conflict)
  current = 'newer'
  assert((await syncBook(client, book, 'local', conflict.expected)).conflict)
  await assert.rejects(syncBook(client, book, 'local', 'newer'), /offline/)
  assert.equal(book.dirty, true)
  await syncBook(client, book, 'remote', 'newer')
  assert.equal(book.position.cfi, 'newer')
  assert.equal(book.dirty, false)
})

test('never push to a different edition or turn a remote pull into an upload', async () => {
  const client = { book: async () => ({ fileId: 2, position: { cfi: 'new' } }), save: () => assert.fail() }
  const book = { fileId: 1, dirty: true }
  await assert.rejects(syncBook(client, book), /changed/)
  await syncBook(client, { fileId: 2, dirty: false })
})
