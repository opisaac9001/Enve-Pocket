export function sectionFor(book, pos) {
  if (!pos) return 0
  const prefix = pos.cfi?.replace(/\[[^\]]*\]/g, '').match(/\/\d+\/\d+!/)?.[0]
  let i = book.chapters.findIndex((c) => c.prefix === prefix)
  if (i < 0 && pos.href)
    i = book.chapters.findIndex(
      (c) => c.href === pos.href.split('#')[0] || c.href.endsWith('/' + pos.href.split('#')[0]),
    )
  if (i >= 0) return i
  return Math.max(
    0,
    book.chapters.findLastIndex((c) => c.start <= (book.length * pos.percentage) / 100),
  )
}

export function pageFor(pages, chapter, book, pos) {
  if (!pos) return 0
  // Grimmory saves a visible range. Resume at its first character.
  const [common, start = ''] = (pos.cfi?.replace(/\[[^\]]*\]/g, '').split('!')[1] || '').split(',')
  const token = (common + start).match(/^([/\d]+)(?::(\d+))?/)
  let target
  if (token) {
    const path = chapter.prefix + token[1]
    const paths = pages[0].paths
    const match = paths.get(path) ?? Array.from(paths).find(([key]) => key.startsWith(path + '/'))?.[1]
    if (match != null) target = match + Number(token[2] || 0)
  }
  if (target == null) target = (book.length * pos.percentage) / 100 - chapter.start
  return Math.max(
    0,
    pages.findLastIndex((page) => page.offset <= target),
  )
}

export function paginate(blocks, font, measure) {
  const pages = [],
    paths = new Map()
  let page,
    y = 0,
    offset = 0
  for (const { heading, runs } of blocks) {
    const size = heading ? font + 6 : font
    const height = Math.ceil(size * 1.34)
    const text = runs.map((r) => r.text).join('')
    let line = '',
      start = 0,
      runIndex = 0,
      runStart = 0
    function flush() {
      if (!line) return
      if (!page || y + height > 664) {
        while (runIndex + 1 < runs.length && runStart + runs[runIndex].text.length <= start)
          runStart += runs[runIndex++].text.length
        const run = runs[runIndex]
        page = {
          lines: [],
          offset: offset + start,
          cfi: 'epubcfi(' + run.path + ':' + (run.offset + start - runStart) + ')',
        }
        pages.push(page)
        y = 0
      }
      page.lines.push({ text: line, size, heading, y, height })
      y += height
      line = ''
    }
    let cursor = offset
    for (const run of runs) {
      paths.set(run.path, cursor - run.offset)
      cursor += run.text.length
    }
    for (const match of text.matchAll(/\S+/gu)) {
      const word = match[0]
      if (line && measure(line + ' ' + word, size, heading) > 420) flush()
      if (!line) start = match.index
      if (measure(word, size, heading) > 420) {
        let index = match.index
        for (const char of word) {
          if (measure(line + char, size, heading) > 420) {
            flush()
            start = index
          }
          line += char
          index += char.length
        }
      } else line += (line ? ' ' : '') + word
    }
    flush()
    offset = cursor
    y += Math.ceil(font * 0.52)
  }
  if (pages.length) pages[0].paths = paths
  return pages
}
