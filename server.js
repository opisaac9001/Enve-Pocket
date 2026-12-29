import { createServer } from 'node:http'
import { readFileSync, writeFileSync, mkdirSync, renameSync, existsSync } from 'node:fs'
import { join, extname, dirname, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { connect, digest, syncBook, fingerprint } from './catalog.js'
import { parseEpub, parseText } from './epub.js'
import { pair } from './pairing.js'
import { sample } from './sample.js'

const root = dirname(fileURLToPath(import.meta.url))
const types = {
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.css': 'text/css',
  '.svg': 'image/svg+xml',
  '.woff2': 'font/woff2',
}
function asset(path) {
  if (path === '/') path = '/index.html'
  if (path.startsWith('/phone.')) return
  if (/^\/[a-z-]+\.(js|html|css|svg)$/.test(path)) return join(root, 'public', path)
  if (/^\/icons\/[a-z0-9-]+\.svg$/.test(path)) return join(root, 'node_modules/lucide-static', path)
  const font = path.match(/^\/(inter|source-serif-4)\.woff2$/)?.[1]
  if (font)
    return join(root, 'node_modules/@fontsource-variable', font, 'files', font + '-latin-wght-normal.woff2')
}

export async function start({ dir = join(root, '.data'), port = 4317, pairIP } = {}) {
  mkdirSync(dir, { recursive: true, mode: 0o700 })
  const index = join(dir, 'library.json')
  const library = existsSync(index)
    ? JSON.parse(readFileSync(index))
    : { books: [], font: 25, wifi: true, shelves: {} }
  let client, pairing
  const persist = () => {
    writeFileSync(index + '.tmp', JSON.stringify(library), { mode: 0o600 })
    renameSync(index + '.tmp', index)
  }
  function add(id, content, extra = {}) {
    const folder = join(dir, id)
    mkdirSync(folder, { recursive: true })
    const chapters = content.chapters.map(({ blocks, ...meta }, i) => {
      writeFileSync(join(folder, i + '.json'), JSON.stringify(blocks))
      return meta
    })
    const book = {
      id,
      title: content.title,
      author: content.author,
      chapters,
      length: content.length,
      opened: 0,
      ...extra,
    }
    library.books.unshift(book)
    persist()
    return book
  }
  if (!library.books.length) add('sample', await parseEpub(sample()))

  function connected(session) {
    client = session
    library.lastAccount = client.info.account
    persist()
  }
  function state() {
    const account = client?.info.account
    return {
      books: library.books
        .filter((b) => !b.account || b.account === account || (!client && b.account === library.lastAccount))
        .map(({ key, baseline, ...book }) => book)
        .sort((a, b) => b.opened - a.opened),
      font: library.font,
      wifi: library.wifi,
      connection: client?.info,
      shelf: library.shelves[account],
    }
  }
  const bookId = (item) => digest(JSON.stringify([client.info.account, item.key, item.fileId]))
  async function download(key) {
    const item = await client.book(key)
    const id = bookId(item)
    if (!library.books.some((b) => b.id === id)) {
      const content = await parseEpub(await client.download(key))
      add(id, content, {
        account: client.info.account,
        kind: client.info.kind,
        ...(client.info.kind === 'grimmory' && {
          key,
          fileId: item.fileId,
          position: item.position,
          baseline: fingerprint(item.position),
        }),
      })
    }
    return id
  }
  async function action(path, data) {
    const book = library.books.find(
      (b) => b.id === data.id && (!b.account || b.account === library.lastAccount),
    )
    switch (path) {
      case 'state':
        return state()
      case 'import': {
        const { name, bytes } = data
        const id = digest(bytes)
        if (!library.books.some((b) => b.id === id)) {
          if (!/\.(epub|txt)$/i.test(name)) throw Error('Choose an EPUB or TXT file.')
          add(id, /\.txt$/i.test(name) ? parseText(bytes, name) : await parseEpub(bytes))
        }
        return { id }
      }
      case 'chapter':
        if (!book || !Number.isInteger(data.index) || !book.chapters[data.index])
          throw Error('Section not found.')
        return JSON.parse(readFileSync(join(dir, book.id, data.index + '.json')))
      case 'opened':
        book.opened = Date.now()
        break
      case 'position':
        if (
          typeof data.position?.cfi !== 'string' ||
          !(data.position.percentage >= 0 && data.position.percentage <= 100)
        )
          throw Error('Invalid position.')
        book.position = data.position
        book.dirty = book.kind === 'grimmory' && book.baseline !== fingerprint(data.position)
        break
      case 'font':
        if (![20, 23, 25, 28, 32, 36].includes(data.font)) throw Error('Invalid font size.')
        library.font = data.font
        break
      case 'wifi':
        library.wifi = !!data.wifi
        break
      case 'pair':
        if (client || !library.wifi) throw Error('Turn on Wi-Fi and disconnect the active library first.')
        pairing?.close()
        pairing = await pair(connected, pairIP)
        return { svg: pairing.svg, expiresAt: pairing.expiresAt }
      case 'cancel':
        pairing?.close()
        break
      case 'disconnect':
        client = undefined
        delete library.lastAccount
        break
      default: {
        if (!library.wifi) throw Error('Wi-Fi is off. Changes are saved locally.')
        if (path === 'connect') {
          pairing?.close()
          connected(await connect(data))
          break
        }
        if (!client) throw Error('Connect a library first.')
        const account = client.info.account
        if (path === 'list') {
          const page = await client.list(data)
          return { ...page, items: page.items.map((i) => ({ ...i, id: bookId(i) })) }
        }
        if (path === 'download') return { id: await download(data.key) }
        if (client.info.kind !== 'grimmory') throw Error('Requires Grimmory.')
        if (path === 'shelves')
          return (await client.json('shelves')).map(({ id, name, bookCount }) => ({ id, name, bookCount }))
        if (path === 'shelf') {
          library.shelves[account] = data.shelf || null
          break
        }
        if (path === 'sync' && book?.account === account) {
          const result = await syncBook(client, book, data.choice, data.expected)
          persist()
          return result
        }
        throw Error('Book or account unavailable.')
      }
    }
    persist()
    return state()
  }

  let pending = Promise.resolve()
  const server = createServer(async (req, res) => {
    const host = '127.0.0.1:' + server.address().port
    res.setHeader('Cache-Control', 'no-store')
    res.setHeader(
      'Content-Security-Policy',
      "default-src 'self'; style-src 'self' 'unsafe-inline'; object-src 'none'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",
    )
    res.setHeader('X-Content-Type-Options', 'nosniff')
    if (req.headers.host !== host || (req.headers.origin && req.headers.origin !== 'http://' + host))
      return res.writeHead(403).end()
    const url = new URL(req.url, 'http://' + host)
    if (req.method === 'GET') {
      const file = asset(url.pathname)
      if (!file || !existsSync(file)) return res.writeHead(404).end()
      res.setHeader('Content-Type', types[extname(file)])
      return res.end(readFileSync(file))
    }
    if (req.method !== 'POST' || req.headers['x-pocket'] !== '1') return res.writeHead(403).end()
    res.setHeader('Content-Type', 'application/json')
    try {
      const path = url.pathname.slice(1)
      const chunks = []
      let size = 0
      for await (const chunk of req) {
        size += chunk.length
        if (size > (path === 'import' ? 64 * 1024 * 1024 : 65536)) throw Error('File or request too large.')
        chunks.push(chunk)
      }
      const bytes = Buffer.concat(chunks)
      const data = path === 'import' ? { name: url.searchParams.get('name'), bytes } : JSON.parse(bytes)
      const result = pending.then(() => action(path, data))
      pending = result.catch(() => {})
      res.end(JSON.stringify(await result))
    } catch (err) {
      const message =
        err.code || err instanceof SyntaxError || err instanceof TypeError
          ? 'Unable to read file or server response.'
          : err.message
      res.writeHead(400).end(JSON.stringify({ error: message }))
    }
  })
  server.on('close', () => pairing?.close())
  await new Promise((done, fail) => server.once('error', fail).listen(port, '127.0.0.1', done))
  return server
}

if (resolve(process.argv[1] || '') === fileURLToPath(import.meta.url)) {
  const server = await start({ port: Number(process.env.PORT || 4317) })
  console.log('Enve Pocket  http://127.0.0.1:' + server.address().port)
}
