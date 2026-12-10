// The logic of tools/strip_svg_images.mjs, with no Node imports: the CLI and rack-skin-editor (a quick fix on the
// embedded-image problem) share it.
//   stripImages(text) -> { text, ids, dangling }   text without its <image> elements and any <defs> left empty (the
//                        rest byte for byte); ids: the removed images' ids ('(no id)' when absent); dangling: those of
//                        them a <use> still points at. ids is empty (and text unchanged) when there were no images.

const IMAGE = /[ \t]*<image\b(?:[^>"']|"[^"]*"|'[^']*')*?(?:\/>|>[\s\S]*?<\/image>)[ \t]*\r?\n?/g;
const EMPTY_DEFS = /[ \t]*<defs\b[^>]*>\s*<\/defs>[ \t]*\r?\n?|[ \t]*<defs\b[^>]*\/>[ \t]*\r?\n?/g;

export function stripImages(before) {
  const ids = [];
  let text = before.replace(IMAGE, m => { ids.push((m.match(/\sid\s*=\s*["']([^"']*)["']/) || [])[1] || '(no id)'); return ''; });
  if (!ids.length) return { text: before, ids, dangling: [] };
  text = text.replace(EMPTY_DEFS, '');
  const dangling = ids.filter(id => new RegExp('href\\s*=\\s*["\']#' + id.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '["\']').test(text));
  return { text, ids, dangling };
}
