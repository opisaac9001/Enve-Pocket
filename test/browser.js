import { chromium } from 'playwright'
import jsQR from 'jsqr'
import { PNG } from 'pngjs'
import assert from 'node:assert/strict'
import { mkdtempSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { createServer } from 'node:http'
import { start } from '../server.js'
import { sample } from '../sample.js'

const dir = mkdtempSync(join(tmpdir(), 'pocket-ui-'))
let position = null
const catalog = createServer(async (req, res) => {
  const path = req.url.split('?')[0]
  if (path === '/feed')
    return res.end(
      '<feed xmlns="http://www.w3.org/2005/Atom"><entry><title>Offline story</title><link type="application/epub+zip" href="/download"/></entry></feed>',
    )
  if (path.endsWith('/download')) return res.end(sample())
  const book = {
    id: 8,
    primaryFile: { id: 27, bookType: 'EPUB' },
    metadata: { title: 'The Last Light' },
    epubProgress: position,
  }
  const routes = {
    '/api/v1/auth/login': { accessToken: 'fixture' },
    '/api/v1/users/me': { id: 1, username: 'tester' },
    '/api/v1/shelves': [
      { name: 'Pocket', id: 3, bookCount: 1 },
      { name: 'Fiction & <Friends>', id: 4 },
    ],
    '/api/v1/books/page': { content: [book], page: { totalElements: 1 } },
    '/api/v1/books/8': book,
  }
  if (path === '/api/v1/books/progress') {
    let data = ''
    for await (const chunk of req) data += chunk
    const { fileProgress: f } = JSON.parse(data)
    assert.equal(f.bookFileId, 27)
    position = { cfi: f.positionData, href: f.positionHref, percentage: f.progressPercent }
    return res.writeHead(204).end()
  }
  if (!routes[path]) return res.writeHead(404).end()
  res.end(JSON.stringify(routes[path]))
})
await new Promise((done) => catalog.listen(0, '127.0.0.1', done))
const base = 'http://127.0.0.1:' + catalog.address().port
const server = await start({ port: 0, dir, pairIP: '127.0.0.1' })
const url = 'http://127.0.0.1:' + server.address().port
const browser = await chromium.launch({ channel: 'chrome' })
const p = await browser.newPage({ viewport: { width: 1280, height: 820 } })
const errors = []
p.on('pageerror', (e) => errors.push(e.message))
p.setDefaultTimeout(6000)
const waitForText = (selector, content) =>
  p.waitForFunction(([s, t]) => document.querySelector(s)?.textContent.includes(t), [selector, content])
const click = (sel) => p.locator(sel).first().click()
async function checkEink() {
  const { width, height, data } = PNG.sync.read(await p.locator('#screen').screenshot())
  const shades = new Set()
  // Skip the rounded corners where the physical bezel shows through.
  for (let y = 10; y < height - 10; y++) {
    for (let x = 10; x < width - 10; x++) {
      const i = (y * width + x) * 4
      assert(data[i] === data[i + 1] && data[i] === data[i + 2], 'Color leaked onto the E Ink display')
      shades.add(data[i])
    }
  }
  assert(shades.size >= 2 && shades.size <= 4, 'Expected two to four grayscale levels')
}
const background = () => p.locator('body').evaluate((el) => getComputedStyle(el).backgroundColor)
try {
  await p.emulateMedia({ colorScheme: 'light' })
  await p.goto(url)
  await p.waitForSelector('.read')
  assert.equal(await background(), 'rgb(246, 222, 170)')
  await checkEink()
  await p.emulateMedia({ colorScheme: 'dark' })
  assert.equal(await background(), 'rgb(45, 35, 34)')
  await click('button[data-mode=paper]')
  await p.selectOption('#palette', 'classic')
  assert.equal(await background(), 'rgb(247, 242, 233)')
  await click('button[data-mode=ink]')
  await p.emulateMedia({ colorScheme: 'light' })
  await p.reload()
  await p.waitForSelector('.read')
  assert.equal(await background(), 'rgb(12, 10, 9)')
  assert.equal(await p.inputValue('#palette'), 'classic')
  await checkEink()
  await click('.read')
  await waitForText('.page', 'four in the afternoon')
  assert.deepEqual(await p.locator('#screen').evaluate((el) => [el.offsetWidth, el.offsetHeight]), [480, 800])
  await p.keyboard.press('ArrowRight')
  await p.waitForSelector('code')
  const anchor = await p.innerText('code')
  await checkEink()
  await click('button[data-mode=system]')
  await p.selectOption('#palette', 'parchment')
  assert.equal(await p.innerText('code'), anchor)
  assert.equal(await background(), 'rgb(246, 222, 170)')
  console.log('Passed Hearth palettes, persistence, system color changes and monochrome pixels')
  await click('#larger')
  await waitForText('#font', '28')
  assert.equal(await p.innerText('code'), anchor)
  await p.reload()
  await click('.read')
  await p.waitForSelector('.page')
  assert.equal(await p.innerText('code'), anchor)
  await click('[aria-label=Contents]')
  await click('[data-action="pick:1"]')
  await waitForText('.page', 'North Head')
  await p.keyboard.press('Escape')
  await p.waitForSelector('.hero')
  await p.setInputFiles('#file', {
    name: 'Small.txt',
    mimeType: 'text/plain',
    buffer: Buffer.from('A small book. <script>bad()</script>'),
  })
  await waitForText('.page', 'A small book.')
  assert.equal(await p.locator('#screen script').count(), 0)
  await click('#back')
  await p.setInputFiles('#file', { name: 'Story.epub', mimeType: 'application/epub+zip', buffer: sample() })
  await waitForText('.page', 'four in the afternoon')
  await click('#back')
  console.log('Passed EPUB, TXT, pagination, reflow, contents, reload and local import')
  await click('#phone')
  const png = PNG.sync.read(await p.locator('.qr').screenshot())
  const qr = jsQR(new Uint8ClampedArray(png.data), png.width, png.height)
  assert(qr, 'Cannot decode the displayed QR')
  const phone = await browser.newPage({
    viewport: { width: 390, height: 844 },
    isMobile: true,
    hasTouch: true,
  })
  phone.setDefaultTimeout(6000)
  phone.on('pageerror', (e) => errors.push(e.message))
  await phone.emulateMedia({ colorScheme: 'dark' })
  await phone.goto(qr.data)
  assert.equal(
    await phone.locator('body').evaluate((el) => getComputedStyle(el).backgroundColor),
    'rgb(45, 35, 34)',
  )
  assert(!phone.url().includes('#'))
  for (const [key, value] of Object.entries({ url: base, username: 'tester', password: 'demo' }))
    await phone.fill('[name=' + key + ']', value)
  await phone.click('button')
  await phone.waitForSelector('h1:text("Connected")')
  await assert.rejects(fetch(qr.data))
  await waitForText('#message', 'Downloaded 1')
  assert.equal(await p.innerText('#choose'), 'Pocket')
  await click('#choose')
  await p.waitForSelector('#selection')
  assert.equal(await p.inputValue('#selection'), '0')
  assert.deepEqual(await p.locator('#selection option').allTextContents(), [
    'No automatic downloads',
    'Pocket (1)',
    'Fiction & <Friends>',
  ])
  await p.selectOption('#selection', '')
  await waitForText('#choose', 'Choose auto-download shelf')
  console.log('Passed phone QR decode, one-use setup and automatic shelf download')
  await click('[data-action=browse]')
  await click('[data-action="fetch:0"]')
  await p.waitForSelector('.page')
  await click('#wifi')
  await p.waitForSelector('#wifi[aria-checked=false]')
  await click('#next')
  await waitForText('#position', 'Pending sync')
  assert.equal(position, null)
  const remote = { cfi: 'epubcfi(/6/4!/4/4/1:10)', href: 'chapter2.xhtml', percentage: 42 }
  position = remote
  await click('#wifi')
  await p.waitForSelector('#conflict[open]')
  assert.equal(position, remote)
  await click('#theirs')
  await waitForText('.page', 'North Head')
  await waitForText('code', remote.cfi)
  await click('#next')
  await waitForText('#position', 'Pending sync')
  const local = await p.innerText('code')
  await click('#back')
  await p.waitForSelector('.hero')
  assert.equal(position.cfi, local)
  await click('#disconnect')
  await click('#connect')
  await p.selectOption('#kind', 'opds')
  await p.fill('[name=url]', base + '/feed')
  await p.getByRole('button', { name: 'Connect', exact: true }).click()
  await waitForText('#screen', 'OPDS library')
  await click('[data-action=browse]')
  await waitForText('#screen', 'Offline story')
  await checkEink()
  await click('[data-action="fetch:0"]')
  await waitForText('.page', 'four in the afternoon')
  assert.deepEqual(errors, [])
  console.log('Passed offline conflict, remote choice, upload on close and OPDS download')
} catch (error) {
  console.error(await p.innerText('body'), errors)
  throw error
} finally {
  await browser.close()
  server.close()
  catalog.close()
  rmSync(dir, { recursive: true, force: true })
}
