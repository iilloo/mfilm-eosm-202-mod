// The few android.graphics classes M-Film Sony's screens draw with (Canvas, Paint, Path, RectF, gradients),
// on a browser canvas, so the screen code ports line for line from the app
// (app/src/app/mfilm/sony/app/MFilmOverlayView.java and its painters).
// Colours are Android ARGB ints (0xAARRGGBB).

export const css = (c) => {
  c >>>= 0;
  const a = (c >>> 24) & 255, r = (c >>> 16) & 255, g = (c >>> 8) & 255, b = c & 255;
  return a === 255 ? `rgb(${r},${g},${b})` : `rgba(${r},${g},${b},${(a / 255).toFixed(4)})`;
};

export const FONT = { regular: 'MFSonyBarlow', bold: 'MFSonyBarlowSemi', cond: 'MFSonyBarlowCond' };

export class RectF {
  constructor(l = 0, t = 0, r = 0, b = 0) { this.set(l, t, r, b); }
  set(l, t, r, b) { this.left = l; this.top = t; this.right = r; this.bottom = b; return this; }
  union(l, t, r, b) {
    this.left = Math.min(this.left, l); this.top = Math.min(this.top, t);
    this.right = Math.max(this.right, r); this.bottom = Math.max(this.bottom, b);
  }
}

export class Matrix {
  constructor() { this.sx = 1; this.tx = 0; }
  setScale(sx) { this.sx = sx; this.tx = 0; }
  postTranslate(tx) { this.tx += tx; }
}

export class LinearGradient {
  constructor(x0, y0, x1, y1, colors, pos) {
    Object.assign(this, { x0, y0, x1, y1 });
    if (!Array.isArray(colors)) { this.colors = [colors, pos]; this.pos = [0, 1]; }
    else { this.colors = colors; this.pos = pos || colors.map((_, i) => i / (colors.length - 1)); }
    this.m = null;
  }
  setLocalMatrix(m) { this.m = { sx: m.sx, tx: m.tx }; }
  make(ctx) {
    const sx = this.m ? this.m.sx : 1, tx = this.m ? this.m.tx : 0;
    const g = ctx.createLinearGradient(this.x0 * sx + tx, this.y0, this.x1 * sx + tx, this.y1);
    this.colors.forEach((c, i) => g.addColorStop(this.pos[i], css(c)));
    return g;
  }
}

export class RadialGradient {
  constructor(cx, cy, r, c0, c1) { Object.assign(this, { cx, cy, r, c0, c1 }); }
  make(ctx) {
    const g = ctx.createRadialGradient(this.cx, this.cy, 0, this.cx, this.cy, this.r);
    g.addColorStop(0, css(this.c0));
    g.addColorStop(1, css(this.c1));
    return g;
  }
}

export class Paint {
  constructor() {
    this.color = 0xFF000000; this.style = 'fill'; this.width = 1; this.shader = null;
    this.size = 12; this.face = FONT.regular; this.dash = null; this.alpha = 255; this.filter = true;
    this.colorFilter = null; this.aa = true;
  }
  setColor(c) { this.color = c >>> 0; }
  getColor() { return this.color; }
  setStyle(s) { this.style = s; }
  setStrokeWidth(w) { this.width = w; }
  setShader(s) { this.shader = s; }
  setTextSize(s) { this.size = s; }
  getTextSize() { return this.size; }
  setTypeface(f) { this.face = f; }
  setPathEffect(d) { this.dash = d; }
  setAlpha(a) { this.alpha = a; }
  setFilterBitmap(f) { this.filter = f; }
  setColorFilter(f) { this.colorFilter = f; }
  setDither() {}
  setAntiAlias(a) { this.aa = a; }
  isAntiAlias() { return this.aa; }
  font() { return `${this.size}px ${this.face}`; }
  measureText(s, start, n) {
    if (typeof s !== 'string') s = s.slice(start, start + n).join('');
    const c = measureCtx();
    c.font = this.font();
    return c.measureText(s).width;
  }
}
let mctx = null;
function measureCtx() {
  if (!mctx) mctx = document.createElement('canvas').getContext('2d');
  return mctx;
}

export const STYLE = { FILL: 'fill', STROKE: 'stroke' };

export class Path {
  constructor() { this.reset(); }
  reset() { this.p = new Path2D(); this.cx = 0; this.cy = 0; this.empty = true; }
  moveTo(x, y) { this.p.moveTo(x, y); this.cx = x; this.cy = y; this.empty = false; }
  lineTo(x, y) { this.p.lineTo(x, y); this.cx = x; this.cy = y; this.empty = false; }
  cubicTo(a, b, c, d, x, y) { this.p.bezierCurveTo(a, b, c, d, x, y); this.cx = x; this.cy = y; }
  quadTo(a, b, x, y) { this.p.quadraticCurveTo(a, b, x, y); this.cx = x; this.cy = y; }
  close() { this.p.closePath(); }
  /** Android arcTo(oval, startDeg, sweepDeg, forceMoveTo): an elliptic arc, joined to the last point by a line. */
  arcTo(r, start, sweep, forceMoveTo) {
    const cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    const rx = (r.right - r.left) / 2, ry = (r.bottom - r.top) / 2;
    const a0 = start * Math.PI / 180, a1 = (start + sweep) * Math.PI / 180;
    const sx = cx + rx * Math.cos(a0), sy = cy + ry * Math.sin(a0);
    if (forceMoveTo || this.empty) this.p.moveTo(sx, sy); else this.p.lineTo(sx, sy);
    this.p.ellipse(cx, cy, rx, ry, 0, a0, a1, sweep < 0);
    this.cx = cx + rx * Math.cos(a1); this.cy = cy + ry * Math.sin(a1); this.empty = false;
  }
  addOval(r) {
    const cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    this.p.moveTo(r.right, cy);
    this.p.ellipse(cx, cy, (r.right - r.left) / 2, (r.bottom - r.top) / 2, 0, 0, Math.PI * 2);
    this.p.closePath(); this.empty = false;
  }
  addRect(l, t, r, b) { this.p.rect(l, t, r - l, b - t); this.empty = false; }
}

/** Android's Canvas on a CanvasRenderingContext2D. */
export class Canvas {
  constructor(ctx) { this.ctx = ctx; }
  getWidth() { return this.ctx.canvas.width; }
  getHeight() { return this.ctx.canvas.height; }
  save() { this.ctx.save(); }
  restore() { this.ctx.restore(); }
  translate(x, y) { this.ctx.translate(x, y); }
  scale(sx, sy, px, py) {
    if (px !== undefined) { this.ctx.translate(px, py); this.ctx.scale(sx, sy); this.ctx.translate(-px, -py); }
    else this.ctx.scale(sx, sy);
  }
  clipRect(l, t, r, b) { this.ctx.beginPath(); this.ctx.rect(l, t, r - l, b - t); this.ctx.clip(); }
  drawColor(c) {
    const x = this.ctx;
    x.save(); x.setTransform(1, 0, 0, 1, 0, 0); x.fillStyle = css(c); x.fillRect(0, 0, x.canvas.width, x.canvas.height); x.restore();
  }
  paint(p, fn) {
    const x = this.ctx;
    const st = p.shader ? p.shader.make(x) : css(p.color);
    x.setLineDash(p.dash || []);
    if (p.style === 'stroke') { x.strokeStyle = st; x.lineWidth = p.width; fn(true); }
    else { x.fillStyle = st; fn(false); }
  }
  drawRect(l, t, r, b, p) {
    if (l instanceof RectF) { p = t; ({ left: l, top: t, right: r, bottom: b } = l); }
    this.paint(p, (s) => s ? this.ctx.strokeRect(l, t, r - l, b - t) : this.ctx.fillRect(l, t, r - l, b - t));
  }
  drawRoundRect(rc, rx, ry, p) {
    const x = this.ctx;
    x.beginPath();
    const rad = Math.max(0, Math.min(rx, (rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2));
    if (x.roundRect) x.roundRect(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, rad);
    else x.rect(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top);
    this.paint(p, (s) => s ? x.stroke() : x.fill());
  }
  drawCircle(cx, cy, r, p) {
    const x = this.ctx;
    x.beginPath(); x.arc(cx, cy, Math.max(0, r), 0, Math.PI * 2);
    this.paint(p, (s) => s ? x.stroke() : x.fill());
  }
  drawOval(rc, p) {
    const x = this.ctx;
    x.beginPath();
    x.ellipse((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2, Math.abs(rc.right - rc.left) / 2, Math.abs(rc.bottom - rc.top) / 2, 0, 0, Math.PI * 2);
    this.paint(p, (s) => s ? x.stroke() : x.fill());
  }
  drawArc(rc, start, sweep, useCenter, p) {
    const x = this.ctx;
    const cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    x.beginPath();
    if (useCenter) x.moveTo(cx, cy);
    x.ellipse(cx, cy, (rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2, 0, start * Math.PI / 180, (start + sweep) * Math.PI / 180, sweep < 0);
    if (useCenter) x.closePath();
    this.paint(p, (s) => s ? x.stroke() : x.fill());
  }
  drawLine(x1, y1, x2, y2, p) {
    const x = this.ctx;
    x.beginPath(); x.moveTo(x1, y1); x.lineTo(x2, y2);
    x.lineCap = 'butt';
    this.paint(p, () => x.stroke());
  }
  drawPath(path, p) { this.paint(p, (s) => s ? this.ctx.stroke(path.p) : this.ctx.fill(path.p, 'nonzero')); }
  /** drawText(string, x, y, paint) or drawText(chars, start, count, x, y, paint) */
  drawText(s, a, b, c, d, e) {
    let x, y, p;
    if (typeof s === 'string') { x = a; y = b; p = c; } else { s = s.slice(a, a + b).join(''); x = c; y = d; p = e; }
    if (!s) return;
    const g = this.ctx;
    g.font = p.font();
    g.textBaseline = 'alphabetic';
    g.textAlign = 'left';
    g.fillStyle = css(p.color);
    g.fillText(s, x, y);
  }
  /** An image (or canvas) into dst (RectF), at the paint's alpha. */
  drawImage(img, dst, p) {
    const x = this.ctx;
    const a = p ? p.alpha : 255;
    if (a <= 0) return;
    x.save();
    x.globalAlpha = a / 255;
    x.imageSmoothingEnabled = !p || p.filter;
    x.imageSmoothingQuality = 'high';
    x.drawImage(img, dst.left, dst.top, dst.right - dst.left, dst.bottom - dst.top);
    x.restore();
  }
}

export const chars = (s) => [...s];
