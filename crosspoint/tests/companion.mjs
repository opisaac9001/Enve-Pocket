import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { chromium } from 'playwright'

const html = readFileSync(new URL('../../firmware/main/setup.html', import.meta.url), 'utf8')
  .replace('<main>', '<main>\n' + readFileSync(new URL('../companion.html', import.meta.url), 'utf8'))
const epub = readFileSync(new URL('../build/sample.epub', import.meta.url))
const browser = await chromium.launch({ channel: 'chrome' })
try {
  const page = await browser.newPage({ viewport: { width: 390, height: 844 }, isMobile: true, hasTouch: true })
  page.setDefaultTimeout(5000)
  const errors = [], requests = [], uploads = []
  page.on('pageerror', e => errors.push(e.message))
  const home = '/plugins/enve-hearth/app.bin'
  await page.route('**/*', async route => {
    const req = route.request()
    const { origin, pathname } = new URL(req.url())
    assert.equal(origin, 'http://192.168.4.1')
    if (pathname === '/favicon.ico') return route.abort()
    if (pathname === '/networks') return route.fulfill({ json: ['Home Wi-Fi'] })
    if (pathname === '/linked') return route.fulfill({ json: true })
    if (pathname === '/') return route.fulfill({ contentType: 'text/html', body: html })
    assert.equal(pathname, '/reader')
    if (req.method() === 'GET') return route.fulfill({ json: {
      battery: 78, used: 536870912, capacity: 31943819264, size: 14, home, bar: true,
      automatic: false, sleep: 10, recent: ['The Last Light'], syncStatus: 'No automatic sync this session.',
      provider: 'off', apps: [{ title: 'Enve Hearth', path: home }], installed: ['enve-hearth', 'enve-insights', 'enve-library'],
    } })
    assert.equal(req.headers()['x-pocket'], '1')
    assert.equal(req.headers().origin, origin)
    if (req.headers()['x-book']) {
      uploads.push(req.headers()['x-book'])
      assert.deepEqual(req.postDataBuffer(), epub)
      return route.fulfill({ body: 'Saved to Books.' })
    }
    requests.push(req.postDataJSON())
    return route.fulfill({ body: 'Saved' })
  })
  await page.goto('http://192.168.4.1')
  await page.locator('#networks').selectOption('Home Wi-Fi')
  await page.locator('summary').click()
  await page.locator('#power').getByText('78%').waitFor()
  await page.locator('#points').selectOption('18')
  await page.locator('#sleep').selectOption('5')
  await page.locator('#bar').uncheck()
  await page.locator('#appearance button').click()
  await page.locator('#appearance output').getByText('Saved').waitFor()
  assert.deepEqual(requests.shift(), { home, size: 18, sleep: 5, bar: false })
  await page.locator('#recents button').click()
  await page.locator('#recents output').getByText('Saved').waitFor()
  assert.deepEqual(requests.shift(), { remove: 0, title: 'The Last Light' })
  await page.locator('#restore button').click()
  await page.locator('#restore output').getByText('Saved').waitFor()
  assert.deepEqual(requests.shift(), { restore: true })
  await page.locator('#provider').selectOption('kosync')
  await page.locator('#progress [name=url]').fill('http://books.example.org/api/koreader')
  await page.locator('#progress [name=username]').fill('test')
  await page.locator('#progress [name=password]').fill('test-only')
  await page.locator('#progress button').click()
  assert.equal(requests.length, 0)
  await page.locator('#automatic').check()
  await page.locator('#progress [name=allowHttp]').check()
  await page.locator('#progress button').click()
  await page.locator('#progress output').getByText('Saved').waitFor()
  const saved = requests.shift()
  assert.equal(saved.provider, 'kosync')
  assert.equal(saved.automatic, true)
  assert.equal(await page.locator('#progress [name=password]').inputValue(), '')
  await page.locator('#provider').selectOption('crosspoint')
  assert.equal(await page.locator('#progress [name=username]').inputValue(), '')
  assert.equal(await page.locator('#progress [name=url]').inputValue(), 'https://sync.crosspointreader.com')
  assert.equal(await page.locator('#automatic').isChecked(), false)
  await page.locator('#send input').setInputFiles(['The Last Light.epub', 'Alice.epub'].map(name =>
    ({ name, mimeType: 'application/epub+zip', buffer: epub })))
  await page.locator('#send button').click()
  await page.locator('#send output').getByText('Saved to Books.').waitFor()
  assert.deepEqual(uploads, ['The_Last_Light', 'Alice'])
  await page.reload()
  await page.locator('summary').click()
  await page.locator('#power').getByText('78%').waitFor()
  for (const width of [320, 390]) {
    await page.setViewportSize({ width, height: 844 })
    assert.ok(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth))
  }
  await page.evaluate(() => window.scrollTo(0, 0))
  await page.screenshot({ path: new URL('../build/companion.png', import.meta.url).pathname.replaceAll('%20', ' ') })
  assert.deepEqual(errors, [])
  console.log('Phone companion passed file transfer, appearance, provider choice and credential isolation')
} finally {
  await browser.close()
}
