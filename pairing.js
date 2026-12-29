import { createServer } from 'node:http'
import { networkInterfaces } from 'node:os'
import { readFileSync } from 'node:fs'
import { randomBytes } from 'node:crypto'
import nacl from 'tweetnacl'
import QRCode from 'qrcode'
import { connect } from './catalog.js'

function address() {
  const addresses = Object.values(networkInterfaces())
    .flat()
    .filter((i) => i.family === 'IPv4' && !i.internal)
  return addresses.find((i) => /^(10\.|192\.168\.|172\.(1[6-9]|2\d|3[01])\.)/.test(i.address))?.address
}

export async function pair(accept, ip = address()) {
  if (!ip) throw Error('Connect the Mac to a private network first.')
  const secret = randomBytes(nacl.secretbox.keyLength)
  const assets = new Map([
    ['/', ['text/html', './public/phone.html']],
    ['/phone.js', ['text/javascript', './public/phone.js']],
    ['/hearth.css', ['text/css', './public/hearth.css']],
    ['/mark.svg', ['image/svg+xml', './public/mark.svg']],
    ['/box.js', ['text/javascript', './node_modules/tweetnacl/nacl-fast.min.js']],
  ])
  let busy = false,
    active = true,
    expiry
  function close() {
    if (!active) return
    active = false
    clearTimeout(expiry)
    secret.fill(0)
    server.close()
    server.closeAllConnections()
  }
  const server = createServer({ requestTimeout: 15000, headersTimeout: 10000 }, async (req, res) => {
    res.setHeader('Cache-Control', 'no-store')
    res.setHeader('Referrer-Policy', 'no-referrer')
    res.setHeader(
      'Content-Security-Policy',
      "default-src 'self'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; form-action 'none'; base-uri 'none'",
    )
    res.setHeader('X-Content-Type-Options', 'nosniff')
    if (req.headers.host !== host || !active) return res.writeHead(403).end()
    if (req.method === 'GET' && assets.has(req.url)) {
      const [type, path] = assets.get(req.url)
      return res.writeHead(200, { 'Content-Type': type }).end(readFileSync(new URL(path, import.meta.url)))
    }
    if (req.method !== 'POST' || req.url !== '/pair' || req.headers.origin !== 'http://' + host || busy)
      return res.writeHead(403).end()
    try {
      const chunks = []
      let length = 0
      for await (const chunk of req) {
        length += chunk.length
        if (length > 8192) return res.writeHead(413).end()
        chunks.push(chunk)
      }
      const payload = Buffer.concat(chunks)
      if (!active || busy || payload.length < 40) return res.writeHead(400).end()
      const data = nacl.secretbox.open(payload.subarray(24), payload.subarray(0, 24), secret)
      if (!data) return res.writeHead(403).end()
      busy = true
      try {
        const { url, username, password } = JSON.parse(new TextDecoder().decode(data))
        const client = await connect({ kind: 'grimmory', url, username, password })
        if (!active) return
        accept(client)
        res.setHeader('Connection', 'close')
        res.end('Connected', close)
      } finally {
        busy = false
      }
    } catch {
      res.writeHead(400).end('Check your Grimmory URL and login.')
    }
  })
  server.maxConnections = 12
  await new Promise((done, fail) => server.once('error', fail).listen(0, ip, done))
  const host = ip + ':' + server.address().port
  const expiresAt = Date.now() + 180000
  expiry = setTimeout(close, 180000)
  const svg = await QRCode.toString('http://' + host + '/#' + secret.toString('hex'), {
    type: 'svg',
    margin: 4,
  })
  return { svg, expiresAt, close }
}
