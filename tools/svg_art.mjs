// Panel artwork helpers shared by set_hp and check_panel (no dependencies, regex-level SVG reading).
//   findGroup(text, id)      -> { start, end } of the balanced <g id="..."> ... </g>, or null
//   TEMPLATE_GROUPS          -> the background groups every tools/templates/<N>hp.svg is made of
//   artExtent(text)          -> { minX, maxX, minId, maxId }: the horizontal reach of the visible drawing, in
//                               viewBox units (mm for our panels). Geometry only (strokes ignored); curve control
//                               points count, so it can overestimate a curve slightly. null if nothing is drawn.

export const TEMPLATE_GROUPS = ['platinum-panel', 'window-frame', 'striped-title-bar', 'recessed-control-field', 'footer-detail', 'aurora-logo'];

const TAG = /<(\/?)([A-Za-z][\w:.-]*)((?:[^>"']|"[^"]*"|'[^']*')*?)(\/?)>|<!--[\s\S]*?-->|<\?[\s\S]*?\?>|<!\[CDATA\[[\s\S]*?\]\]>/g;

// The text without its hidden groups (display="none" / display:none), which Rack skips. Nested groups are handled.
export function stripHidden(text) {
  const re = /<g\b(?:[^>"']|"[^"]*"|'[^']*')*?>/g;
  let out = text;
  for (let m; (m = re.exec(out));) {
    if (!/display\s*[:=]\s*["']?\s*none/.test(m[0]) || /\/>$/.test(m[0])) continue;
    const g = /<(\/?)g\b((?:[^>"']|"[^"]*"|'[^']*')*?)(\/?)>/g;
    g.lastIndex = m.index + m[0].length;
    let depth = 1, t, end = -1;
    while ((t = g.exec(out))) { if (t[3]) continue; depth += t[1] ? -1 : 1; if (!depth) { end = t.index + t[0].length; break; } }
    if (end < 0) break;
    out = out.slice(0, m.index) + out.slice(end);
    re.lastIndex = m.index;
  }
  return out;
}

export function findGroup(text, id) {
  const open = new RegExp('<g\\b(?:[^>"\']|"[^"]*"|\'[^\']*\')*?\\sid\\s*=\\s*["\']' + id.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '["\'][^>]*>', 'g');
  const m = open.exec(text);
  if (!m) return null;
  if (/\/>$/.test(m[0])) return { start: m.index, end: m.index + m[0].length };
  const re = /<(\/?)g\b((?:[^>"']|"[^"]*"|'[^']*')*?)(\/?)>/g;
  re.lastIndex = m.index + m[0].length;
  let depth = 1, t;
  while ((t = re.exec(text))) {
    if (t[3]) continue; // <g/>
    depth += t[1] ? -1 : 1;
    if (!depth) return { start: m.index, end: t.index + t[0].length };
  }
  return null;
}

const attr = (s, k) => (new RegExp('(?:^|\\s)' + k + '\\s*=\\s*(?:"([^"]*)"|\'([^\']*)\')').exec(s) || []).slice(1).find(v => v != null);
const num = (s, k, d = 0) => { const v = parseFloat(attr(s, k)); return Number.isFinite(v) ? v : d; };
const mul = (a, b) => [a[0] * b[0] + a[2] * b[1], a[1] * b[0] + a[3] * b[1], a[0] * b[2] + a[2] * b[3], a[1] * b[2] + a[3] * b[3],
  a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5]];
const ID = [1, 0, 0, 1, 0, 0];

function parseTransform(s) {
  let m = ID;
  if (!s) return m;
  for (const [, fn, args] of s.matchAll(/(\w+)\s*\(([^)]*)\)/g)) {
    const a = args.trim().split(/[\s,]+/).map(Number);
    let t = ID;
    if (fn === 'translate') t = [1, 0, 0, 1, a[0] || 0, a[1] || 0];
    else if (fn === 'scale') t = [a[0], 0, 0, a[1] ?? a[0], 0, 0];
    else if (fn === 'matrix') t = a;
    else if (fn === 'rotate') {
      const r = (a[0] || 0) * Math.PI / 180, c = Math.cos(r), sn = Math.sin(r), cx = a[1] || 0, cy = a[2] || 0;
      t = mul(mul([1, 0, 0, 1, cx, cy], [c, sn, -sn, c, 0, 0]), [1, 0, 0, 1, -cx, -cy]);
    } else if (fn === 'skewX') t = [1, 0, Math.tan(a[0] * Math.PI / 180), 1, 0, 0];
    else if (fn === 'skewY') t = [1, Math.tan(a[0] * Math.PI / 180), 0, 1, 0, 0];
    m = mul(m, t);
  }
  return m;
}

function pathPoints(d) {
  const pts = [], toks = d.match(/[a-zA-Z]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?/g) || [];
  let i = 0, cmd = '', x = 0, y = 0, sx = 0, sy = 0;
  const n = () => parseFloat(toks[i++]);
  const ARGS = { M: 2, L: 2, H: 1, V: 1, C: 6, S: 4, Q: 4, T: 2, A: 7, Z: 0 };
  while (i < toks.length) {
    if (/[a-zA-Z]/.test(toks[i])) cmd = toks[i++];
    const C = cmd.toUpperCase(), rel = cmd !== C;
    if (C === 'Z') { x = sx; y = sy; continue; }
    if (!(C in ARGS) || i + ARGS[C] > toks.length) break;
    const ox = rel ? x : 0, oy = rel ? y : 0;
    if (C === 'H') { x = ox + n(); pts.push([x, y]); continue; }
    if (C === 'V') { y = oy + n(); pts.push([x, y]); continue; }
    if (C === 'A') { i += 5; x = ox + n(); y = oy + n(); pts.push([x, y]); continue; }
    const vals = []; for (let k = 0; k < ARGS[C]; k++) vals.push(n());
    for (let k = 0; k < vals.length; k += 2) pts.push([ox + vals[k], oy + vals[k + 1]]);
    x = ox + vals[vals.length - 2]; y = oy + vals[vals.length - 1];
    if (C === 'M') { sx = x; sy = y; cmd = rel ? 'l' : 'L'; }
  }
  return pts;
}

function shapePoints(name, a) {
  if (name === 'rect' || name === 'image') {
    const x = num(a, 'x'), y = num(a, 'y'), w = num(a, 'width'), h = num(a, 'height');
    return [[x, y], [x + w, y], [x, y + h], [x + w, y + h]];
  }
  if (name === 'circle' || name === 'ellipse') {
    const cx = num(a, 'cx'), cy = num(a, 'cy'), rx = name === 'circle' ? num(a, 'r') : num(a, 'rx'), ry = name === 'circle' ? rx : num(a, 'ry');
    return [[cx - rx, cy - ry], [cx + rx, cy - ry], [cx - rx, cy + ry], [cx + rx, cy + ry]];
  }
  if (name === 'line') return [[num(a, 'x1'), num(a, 'y1')], [num(a, 'x2'), num(a, 'y2')]];
  if (name === 'polyline' || name === 'polygon') {
    const v = (attr(a, 'points') || '').trim().split(/[\s,]+/).map(Number), p = [];
    for (let k = 0; k + 1 < v.length; k += 2) p.push([v[k], v[k + 1]]);
    return p;
  }
  if (name === 'path') return pathPoints(attr(a, 'd') || '');
  return [];
}

const SKIP = new Set(['defs', 'clipPath', 'mask', 'pattern', 'symbol', 'linearGradient', 'radialGradient', 'marker', 'title', 'desc', 'metadata', 'filter', 'style']);
const hidden = a => /display\s*[:=]\s*["']?\s*none/.test(a) || /visibility\s*[:=]\s*["']?\s*hidden/.test(a);

export function artExtent(text) {
  const stack = []; // { name, m, skip }
  let res = null;
  TAG.lastIndex = 0;
  for (let t; (t = TAG.exec(text));) {
    if (!t[2]) continue; // comment, PI, CDATA
    const [, close, name, a, selfClose] = t;
    if (close) { while (stack.length && stack.pop().name !== name); continue; }
    const top = stack[stack.length - 1] || { m: ID, skip: false };
    const skip = top.skip || SKIP.has(name) || hidden(a);
    const m = skip ? top.m : mul(top.m, parseTransform(attr(a, 'transform')));
    if (!skip && name !== 'svg') {
      for (const [px, py] of shapePoints(name, a)) {
        const x = m[0] * px + m[2] * py + m[4];
        if (!Number.isFinite(x)) continue;
        const id = attr(a, 'id') || name;
        if (!res) res = { minX: x, maxX: x, minId: id, maxId: id };
        if (x < res.minX) { res.minX = x; res.minId = id; }
        if (x > res.maxX) { res.maxX = x; res.maxId = id; }
      }
    }
    if (!selfClose) stack.push({ name, m, skip });
  }
  return res;
}

// Plain-language findings for a panel W mm wide: [level, message][]. gap = also report art that stops short of the
// right edge (useful right after a resize; a hand-made panel may end early on purpose).
export function extentIssues(text, W, { gap = false } = {}) {
  const e = artExtent(text), out = [];
  if (!e) return out;
  const f = v => +v.toFixed(2);
  if (e.maxX > W + 0.1)
    out.push(['warn', 'the artwork reaches ' + f(e.maxX - W) + ' mm past the right edge (' + e.maxId + ' ends at ' + f(e.maxX) + ' mm on a '
      + W + ' mm panel): Rack cuts it off, so borders or frames there are lost.']);
  if (e.minX < -0.1)
    out.push(['warn', 'the artwork starts ' + f(-e.minX) + ' mm left of the panel (' + e.minId + '): Rack cuts it off.']);
  if (gap && e.maxX < W - 0.5)
    out.push(['warn', 'the artwork ends at ' + f(e.maxX) + ' mm, ' + f(W - e.maxX) + ' mm short of the right edge: extend the background.']);
  return out;
}
