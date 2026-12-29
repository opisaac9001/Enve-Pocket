import { createHash } from 'node:crypto'
import { tags, xml } from './epub.js'

export const digest = (data) => createHash('sha256').update(data).digest('hex').slice(0, 32)
const limit = 64 * 1024 * 1024

async function request(url, headers, body) {
  let res
  try {
    res = await fetch(url, {
      headers,
      signal: AbortSignal.timeout(25000),
      redirect: 'error',
      ...(body && { method: 'POST', body: JSON.stringify(body) }),
    })
  } catch {
    throw Error('Server unreachable. Check its address and network.')
  }
  if (!res.ok) {
    await res.body?.cancel()
    const message = { 401: 'Sign in again.', 403: 'Permission denied.', 404: 'Address or book not found.' }
    throw Object.assign(Error((message[res.status] || 'Server error.') + ' (HTTP ' + res.status + ')'), {
      status: res.status,
    })
  }
  const chunks = []
  let size = 0
  if (res.body)
    for await (const chunk of res.body) {
      size += chunk.length
      if (size > limit) throw Error('Download exceeds 64 MB.')
      chunks.push(chunk)
    }
  return Buffer.concat(chunks)
}

function checkedURL(value, base) {
  const url = new URL(value, base)
  if (
    !/^https?:$/.test(url.protocol) ||
    url.username ||
    url.password ||
    (base && url.origin !== new URL(base).origin)
  )
    throw Error('Use an HTTP(S) URL on the catalog server.')
  url.hash = ''
  return url
}

export async function connect({ kind, url, username, password }) {
  const base = checkedURL(url).href.replace(/\/$/, '')
  if (kind === 'opds') {
    const client = new OPDS(base, username, password)
    await client.list({})
    return client
  }
  const client = new Grimmory(base)
  client.tokens = await client.json('auth/login', { username, password })
  if (!client.tokens?.accessToken) throw Error('Grimmory did not return an access token.')
  const user = await client.json('users/me')
  client.info = {
    kind: 'grimmory',
    host: new URL(base).host,
    username: user.username,
    account: digest(base + '#' + user.id),
  }
  return client
}

function epub(book) {
  const file = book.primaryFile
  if (file?.bookType !== 'EPUB') return null
  return {
    key: String(book.id),
    fileId: file.id,
    title: book.metadata?.title || file.fileName,
    author: book.metadata?.authors?.join(', ') || '',
    position: book.epubProgress ?? null,
  }
}

class Grimmory {
  constructor(base) {
    this.base = base + '/api/v1/'
  }
  async get(path, body) {
    const headers = { 'Content-Type': 'application/json' }
    if (this.tokens) headers.Authorization = 'Bearer ' + this.tokens.accessToken
    try {
      return await request(this.base + path, headers, body)
    } catch (err) {
      if (err.status !== 401 || !this.tokens?.refreshToken) throw err
      this.tokens = JSON.parse(
        await request(
          this.base + 'auth/refresh',
          { 'Content-Type': 'application/json' },
          { refreshToken: this.tokens.refreshToken },
        ),
      )
      headers.Authorization = 'Bearer ' + this.tokens.accessToken
      return request(this.base + path, headers, body)
    }
  }
  async json(path, body) {
    return JSON.parse(await this.get(path, body))
  }
  async list({ query, cursor, shelf }) {
    const params = new URLSearchParams({ size: '6', facet: 'file_type:EPUB' })
    if (query) params.set('query', query)
    if (cursor) params.set('cursor', cursor)
    if (shelf) params.append('facet', 'shelf:' + shelf)
    const data = await this.json('books/page?' + params)
    const next = data.links?.find((link) => link.rel === 'next')
    return {
      items: data.content.map(epub).filter(Boolean),
      total: data.page.totalElements,
      next: next && new URL(next.href, this.base).searchParams.get('cursor'),
    }
  }
  async book(key) {
    if (!/^\d+$/.test(key)) throw Error('Invalid book ID.')
    const book = epub(await this.json('books/' + key))
    if (!book) throw Error('Only primary EPUB files are supported.')
    return book
  }
  download(key) {
    return this.get('books/' + key + '/download')
  }
  async save(book, pos) {
    await this.get('books/progress', {
      bookId: Number(book.key),
      fileProgress: {
        bookFileId: book.fileId,
        positionData: pos.cfi,
        positionHref: pos.href,
        progressPercent: pos.percentage,
        contentSourceProgressPercent: pos.chapterPercent,
      },
    })
  }
}

class OPDS {
  constructor(base, username, password) {
    this.base = base
    this.headers = username
      ? { Authorization: 'Basic ' + Buffer.from(username + ':' + password).toString('base64') }
      : {}
    this.info = { kind: 'opds', host: new URL(base).host, username, account: digest(base + '#' + username) }
    this.downloads = new Map()
  }
  async list({ cursor }) {
    const url = checkedURL(cursor || this.base, this.base)
    const doc = xml((await request(url, this.headers)).toString())
    if (doc.documentElement.localName !== 'feed') throw Error('Expected an OPDS 1.x Atom feed.')
    const resolve = (link) => checkedURL(link.getAttribute('href'), url).href
    const items = []
    for (const entry of tags(doc, 'entry')) {
      const links = tags(entry, 'link')
      const file = links.find((l) => l.getAttribute('type') === 'application/epub+zip')
      const link = file || links.find((l) => l.getAttribute('type')?.includes('atom+xml'))
      if (!link) continue
      let key
      try {
        key = resolve(link)
      } catch {
        continue
      }
      const item = {
        key,
        title: tags(entry, 'title')[0]?.textContent,
        author: tags(entry, 'name')[0]?.textContent,
        folder: !file,
      }
      if (file) this.downloads.set(key, item)
      items.push(item)
    }
    const next = Array.from(doc.documentElement.childNodes).find(
      (n) => n.localName === 'link' && n.getAttribute('rel') === 'next',
    )
    return { items, next: next && resolve(next) }
  }
  book(key) {
    const item = this.downloads.get(key)
    if (!item) throw Error('Refresh the catalog.')
    return item
  }
  download(key) {
    return request(checkedURL(key, this.base), this.headers)
  }
}

export function fingerprint(pos) {
  return pos?.cfi || (pos ? String(pos.percentage) : '')
}

export async function syncBook(client, book, choice, expected) {
  const remote = await client.book(book.key)
  if (remote.fileId !== book.fileId) throw Error('The server EPUB changed. Download the new edition.')
  const current = fingerprint(remote.position)
  const same = current === fingerprint(book.position)
  if (book.dirty && !same && book.baseline !== current && (!choice || expected !== current))
    return { conflict: true, remote: remote.position, expected: current }
  if (book.dirty && !same && choice !== 'remote') {
    await client.save(remote, book.position)
    book.baseline = fingerprint(book.position)
  } else {
    book.position = remote.position
    book.baseline = current
  }
  book.dirty = false
  book.synced = Date.now()
  return { position: book.position }
}
