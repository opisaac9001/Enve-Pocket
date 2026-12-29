import assert from 'node:assert/strict'
import { createServer } from 'node:http'
import { once } from 'node:events'
import { mkdtemp, readFile, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { fileURLToPath } from 'node:url'
import { join } from 'node:path'
import { spawn } from 'node:child_process'
import { createInterface } from 'node:readline'

const dir = await mkdtemp(join(tmpdir(), 'pocket-sync-'))
const file = await readFile(new URL('../generated/sample.epub', import.meta.url))
const book = { id: 17, primaryFile: { id: 71, bookType: 'EPUB' }, epubProgress: null }
const rejected = [401, 403, 429, 404, 503, 200]
let failShelves = true
let lookups = 0,
  downloads = 0,
  uploads = 0,
  refreshes = 0
const server = createServer(async (req, res) => {
  const url = new URL(req.url, 'http://localhost')
  const path = url.pathname.replace('/test/api/v1/', '')
  let input = ''
  for await (const part of req) input += part
  const send = (obj) => res.writeHead(200, { 'Content-Type': 'application/json' }).end(JSON.stringify(obj))
  if (path === 'auth/login') {
    if (rejected.length) return res.writeHead(rejected.shift()).end('No tokens')
    return send({ accessToken: 'one', refreshToken: 'a' })
  }
  if (path === 'auth/refresh') {
    assert.equal(JSON.parse(input).refreshToken, 'a')
    refreshes++
    return send({ accessToken: 'two', refreshToken: 'b' })
  }
  assert.equal(req.headers.authorization, refreshes ? 'Bearer two' : 'Bearer one')
  if (path === 'users/me') return send({ id: 9 })
  if (path === 'shelves') {
    if (failShelves) {
      failShelves = false
      return res.writeHead(503).end()
    }
    lookups++
    return send([
      { id: 17, name: 'Pocket', bookCount: 3 },
      { id: 33, name: lookups === 1 ? 'Café & Stories' : 'Renamed', bookCount: 1 },
      { id: 55, name: lookups === 1 ? 'Different' : 'Café & Stories' },
    ])
  }
  if (path === 'books/page') {
    assert.deepEqual(url.searchParams.getAll('facet'), ['file_type:EPUB', 'shelf:33'])
    if (!url.searchParams.has('cursor'))
      return send({ content: [], links: [{ rel: 'next', href: '?cursor=p%2B2' }] })
    assert.equal(url.searchParams.get('cursor'), 'p+2')
    return send({ content: [book], links: [] })
  }
  if (path === 'books/17/download') {
    downloads++
    return res.end(file)
  }
  if (path === 'books/17') return send(book)
  assert.equal(path, 'books/progress')
  const { bookId, fileProgress } = JSON.parse(input)
  assert.equal(bookId, 17)
  assert.equal(fileProgress.bookFileId, 71)
  book.epubProgress = {
    cfi: fileProgress.positionData,
    href: fileProgress.positionHref,
    percentage: fileProgress.progressPercent,
  }
  uploads++
  res.writeHead(204).end()
})
try {
  server.listen(0, '127.0.0.1')
  await once(server, 'listening')
  const child = spawn(fileURLToPath(new URL('../generated/host/grimmory', import.meta.url)), [dir], {
    env: { ...process.env, POCKET_TEST_REFRESH: '1', POCKET_TEST_LOGIN: '1' },
    stdio: ['pipe', 'pipe', 'inherit'],
  })
  const closed = once(child, 'close')
  const send = (data) => child.stdin.write(data + '\n')
  send(
    JSON.stringify({
      username: 'pocketlab',
      password: 'mock',
      ssid: 'Test',
      wifiKey: 'test-only',
      url: 'http://127.0.0.1:' + server.address().port + '/test',
      shelf: 'Café & Stories',
      allowHttp: true,
    }),
  )
  for await (const line of createInterface({ input: child.stdout })) {
    if (line.startsWith('uploaded ')) {
      assert.equal(line.slice(9), book.epubProgress.cfi)
      book.epubProgress.cfi = 'epubcfi(/6/2[chapter.1]!/4,/2/1:0,/2/1:1)'
      send('next')
    }
    if (line === 'pulled') {
      book.epubProgress.cfi = 'epubcfi(/6/2!/4/2/1:1)'
      send('conflict')
    }
    if (line.startsWith('Waiting for refresh')) send('refresh')
  }
  assert.equal((await closed)[0], 0)
  assert.equal(rejected.length, 0)
  assert.equal(failShelves, false)
  console.log('Native sign-in rejections, invalid responses and post-login errors passed')
  assert.deepEqual([downloads, uploads, refreshes], [1, 1, 1])
  assert.equal(book.epubProgress.cfi, 'epubcfi(/6/2!/4/2/1:1)')
  console.log('Native shelf pagination, download, upload, resume, conflict and refresh passed')
} finally {
  server.close()
  await rm(dir, { recursive: true, force: true })
}
