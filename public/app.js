import {
  bookList, catalogPage, connectionPanel, hearth, pairingPage, percent, positionPanel, readingPage, rowsPerPage,
} from './views.js'
import { Reader } from './reader.js'

const $ = (id) => document.getElementById(id)
const screen = $('screen')
const fonts = [20, 23, 25, 28, 32, 36]
const local = (id) => state.books.find((b) => b.id === id)
let state, reader, pairTimer, timer
let view = 'home'
let offset = 0
let catalog = []
let busy = false

function resize() {
  const scale = Math.min(
    1,
    (document.querySelector('.stage').clientWidth - 54) / 536,
    Math.max(0.48, (innerHeight - 158) / 884),
  )
  document.documentElement.style.setProperty('--scale', scale)
}

function icons() {
  document
    .querySelectorAll('i[data-icon]')
    .forEach((i) => i.style.setProperty('--icon', 'url(/icons/' + i.dataset.icon + '.svg)'))
}

function message(text, delay = 4200) {
  clearTimeout(timer)
  $('message').hidden = !text
  $('message').textContent = text
  if (delay) timer = setTimeout(() => ($('message').hidden = true), delay)
}

async function run(fn) {
  if (busy) return
  busy = true
  try {
    await fn()
  } catch (e) {
    message(e.message, 7000)
  } finally {
    busy = false
    controls()
    icons()
  }
}

async function rpc(path, data = {}) {
  const response = await fetch('/' + path, {
    method: 'POST',
    headers: { 'x-pocket': '1' },
    body: data instanceof File ? data : JSON.stringify(data),
  })
  const result = await response.json()
  if (!response.ok) throw Error(result.error)
  return result
}

async function refresh() {
  state = await rpc('state')
  if (reader) reader.book = local(reader.book.id)
}

function controls() {
  if (!state) return
  $('wifi').setAttribute('aria-checked', state.wifi)
  $('font').textContent = state.font
  $('smaller').disabled = view === 'pair' || state.font === fonts[0]
  $('larger').disabled = view === 'pair' || state.font === fonts.at(-1)
  $('prev').disabled = !reader || (!reader.index && !reader.number)
  $('next').disabled = !reader || reader.isEnd
  $('import').disabled = $('wifi').disabled = view === 'pair'
  $('connection').innerHTML = connectionPanel(state, view === 'pair')
  $('position').innerHTML = positionPanel(reader?.book || state.books[0])
}

function updateTime() {
  const clock = screen.querySelector('time')
  if (!clock) return
  const now = new Date()
  const hour = now.getHours()
  let part = 'night'
  if (hour < 5) part = 'late night'
  else if (hour < 12) part = 'morning'
  else if (hour < 17) part = 'afternoon'
  else if (hour < 22) part = 'evening'
  $('greeting').textContent = now.toLocaleDateString('en', { weekday: 'long' }) + ' ' + part
  clock.textContent = now.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' })
}

function home() {
  view = 'home'
  reader = null
  catalog = []
  screen.innerHTML = hearth(state)
  updateTime()
  controls()
  icons()
}

function paint() {
  view = 'read'
  screen.innerHTML = readingPage(reader)
  controls()
  icons()
}

function list(type, start = 0) {
  view = type
  offset = start
  screen.innerHTML = type === 'toc'
    ? bookList(reader.book.chapters, start, reader.index)
    : bookList(state.books, start)
  icons()
}

async function save() {
  const position = reader.position()
  state = await rpc('position', { id: reader.book.id, position })
  reader.book = local(reader.book.id)
  paint()
}

async function turn(delta) {
  if (view !== 'read') return
  if (await reader.turn(delta, state.font)) await save()
  else message(delta > 0 ? 'End of book' : 'Beginning of book')
}

async function changeSize(delta) {
  if (view === 'pair') return
  const font = fonts[fonts.indexOf(state.font) + delta]
  if (!font) return
  state = await rpc('font', { font })
  if (reader) {
    await reader.load(font, reader.book.position || reader.position())
    paint()
  }
}

async function openBook(id) {
  if (reader?.book.dirty && state.wifi && state.connection && !(await syncOne(reader.book.id))) return
  const book = local(id)
  if (book.kind === 'grimmory' && state.wifi && state.connection) {
    try {
      if (!(await syncOne(id))) return
    } catch {
      message('Sync unavailable. Opening the local copy.')
    }
  }
  state = await rpc('opened', { id })
  const next = new Reader(local(id), rpc)
  await next.load(state.font)
  reader = next
  paint()
}

async function back() {
  if (view === 'pair') {
    clearInterval(pairTimer)
    state = await rpc('cancel')
    home()
    if (state.connection) await afterConnect()
    return
  }
  if (view === 'toc') return paint()
  if (view === 'catalog' && catalog.length > 1) {
    catalog.pop()
    return showCatalog()
  }
  if (view === 'read' && reader.book.dirty && state.wifi && state.connection) {
    try {
      if (!(await syncOne(reader.book.id))) return
    } catch (e) {
      message('Saved locally. ' + e.message)
    }
  }
  home()
}

async function browse(params = {}, reset = false) {
  if (!state.connection) return setup()
  const data = await rpc('list', params)
  if (reset) catalog = []
  catalog.push({ params, data, offset: 0 })
  showCatalog()
}

function showCatalog() {
  view = 'catalog'
  screen.innerHTML = catalogPage(state.connection, catalog.at(-1), catalog.length > 1, local)
  if (state.connection.kind === 'grimmory')
    $('search').onsubmit = (e) => {
      e.preventDefault()
      run(() => browse({ query: e.target.elements[0].value }, true))
    }
  icons()
}

async function pageList(delta) {
  if (view !== 'catalog') return list(view, offset + delta * rowsPerPage)
  const current = catalog.at(-1)
  if (delta < 0 && !current.offset) return back()
  if (delta > 0 && current.offset + rowsPerPage >= current.data.items.length)
    return browse({ ...current.params, cursor: current.data.next })
  current.offset += delta * rowsPerPage
  showCatalog()
}

async function fetchBook(index) {
  const item = catalog.at(-1).data.items[index]
  if (item.folder) return browse({ cursor: item.key })
  if (!local(item.id)) {
    message('Downloading ' + item.title + '…', 0)
    await rpc('download', { key: item.key })
    await refresh()
    message('')
  }
  await openBook(item.id)
}

async function selectShelf() {
  const shelves = await rpc('shelves')
  if (!$('choose')) return
  const select = document.createElement('select')
  select.id = 'selection'
  select.setAttribute('aria-label', 'Auto-download shelf')
  select.add(new Option('No automatic downloads', ''))
  for (const [index, shelf] of shelves.entries()) {
    const label = Number.isInteger(shelf.bookCount) ? `${shelf.name} (${shelf.bookCount})` : shelf.name
    select.add(new Option(label, String(index), false, state.shelf?.id === shelf.id))
  }
  $('choose').replaceWith(select)
  select.onchange = (event) =>
    run(async () => {
      const shelf = shelves[event.target.value] || null
      state = await rpc('shelf', { shelf })
      if (shelf) await syncAll()
    })
  select.focus()
}

async function syncOne(id) {
  let result = await rpc('sync', { id })
  if (result.conflict) {
    const b = local(id)
    $('difference').textContent = b.title + ' changed here and on Grimmory. Which place should both keep?'
    $('theirs').textContent = 'Grimmory · ' + percent(result.remote)
    $('mine').textContent = 'This device · ' + percent(b.position)
    const dialog = $('conflict')
    dialog.returnValue = ''
    const choice = await new Promise((done) => {
      dialog.onclose = () => done(dialog.returnValue)
      $('mine').onclick = () => dialog.close('local')
      $('theirs').onclick = () => dialog.close('remote')
      dialog.showModal()
    })
    if (!choice) return false
    result = await rpc('sync', { id, choice, expected: result.expected })
    if (result.conflict) throw Error('Grimmory changed again. Retry sync.')
  }
  await refresh()
  if (reader?.book.id === id) {
    await reader.load(state.font)
    paint()
  }
  return true
}

async function syncAll() {
  if (!state.wifi) throw Error('Turn Wi-Fi on to sync.')
  message('Syncing with Grimmory…', 0)
  let downloaded = 0,
    failed = 0
  try {
    if (state.shelf) {
      let cursor
      do {
        const page = await rpc('list', { shelf: state.shelf.id, cursor })
        for (const item of page.items) {
          if (local(item.id)) continue
          message('Downloading ' + item.title + '…', 0)
          try {
            await rpc('download', { key: item.key })
            downloaded++
          } catch {
            failed++
          }
        }
        cursor = page.next
      } while (cursor)
      await refresh()
    }
    const books = state.books.filter((b) => b.kind === 'grimmory')
    for (const book of books) {
      message('Syncing ' + book.title + '…', 0)
      try {
        if (!(await syncOne(book.id))) {
          message('Kept both positions.')
          return
        }
      } catch {
        failed++
      }
    }
    message(
      failed
        ? 'Sync incomplete · ' + failed + ' failed. Open a book or retry sync.'
        : 'Synced ' + books.length + ' · Downloaded ' + downloaded,
    )
  } finally {
    await refresh()
    if (view === 'home') home()
    if (view === 'library') list('library')
  }
}

async function phone() {
  if (reader) await back()
  if (reader) return message('Close your book before pairing.')
  const { svg, expiresAt } = await rpc('pair')
  view = 'pair'
  screen.innerHTML = pairingPage(svg)
  pairTimer = setInterval(async () => {
    if (busy) return
    const remaining = Math.max(0, Math.ceil((expiresAt - Date.now()) / 1000))
    $('countdown').textContent =
      'Expires in ' + Math.floor(remaining / 60) + ':' + String(remaining % 60).padStart(2, '0')
    try {
      const updated = await rpc('state')
      if (view !== 'pair' || busy) return
      if (updated.connection || !remaining) {
        clearInterval(pairTimer)
        state = updated
        home()
        if (updated.connection) run(afterConnect)
        else message('Pairing expired. Start again for a new code.')
      }
    } catch {
      clearInterval(pairTimer)
      message('Simulator disconnected. Reload to retry.')
    }
  }, 1000)
}

function setup() {
  if (!state.wifi) throw Error('Turn Wi-Fi on to connect.')
  $('login').querySelector('.error').textContent = ''
  $('setup').showModal()
}
$('kind').onchange = () => {
  const grimmory = $('kind').value === 'grimmory'
  $('address').textContent = grimmory ? 'Server URL' : 'Catalog URL'
  $('login').elements.username.required = $('login').elements.password.required = grimmory
  $('note').textContent = grimmory
    ? 'Use your Grimmory login. Pocket shelf EPUBs download automatically. Reading progress syncs both ways. Sign in again after restarting.'
    : 'Credentials are optional. Same-server EPUB downloads only. Reading progress stays local.'
}
$('kind').onchange()
$('login').onsubmit = (e) => {
  e.preventDefault()
  run(async () => {
    const form = e.target
    form.querySelector('.error').textContent = 'Connecting…'
    try {
      state = await rpc('connect', Object.fromEntries(new FormData(form)))
      form.elements.password.value = ''
      $('setup').close()
      home()
    } catch (e) {
      form.querySelector('.error').textContent = e.message
      return
    }
    await afterConnect()
  })
}

async function afterConnect() {
  if (state.connection.kind === 'grimmory') {
    if (state.shelf === undefined) {
      const shelf = (await rpc('shelves')).find((s) => s.name === 'Pocket')
      if (shelf) state = await rpc('shelf', { shelf })
    }
    await syncAll()
  }
}
$('file').onchange = () =>
  run(async () => {
    const file = $('file').files[0]
    if (!file) return
    $('file').value = ''
    const { id } = await rpc('import?name=' + encodeURIComponent(file.name), file)
    await refresh()
    await openBook(id)
  })
document.onclick = (event) => {
  const button = event.target.closest('button')
  if (!button || button.disabled) return
  if (button.classList.contains('close')) return button.closest('dialog').close('')
  const [key, n] = (button.dataset.action || button.id).split(':')
  if (key === 'choose') {
    if (!busy) selectShelf().catch((e) => message(e.message))
    return
  }
  const actions = {
    back,
    backPair: back,
    backPairScreen: back,
    phone,
    read: () => openBook(state.books[0].id),
    library: () => list('library'),
    toc: () => list('toc', Math.floor(reader.index / rowsPerPage) * rowsPerPage),
    pick: async () => {
      if (view === 'library') return openBook(state.books[n].id)
      await reader.load(state.font, null, Number(n))
      await save()
    },
    before: () => pageList(-1),
    after: () => pageList(1),
    browse: () => browse({}, true),
    fetch: () => fetchBook(n),
    next: () => turn(1),
    prev: () => turn(-1),
    sidePrev: () => turn(-1),
    sideNext: () => turn(1),
    smaller: () => changeSize(-1),
    larger: () => changeSize(1),
    import: () => $('file').click(),
    deviceImport: () => $('file').click(),
    connect: setup,
    disconnect: async () => {
      state = await rpc('disconnect')
      home()
    },
    sync: syncAll,
    wifi: async () => {
      state = await rpc('wifi', { wifi: !state.wifi })
      if (view === 'home') home()
      if (state.wifi && state.connection?.kind === 'grimmory') await syncAll()
    },
  }
  if (Object.hasOwn(actions, key)) run(actions[key])
}
document.onkeydown = (e) => {
  if (document.querySelector('dialog[open]') || e.target.matches('input,select') || e.metaKey || e.ctrlKey)
    return
  if (e.key === 'Escape') return run(back)
  if (view === 'read' && ['ArrowLeft', 'ArrowRight'].includes(e.key)) {
    e.preventDefault()
    run(() => turn(e.key === 'ArrowLeft' ? -1 : 1))
  }
}

resize()
window.onresize = resize
setInterval(updateTime, 15000)
await Promise.all([document.fonts.load('400 25px Serif'), document.fonts.load('650 31px Serif'), refresh()])
home()
if (state.wifi && state.connection?.kind === 'grimmory') run(syncAll)
