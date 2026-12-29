const root = document.documentElement
root.dataset.mode = localStorage.getItem('hearth.mode') || 'system'
root.dataset.palette = localStorage.getItem('hearth.paletteStyle') || 'parchment'

document.addEventListener('DOMContentLoaded', () => {
  const modes = document.querySelectorAll('button[data-mode]')
  function selectMode(mode) {
    root.dataset.mode = mode
    for (const item of modes) item.setAttribute('aria-pressed', item.dataset.mode === mode)
  }
  selectMode(root.dataset.mode)
  for (const button of modes) {
    button.onclick = () => {
      selectMode(button.dataset.mode)
      localStorage.setItem('hearth.mode', button.dataset.mode)
    }
  }

  const palette = document.getElementById('palette')
  palette.value = root.dataset.palette
  palette.onchange = () => {
    root.dataset.palette = palette.value
    localStorage.setItem('hearth.paletteStyle', palette.value)
  }
})
