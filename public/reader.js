import { paginate, pageFor, sectionFor } from './layout.js'

const canvas = document.createElement('canvas').getContext('2d')
function measure(text, size, heading) {
  canvas.font = (heading ? '650 ' : '400 ') + size + 'px Serif'
  return canvas.measureText(text).width
}

export class Reader {
  constructor(book, request) {
    this.book = book
    this.request = request
  }
  async load(font, pos = this.book.position, index = sectionFor(this.book, pos), end = false) {
    const blocks = await this.request('chapter', { id: this.book.id, index })
    this.pages = paginate(blocks, font, measure)
    this.index = index
    this.chapter = this.book.chapters[index]
    this.number = end ? this.pages.length - 1 : pageFor(this.pages, this.chapter, this.book, pos)
  }
  get page() {
    return this.pages[this.number]
  }
  get isEnd() {
    return this.index === this.book.chapters.length - 1 && this.number === this.pages.length - 1
  }
  async turn(delta, font) {
    const next = this.number + delta
    if (next >= 0 && next < this.pages.length) this.number = next
    else if (this.book.chapters[this.index + delta])
      await this.load(font, null, this.index + delta, delta < 0)
    else return false
    return true
  }
  position() {
    const { offset, cfi } = this.page
    const percent = (value) => Math.min(99.9, Math.round(value * 1000) / 10)
    return {
      cfi,
      href: this.chapter.href,
      chapterPercent: percent(offset / this.chapter.size),
      percentage: this.isEnd ? 100 : percent((this.chapter.start + offset) / this.book.length),
    }
  }
}
