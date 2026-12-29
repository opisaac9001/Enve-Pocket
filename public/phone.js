const form = document.querySelector('form')
const result = document.querySelector('#result')
const button = form.querySelector('button')
const code = location.hash.slice(1)
history.replaceState(null, '', '/')
if (!/^[0-9a-f]{64}$/.test(code)) {
  result.textContent = 'Scan the QR code on the simulator to start.'
  form.hidden = true
} else {
  const key = Uint8Array.from(code.match(/../g), (part) => parseInt(part, 16))
  button.disabled = false
  form.onsubmit = async (event) => {
    event.preventDefault()
    button.disabled = true
    result.textContent = 'Connecting…'
    const nonce = nacl.randomBytes(nacl.secretbox.nonceLength)
    const data = new TextEncoder().encode(JSON.stringify(Object.fromEntries(new FormData(form))))
    const encrypted = nacl.secretbox(data, nonce, key)
    const body = new Uint8Array(nonce.length + encrypted.length)
    body.set(nonce)
    body.set(encrypted, nonce.length)
    try {
      const response = await fetch('/pair', { method: 'POST', body })
      if (!response.ok) {
        result.textContent = 'Check your Grimmory URL and login, then retry.'
        button.disabled = false
        return
      }
      key.fill(0)
      form.reset()
      form.hidden = true
      document.querySelector('#intro').hidden = true
      document.querySelector('h1').textContent = 'Connected'
      result.textContent = 'Return to Enve Pocket on your Mac. You can close this page.'
    } catch {
      result.textContent = 'The simulator is unreachable. Scan a fresh code on the same network.'
    }
  }
}
