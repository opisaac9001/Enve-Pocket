import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { mkdirSync, mkdtempSync, writeFileSync, rmSync } from 'node:fs'
import { homedir, tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

const source = process.env.POCKET_CROSSPOINT || join(homedir(), '.cache/enve-pocket/crosspoint')
const runner = join(source, 'dessen/build/dessen')
const build = fileURLToPath(new URL('../build/', import.meta.url))
const card = mkdtempSync(join(tmpdir(), 'pocket-card-'))
function run(input, screen = '480x800', name = 'hearth', board = 'both') {
  return execFileSync(runner, [join(build, 'plugins/enve-' + name + '/app.bin')], {
    input, encoding: 'utf8', stdio: ['pipe', 'pipe', 'pipe'],
    env: {
      ...process.env, DESSEN_BOARD: board, DESSEN_SCREEN: screen, DESSEN_FS_ROOT: card,
      DESSEN_SNAPSHOT: join(build, name + '-' + screen + '.png'),
    },
    timeout: 5000,
  })
}
try {
  mkdirSync(join(card, '.dessen'))
  mkdirSync(join(card, '.crosspoint'))
  const shelf = join(card, '.dessen/shelf.tsv')
  writeFileSync(shelf, '')
  assert.match(run('c'), /No books yet[^]*launch home 1/)
  const first = '/Books/Light.epub\tThe Last Light\tEnve Pocket\t42\n'
  writeFileSync(shelf, first)
  assert.match(run('c'), /42% read[^]*launch reader \/Books\/Light.epub/)
  writeFileSync(shelf, first + '/Books/Alice.epub\tAlice in Wonderland\tLewis Carroll\t0\n')
  assert.match(run('<c'), /launch reader \/Books\/Alice.epub/)
  assert.match(run('<>c'), /launch reader \/Books\/Light.epub/)
  for (const [x, y, target] of [
    [115, 610, 'home 1'], [340, 610, 'home 3'], [115, 670, 'home 2'],
    [340, 670, 'app /plugins/enve-insights/app.bin'], [115, 740, 'home 4'], [340, 740, 'home 5'],
  ]) assert.ok(run('t' + x + ',' + y + ';').includes('[launch ' + target + ']'), target)
  assert.match(run('nnc', '480x800', 'hearth', 'buttons'), /launch home 3/)
  assert.match(run('t200,190;', '600x800', 'hearth', 'touch'), /launch reader \/Books\/Light.epub/)
  assert.match(run('c'), /Continue reading/)
  const grid = (input, screen = '480x800', board) => run(input, screen, 'library', board)
  assert.match(grid('c'), /launch reader \/Books\/Light.epub/)
  assert.match(grid('t150,100;carROLL\nt110,300;'), /launch reader \/Books\/Alice.epub/)
  assert.match(grid('t300,160;t110,300;'), /launch reader \/Books\/Alice.epub/)
  assert.match(grid('T350,300;b'), /Added to Favorites/)
  assert.match(grid('t410,160;t110,300;'), /launch reader \/Books\/Alice.epub/)
  assert.match(grid('nCb', '480x800', 'buttons'), /Removed from Favorites/)
  assert.match(grid('t400,40;'), /launch home 1/)
  writeFileSync(shelf, first + [
    '/Books/Alice.epub\tAlice in Wonderland\tLewis Carroll\t0',
    '/Books/Walden.epub\tWalden\tHenry David Thoreau\t19',
    '/Books/Emma.epub\tEmma\tJane Austen\t0',
    '/Books/Kim.epub\tKim\tRudyard Kipling\t0',
  ].join('\n') + '\n')
  assert.match(grid('<c', '600x800', 'touch'), /launch reader \/Books\/Kim.epub/)
  assert.match(grid('T350,300;b'), /Page 1 of 2/)
  assert.match(grid('b', '600x800'), /Page 1 of 2/)
  const history = join(card, '.crosspoint/reading_sessions.jsonl')
  writeFileSync(history, '')
  assert.match(run('b', '480x800', 'insights'), /No sessions yet/)
  const data = Array.from({ length: 7 }, (_, i) => ({
    secs: (i + 1) * 600, start: Date.UTC(2026, 0, 1, 16) / 1000 + i * 90000, tz: -480,
  }))
  writeFileSync(history, 'x'.repeat(4000) + '\n' + data.map(row => JSON.stringify(row)).join('\n') + '\n')
  const stats = run('b', '480x800', 'insights')
  assert.match(stats, /Minutes read\ntext [\d,]+ 280/)
  assert.match(stats, /Latest streak \(days\)\ntext [\d,]+ 7/)
  console.log('Dessen passed on 480×800 and 600×800 with button, touch, shelf, launch and session fixtures')
} finally {
  rmSync(card, { recursive: true, force: true })
}
