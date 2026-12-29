import { zipSync, strToU8 } from 'fflate'

const story = [
  [
    'The Borrowed Hour',
    'At four in the afternoon the light came on, an hour before the sun went down. Across the harbour, every watch in the village stopped.',
    'Ada was halfway up the iron stairs with a bag of oranges when it happened. The glass above her head began to sing. A low note at first, like a wet finger travelling the rim of a tumbler, then a second note so close to the first that she felt the difference in her teeth.',
    'She put the oranges down.',
    'For thirty years her father had kept the lamp at North Head. For six weeks she had kept it alone. There were certain things she knew to do without consulting his book. She knew what to do when the fog came in and how to coax a little more life from the old brass pump. She even knew what to do about the gull that kept dropping mussels down the chimney.',
    'There was no instruction for a lamp that lit itself.',
    'In the lantern room, beyond the turning glass, she saw a boat where no boat had been that morning. It was coming in against the tide. Its sail was the colour of an orange held up to the sun.',
    'She found the telescope and turned the knurled wheel. There on the bow, in the careful square letters of a man who hated painting curves, was her own name.',
  ],
  [
    'North Head',
    'The Ada had gone down in a November storm before she was old enough to walk. There was a photograph of it on the kitchen wall beneath the barometer. On Sundays her father used to take the photograph down and wipe the glass with the tail of his shirt.',
    'She ran to the landing. By the time she reached the water the boat was close enough for her to hear the little wooden knocks of a loose shackle against the mast.',
    'A girl stood at the tiller. She wore oilskins two sizes too large and had rolled the sleeves into fat yellow rings.',
    '“Have you got the time?” the girl called.',
    'Ada looked at the watch on her wrist. The second hand was balanced on the twelve.',
    '“Four,” she said.',
    '“Good. We have a whole hour.”',
    'The girl threw her a line. Ada made it fast and stepped aboard. On the seat beside the tiller lay a brown paper bag with a dark crescent of water rising slowly up one side. Inside it she found the oranges she had left on the stairs.',
  ],
  [
    'The Return',
    'They sailed past the bell buoy and out through the narrow gap between the islands. Behind them the light swept the bay. Each time the beam passed over the boat the girl grew a little older.',
    'By the time they turned for home Ada recognised the face from the photograph. She had spent so long looking at the boat that she had almost forgotten the woman leaning over its rail.',
    'What do you ask your mother when you have only the length of a harbour left together?',
    'In the end they shared an orange. Her mother showed her how to take the skin off in one piece, a small and useful miracle. Ada told her about the gull.',
    'The clock in the village struck five. The boat slid under the shadow of the landing and Ada stepped ashore with the long curl of peel in her hand.',
    'That night she opened the log to a clean page. Under weather she wrote clear. Under visibility she wrote, for the first time in six weeks, excellent.',
  ],
]

export function sample() {
  const files = {
    mimetype: strToU8('application/epub+zip'),
    'META-INF/container.xml': strToU8(
      '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container" version="1.0"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>',
    ),
  }
  const manifest = [],
    spine = []
  story.forEach(([title, ...paragraphs], i) => {
    const key = 'chapter' + (i + 1)
    manifest.push('<item id="' + key + '" href="' + key + '.xhtml" media-type="application/xhtml+xml"/>')
    spine.push('<itemref idref="' + key + '"/>')
    files[key + '.xhtml'] = strToU8(
      '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>' +
        title +
        '</title></head><body><h1>' +
        title +
        '</h1>' +
        paragraphs.map((p) => '<p>' + p + '</p>').join('') +
        '</body></html>',
    )
  })
  manifest.push('<item id="toc" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>')
  files['nav.xhtml'] = strToU8(
    '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Contents</title></head><body><nav epub:type="toc"><ol>' +
      story.map(([title], i) => `<li><a href="chapter${i + 1}.xhtml">${title}</a></li>`).join('') +
      '</ol></nav></body></html>',
  )
  files['book.opf'] = strToU8(
    '<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>The Last Light</dc:title><dc:creator>Enve Originals</dc:creator><dc:language>en</dc:language><dc:identifier id="id">urn:enve:last-light</dc:identifier></metadata><manifest>' +
      manifest.join('') +
      '</manifest><spine>' +
      spine.join('') +
      '</spine></package>',
  )
  return Buffer.from(zipSync(files, { level: 0 }))
}
