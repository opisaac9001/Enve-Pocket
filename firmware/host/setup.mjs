import { fileURLToPath } from 'node:url'
import { chromium } from 'playwright'
import { readFileSync } from 'node:fs'
import assert from 'node:assert/strict'
import jsQR from 'jsqr'

const dir = new URL('../generated/host/', import.meta.url)
for (const [name, expected] of [
  ['join', 'WIFI:T:WPA;S:Enve-Pocket-ABCD;P:ABCD2345ABCDEFGH;;'],
  ['web', 'http://192.168.4.1/'],
]) {
  const contents = readFileSync(new URL(name + '.pbm', dir))
  const bytes = contents.subarray((-480 * 800) / 8)
  const pixels = new Uint8ClampedArray(480 * 800 * 4)
  for (let i = 0; i < pixels.length; i += 4) {
    const ink = bytes[i >> 5] & (128 >> ((i >> 2) & 7))
    pixels.fill(ink ? 0 : 255, i, i + 3)
    pixels[i + 3] = 255
  }
  assert.equal(jsQR(pixels, 480, 800)?.data, expected)
}
console.log('Both monochrome QR payloads decoded')
let html = readFileSync(new URL('../main/setup.html', import.meta.url), 'utf8')
if (process.argv.includes('--crosspoint')) {
  const companion = readFileSync(new URL('../../crosspoint/companion.html', import.meta.url), 'utf8')
  html = html.replace('<main>', '<main>\n' + companion)
}
const browser = await chromium.launch({ channel: 'chrome' })
try {
  const context = await browser.newContext({
    viewport: { width: 390, height: 844 },
    isMobile: true,
    hasTouch: true,
  })
  const page = await context.newPage()
  const errors = []
  page.on('pageerror', (e) => errors.push(e.message))
  let requests = 0,
    ticket,
    lookups = 0,
    status = 0,
    shelves = [
      { id: 5, name: 'Pocket', bookCount: 1 },
      { id: 26, name: 'Tales <b>& Books', bookCount: 2 },
    ],
    current = 0
  const ssid = 'Café & Home <2.4>'
  let scans = 0
  let mode = 'normal'
  let expectedSSID = ssid
  await page.route('**/*', async (route) => {
    const req = route.request()
    const url = new URL(req.url())
    if (url.pathname === '/favicon.ico') return route.abort()
    if (url.origin === 'http://192.168.4.1' && url.pathname === '/networks') {
      assert.equal(req.method(), 'GET')
      scans++
      if (mode === 'error') return route.fulfill({ status: 500 })
      if (mode === 'empty') return route.fulfill({ json: [] })
      return route.fulfill({ json: url.search === '?refresh=1' ? ['New network', ssid] : [ssid, 'Guest'] })
    }
    if (url.origin !== 'http://192.168.4.1') throw Error('External resource')
    if (url.pathname === '/linked') return route.fulfill({ json: true })
    if (req.method() === 'GET' && url.pathname === '/')
      return route.fulfill({
        contentType: 'text/html',
        body: html,
      })
    assert.equal(req.headers().origin, 'http://192.168.4.1')
    assert.equal(req.headers()['x-pocket'], '1')
    const data = req.postDataJSON()
    if (url.pathname === '/shelves') {
      if (!data.saved) {
        assert.equal(data.ssid, expectedSSID)
        assert.ok(data.allowHttp)
        assert.equal(data.wifiKey, 'mock only')
        assert.equal(data.shelf, undefined)
      } else assert.deepEqual(Object.keys(data).sort(), ['saved', 'ticket'])
      assert.match(data.ticket, /^[0-9a-f]{32}$/)
      ticket = data.ticket
      lookups++
      status = 0
      return route.fulfill({ status: 202, body: 'Connecting' })
    }
    assert.equal(data.ticket, ticket)
    if (url.pathname === '/shelves/status') {
      assert.deepEqual(Object.keys(data), ['ticket'])
      if (lookups === 1)
        return route.fulfill({
          status: 400,
          body: 'Wi-Fi authentication failed. Check your home Wi-Fi password. Grimmory sign-in was not checked.',
        })
      if (lookups === 2)
        return route.fulfill({
          status: 400,
          body: 'Wi-Fi connected, but the IP address is in use. Reserve a different address for enve-pocket in your router. Grimmory sign-in was not checked.',
        })
      if (lookups === 3)
        return route.fulfill({
          status: 400,
          body: 'Grimmory rejected the username or password. Check both and try again.',
        })
      if (lookups === 4 && !status++) return route.abort()
      if (lookups === 4 && status === 2)
        return route.fulfill({ status: 202, body: 'Signing in to Grimmory…' })
      if (lookups === 4 && status === 3)
        return route.fulfill({ status: 202, body: 'Signed in to Grimmory. Loading shelves…' })
      return route.fulfill({ json: { shelves, selected: current } })
    }
    assert.equal(url.pathname, '/')
    assert.deepEqual(data, { ticket, shelfId: 26 })
    requests++
    return route.fulfill({ body: 'Received' })
  })
  await page.goto('http://192.168.4.1/')
  const picker = page.locator('#networks')
  const manual = page.locator('#connection [name=ssid]')
  const submit = page.locator('#connection button[type=submit]')
  const rescan = page.getByRole('button', { name: 'Rescan' })
  await page.getByText('Choose your home Wi-Fi', { exact: false }).waitFor()
  assert.equal(await picker.inputValue(), '')
  assert.deepEqual(await picker.locator('option').allTextContents(), [
    'Choose a network',
    ssid,
    'Guest',
    'Other network…',
  ])
  assert.equal(await manual.isVisible(), false)
  await picker.selectOption(ssid)
  await page.screenshot({ path: fileURLToPath(new URL('setup.png', dir)), fullPage: true })
  for (const [name, value] of Object.entries({
    wifiKey: 'mock only',
    url: 'http://example.test',
    username: 'user',
    password: 'mock',
  })) {
    await page.locator('#connection [name="' + name + '"]').fill(value)
  }
  await rescan.click()
  await picker.locator('option', { hasText: 'New network' }).waitFor({ state: 'attached' })
  assert.equal(await picker.inputValue(), ssid)
  assert.equal(await page.locator('#connection [name=wifiKey]').inputValue(), 'mock only')
  assert.equal(await page.locator('#connection [name=username]').inputValue(), 'user')
  assert.equal(scans, 2)
  mode = 'error'
  await rescan.click()
  await page.getByText('Scan failed.', { exact: false }).waitFor()
  assert.equal(await picker.inputValue(), ssid)
  await submit.click()
  assert.equal(requests, 0)
  await page.locator('#connection [name="allowHttp"]').check()
  await submit.click()
  const verified = page.locator('.verified')
  await page.getByText(/Grimmory sign-in was not checked/).waitFor()
  assert.ok(await verified.isHidden())
  await submit.click()
  await page.getByText(/IP address is in use/).waitFor()
  assert.ok(await verified.isHidden())
  assert.equal(await picker.inputValue(), ssid)
  assert.equal(await page.locator('#connection [name=wifiKey]').inputValue(), 'mock only')
  await page.screenshot({ path: fileURLToPath(new URL('conflict.png', dir)) })
  await submit.click()
  await page.getByText(/rejected the username or password/).waitFor()
  assert.ok(await verified.isHidden())
  assert.ok(await page.locator('#error:focus').isVisible())
  assert.equal(await page.locator('#connection [name=username]').inputValue(), 'user')
  assert.equal(await picker.inputValue(), ssid)
  assert.equal(requests, 0)
  await page.screenshot({ path: fileURLToPath(new URL('rejected.png', dir)) })
  await page.locator('#connection [name=password]').fill('corrected')
  await submit.click()
  await page.getByText('Joining home Wi-Fi…').waitFor()
  await page.getByText('Signing in to Grimmory…').waitFor()
  await page.getByText('Signed in to Grimmory. Loading shelves…').waitFor()
  const shelf = page.locator('#shelf')
  await shelf.waitFor()
  assert.equal(await verified.innerText(), '✓ Signed in to Grimmory')
  assert.ok(await verified.isVisible())
  assert.equal(await page.locator('#error').textContent(), '')
  assert.equal(requests, 0)
  assert.equal(await shelf.inputValue(), '5')
  assert.deepEqual(await shelf.locator('option').allTextContents(), [
    'Choose a shelf',
    'Pocket  ·  1 book',
    'Tales <b>& Books  ·  2 books',
  ])
  await shelf.selectOption('26')
  await page.screenshot({ path: fileURLToPath(new URL('shelves.png', dir)), fullPage: true })
  const confirm = page.getByRole('button', { name: 'Connect and sync' })
  await confirm.click()
  await page.getByText('Shelf selected').waitFor()
  assert.equal(requests, 1)
  for (mode of ['error', 'empty']) {
    await page.goto('http://192.168.4.1/')
    await manual.waitFor()
    await manual.fill('Hidden network')
    mode = 'normal'
    await rescan.click()
    await picker.locator('option', { hasText: 'New network' }).waitFor({ state: 'attached' })
    assert.ok(await manual.isVisible())
    assert.equal(await manual.inputValue(), 'Hidden network')
    await picker.selectOption(ssid)
    assert.equal(await manual.isVisible(), false)
    await picker.selectOption({ label: 'Other network…' })
    assert.ok(await manual.isVisible())
  }
  expectedSSID = 'Hidden network'
  for (const [name, value] of Object.entries({
    wifiKey: 'mock only',
    url: 'http://example.test',
    username: 'user',
    password: 'mock',
  }))
    await page.locator('#connection [name="' + name + '"]').fill(value)
  await page.locator('#connection [name="allowHttp"]').check()
  await submit.click()
  await shelf.waitFor()
  await page.getByText('Back to connection').click()
  shelves = []
  await page.getByText('Use saved connection').click()
  await page.getByText('No shelves found.', { exact: false }).waitFor()
  assert.ok(await verified.isVisible())
  assert.ok(await confirm.isDisabled())
  current = 26
  shelves = [
    { id: 5, name: 'Pocket' },
    { id: 26, name: 'My saved shelf' },
  ]
  await page.getByRole('button', { name: 'Reload shelves' }).click()
  await shelf.waitFor()
  assert.equal(await shelf.inputValue(), '26')
  await confirm.click()
  await page.getByText('Shelf selected').waitFor()
  assert.equal(requests, 2)
  console.log(
    'Grimmory shelf discovery, interrupted polling, selection by ID, empty and saved accounts passed',
  )
  assert.deepEqual(errors, [])
  console.log(
    'Wi-Fi selection, special characters, rescan, empty list, failed scan and hidden network passed',
  )
  console.log('Mobile form, HTTP confirmation, error retry and completion passed')
} finally {
  await browser.close()
}
