import { sectionFor } from './layout.js'

const icon = (name) => '<i aria-hidden="true" data-icon="' + name + '"></i>'
const escape = (text) =>
  String(text ?? '')
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
export const percent = (pos) => Math.round((pos?.percentage || 0) * 10) / 10 + '%'

function libraryName(connection) {
  return connection.kind === 'opds' ? 'OPDS' : 'Grimmory'
}

export function connectionPanel({ connection, wifi, shelf }, pairing) {
  if (pairing) return `
    <p>Pairing is open for three minutes. Use a trusted private network. Only the setup page is shared.</p>
    <button id="backPair" class="wide">Cancel pairing</button>`
  if (!connection) return `
    <p>Connect Grimmory to download a shelf and sync your place across devices.</p>
    <button class="wide" id="connect">${icon('plug')}Connect library</button>
    <button class="wide" id="phone">${icon('qr-code')}Set up from phone</button>`

  const grimmory = connection.kind === 'grimmory'
  const choose = grimmory
    ? `<button id="choose" class="wide">${icon('library')}${escape(shelf?.name || 'Choose auto-download shelf')}</button>`
    : ''
  const sync = grimmory ? `<button id="sync">${icon('refresh-cw')}Sync now</button>` : ''
  return `
    <p><strong>${libraryName(connection)} · ${escape(connection.host)}</strong>${escape(connection.username || 'Public catalog')}${wifi ? '' : ' · Offline'}</p>
    ${choose}
    <div class="row">${sync}<button id="disconnect">Disconnect</button></div>`
}

export function positionPanel(book) {
  const status = book.dirty ? 'Pending sync' : book.synced ? 'Synced' : 'On device'
  const anchor = book.position ? `<code>${escape(book.position.cfi)}</code>` : ''
  return `${ribbon(book, book.position)}
    <p><strong>${escape(book.title)}</strong>${percent(book.position)} · ${status}</p>${anchor}`
}

function bar(title) {
  return `<div class="bar"><button id="back" aria-label="Back">${icon('arrow-left')}</button><span>${escape(title)}</span></div>`
}

function row(key, symbol, title, subtitle, trail = 'chevron-right') {
  const detail = subtitle ? `<small>${escape(subtitle)}</small>` : ''
  return `<button class="item" data-action="${key}">
    ${symbol ? icon(symbol) : ''}
    <span><strong class="cut">${escape(title)}</strong>${detail}</span>
    ${icon(trail)}
  </button>`
}

function footer(prev, next, label) {
  return `<div class="foot">
    <button aria-label="Previous list" data-action="before" ${prev ? '' : 'disabled'}>${icon('arrow-left')}</button>
    <span>${escape(label)}</span>
    <button aria-label="Next list" data-action="after" ${next ? '' : 'disabled'}>${icon('arrow-right')}</button>
  </div>`
}

function ribbon(book, position) {
  const progress = Math.max(0, Math.min(100, Number(position?.percentage) || 0))
  const stride = Math.ceil(book.chapters.length / 24)
  const ticks = book.chapters
    .filter((_, n) => n > 0 && n % stride === 0)
    .map((ch) => `<b style="left:${(100 * ch.start) / book.length}%"></b>`)
    .join('')
  return `<div class="ribbon" aria-hidden="true"><span style="width:${progress}%"></span>${ticks}</div>`
}

export function hearth(state) {
  const book = state.books[0]
  const chapter = sectionFor(book, book.position)
  const cover = book.id === 'sample' ? '<img alt="" src="/light.svg">' : icon('book-open-text')
  const source = book.kind === 'grimmory' ? 'Grimmory' : book.kind === 'opds' ? 'OPDS' : 'On device'
  return `
    <div class="day"><span class="overline" id="greeting"></span>
      ${icon(state.wifi ? 'wifi' : 'wifi-off')}<time></time></div>
    <div class="hearth-title"><h2>Hearth</h2>
      <button id="deviceImport" aria-label="Import book">${icon('plus')}</button></div>
    <section class="book-card">
      ${ribbon(book, book.position)}
      <div class="progress-label"><span>${percent(book.position)} complete</span>
        <span class="cut">${escape(book.chapters[chapter].title)}</span></div>
      <button class="hero" data-action="read">
        <span class="cover">${cover}</span>
        <span class="metadata"><strong>${escape(book.title)}</strong>
          <small class="cut">${escape(book.author)}</small>
          <span class="source">${icon('book-open')}${source}</span>
        </span>
      </button>
      <button class="read" data-action="read">${icon('book-open')}${book.position ? 'Continue reading' : 'Start reading'}</button>
    </section>
    <div class="doors">
      ${row('library', 'library', 'My books', state.books.length + ' on device')}
      ${row('browse', 'cloud-download', state.connection ? libraryName(state.connection) + ' library' : 'Connect library', state.connection?.host || 'Grimmory or OPDS')}
    </div>`
}

export function readingPage(reader) {
  const { book, index, number, page, pages } = reader
  const position = reader.position()
  const lines = page.lines.map(({ size, height, y, heading, text }) => {
    const style = `font-size:${size}px;line-height:${height}px;top:${y}px;font-weight:${heading ? 650 : 400}`
    return `<div class="line" style="${style}">${escape(text)}</div>`
  })
  return `
    <div class="reading">
      <button id="back" aria-label="Home">${icon('arrow-left')}</button>
      <span class="cut">${escape(book.title)}</span>
      <button data-action="toc" aria-label="Contents">${icon('list')}</button>
    </div>
    <div class="page">${lines.join('')}</div>
    <button class="tap" aria-label="Previous text page" data-action="prev"></button>
    <button class="tap" aria-label="Next text page" data-action="next"></button>
    <div class="foot reader">
      ${ribbon(book, position)}
      <button data-action="toc" class="cut">§ ${index + 1} / ${book.chapters.length}</button>
      <span>Page ${number + 1} of ${pages.length}</span><span>${percent(position)}</span>
    </div>`
}

export const rowsPerPage = 6

export function bookList(items, start, chapter) {
  const toc = chapter !== undefined
  const rows = items.slice(start, start + rowsPerPage).map((item, i) => {
    const index = start + i
    const detail = toc ? `Section ${index + 1}` : `${item.author || 'Unknown'} · ${percent(item.position)}`
    return row(`pick:${index}`, toc ? '' : 'book-open', item.title, detail, chapter === index ? 'check' : 'chevron-right')
  })
  const label = `${Math.floor(start / rowsPerPage) + 1} / ${Math.ceil(items.length / rowsPerPage)}`
  return bar(toc ? 'Contents' : 'My books') + `<div class="booklist">${rows.join('')}</div>` +
    footer(start > 0, start + rowsPerPage < items.length, label)
}

export function catalogPage(connection, { data, params, offset }, hasPrevious, local) {
  const search = connection.kind === 'grimmory' ? `
    <form id="search">
      <input type="search" placeholder="Search library" aria-label="Search library" value="${escape(params.query)}">
      <button aria-label="Search">${icon('search')}</button>
    </form>` : ''
  const rows = data.items.slice(offset, offset + rowsPerPage).map((item, i) => {
    const action = item.folder ? 'chevron-right' : local(item.id) ? 'check' : 'download'
    return row(`fetch:${offset + i}`, '', item.title, item.author, action)
  })
  const label = data.total == null ? 'Catalog' : `${data.total.toLocaleString()} results`
  const more = data.next || offset + rowsPerPage < data.items.length
  return bar(libraryName(connection)) + search +
    (rows.join('') || '<div class="empty">No primary EPUBs on this page.</div>') +
    footer(offset > 0 || hasPrevious, more, label)
}

export function pairingPage(svg) {
  return `${bar('Set up from phone')}
    <p class="instructions">On the same network, scan this code with your phone camera to connect Grimmory.</p>
    <div class="qr">${svg}</div>
    <div class="foot"><span id="countdown">Expires in 3:00</span><button id="backPairScreen">Cancel</button></div>`
}
