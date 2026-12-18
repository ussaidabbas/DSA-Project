// campus3d.js - 3D campus view for the Campus Evacuation Planner (view layer only).
// The C++ program owns all data and rules. This file turns each JSON snapshot into a 3D scene:
//   static layer  : ground, roads, buildings, cafe, auditorium, trees, benches, lamps (built once)
//   dynamic layer : road conditions, incidents, vehicles, shelters' tents, route, plans (rebuilt on every snapshot)
// Trees, benches, lamps and the auditorium building are scenery only: they are not part of the C++ data.
import * as THREE from 'three';
import { OrbitControls } from './vendor/OrbitControls.js';
import { mergeGeometries } from './vendor/BufferGeometryUtils.js';
import { GLTFLoader } from './vendor/GLTFLoader.js';

// Student-supplied clock tower model (Meshy AI, converted to a small .glb). It replaces the plaza fountain only.
const TOWER_URL = './models/clock_tower.glb', TOWER_HEIGHT = 11;
let towerScene = null, towerTried = false;

const SCALE = 0.1;                                   // 1 world unit = 10 map pixels
const TYPE = { BUILDING: 0, GATE: 1, JUNCTION: 2, SHELTER: 3 };
const COL = {
  grass: 0x7fa56e, plate: 0x95bf82, lawn: 0xa3d283, asphalt: 0x3a444e, sidewalk: 0xc9cdc9, apron: 0xd8d6cb, stone: 0xcfc8b8,
  slate: 0x5b6670, glass: 0x6f95ad, glass2: 0x86aec6, door: 0x3b2f2a, wood: 0xa8743f, metal: 0x3a3a3a, trunk: 0x6b4a2e,
  open: 0x9fb0ba, congested: 0xe0a100, blocked: 0xc0392b, hazard: 0x8e44ad, route: 0x1c7ef2, safe: 0x2e8b6a, alert: 0xe8590c,
};
const ROAD_STATUS_COLOR = [COL.open, COL.congested, COL.blocked, COL.hazard];

function rng(seed) {                                  // small seeded random generator: same trees every run
  let a = seed >>> 0;
  return () => { a = (a + 0x6D2B79F5) >>> 0; let t = a; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}

// ---------------------------------------------------------------- Batch: many coloured shapes merged into ONE mesh (one draw call)
class Batch {
  constructor() { this.parts = []; this.stack = [new THREE.Matrix4()]; }
  push(x, y, z, ry) { const m = new THREE.Matrix4().compose(new THREE.Vector3(x, y, z), new THREE.Quaternion().setFromEuler(new THREE.Euler(0, ry || 0, 0)), new THREE.Vector3(1, 1, 1)); this.stack.push(this.stack[this.stack.length - 1].clone().multiply(m)); }
  pop() { this.stack.pop(); }
  add(geo, color, x = 0, y = 0, z = 0, ry = 0, rx = 0, rz = 0) {
    const g = geo.index ? geo.toNonIndexed() : geo;
    g.deleteAttribute('uv');
    const local = new THREE.Matrix4().compose(new THREE.Vector3(x, y, z), new THREE.Quaternion().setFromEuler(new THREE.Euler(rx, ry, rz, 'YXZ')), new THREE.Vector3(1, 1, 1));
    g.applyMatrix4(this.stack[this.stack.length - 1].clone().multiply(local));
    const c = new THREE.Color(color), n = g.attributes.position.count, arr = new Float32Array(n * 3);
    for (let i = 0; i < n; i++) { arr[i * 3] = c.r; arr[i * 3 + 1] = c.g; arr[i * 3 + 2] = c.b; }
    g.setAttribute('color', new THREE.BufferAttribute(arr, 3));
    this.parts.push(g);
  }
  box(w, h, d, color, x, y, z, ry, rx, rz) { this.add(new THREE.BoxGeometry(w, h, d), color, x, y, z, ry, rx, rz); }          // y = centre
  cyl(rt, rb, h, color, x, y, z, seg = 16, ry, rx, rz) { this.add(new THREE.CylinderGeometry(rt, rb, h, seg), color, x, y, z, ry, rx, rz); }
  cone(r, h, color, x, y, z, seg = 8, ry) { this.add(new THREE.ConeGeometry(r, h, seg), color, x, y, z, ry); }
  sphere(r, color, x, y, z, w = 10, h = 8) { this.add(new THREE.SphereGeometry(r, w, h), color, x, y, z); }
  disc(r, color, x, y, z, seg = 28) { this.add(new THREE.CylinderGeometry(r, r, 0.1, seg), color, x, y, z); }
  ring(r1, r2, color, x, y, z, seg = 40) { const g = new THREE.RingGeometry(r1, r2, seg); g.rotateX(-Math.PI / 2); this.add(g, color, x, y, z); }
  prism(w, h, d, color, x, y, z, ry) {               // triangular roof prism, ridge along local z, base on y
    const s = new THREE.Shape(); s.moveTo(-w / 2, 0); s.lineTo(w / 2, 0); s.lineTo(0, h); s.closePath();
    const g = new THREE.ExtrudeGeometry(s, { depth: d, bevelEnabled: false }); g.translate(0, 0, -d / 2); this.add(g, color, x, y, z, ry);
  }
  arch(len, r, color, x, y, z, ry) {                 // half-cylinder roof, axis along local x
    const s = new THREE.Shape(); s.absarc(0, 0, r, 0, Math.PI, false); s.closePath();
    const g = new THREE.ExtrudeGeometry(s, { depth: len, bevelEnabled: false, curveSegments: 16 }); g.translate(0, 0, -len / 2); g.rotateY(Math.PI / 2); this.add(g, color, x, y, z, ry);
  }
  mesh(material) {
    if (!this.parts.length) return null;
    const merged = mergeGeometries(this.parts, false);
    this.parts.forEach(p => p.dispose()); this.parts = [];
    const m = new THREE.Mesh(merged, material); m.castShadow = true; m.receiveShadow = true; return m;
  }
}

// windows on the four faces of a box centred on the origin (base at y0)
function windowsOn(b, w, h, d, opt = {}) {
  const floors = Math.max(1, Math.round(h / 1.3)), fh = h / floors, ribbon = !!opt.ribbon;
  const faces = [[0, 1, w, d / 2], [0, -1, w, d / 2], [1, 0, d, w / 2], [-1, 0, d, w / 2]];
  faces.forEach(([nx, nz, len, off], fi) => {
    const cols = ribbon ? 1 : Math.max(1, Math.floor((len - 0.5) / 1.15));
    for (let c = 0; c < cols; c++) for (let f = 0; f < floors; f++) {
      const u = -len / 2 + (c + 0.5) * len / cols, front = nz === 1;
      if (opt.door && front && f === 0 && Math.abs(u) < 0.9) continue;
      const ww = ribbon ? len - 0.7 : 0.58, wh = ribbon ? 0.55 : 0.62, col = ((c + f + fi) % 3) ? COL.glass : COL.glass2, y = (opt.y0 || 0) + f * fh + fh * 0.58;
      if (nz !== 0) b.box(ww, wh, 0.06, col, u, y, nz * (off + 0.015)); else b.box(0.06, wh, ww, col, nx * (off + 0.015), y, u);
    }
  });
}
function bodyBox(b, w, h, d, wall, roof, opt = {}) {          // walls + flat roof + door + canopy
  b.box(w, h, d, wall, 0, h / 2, 0);
  b.box(w + 0.22, 0.16, d + 0.22, roof, 0, h + 0.08, 0);
  windowsOn(b, w, h, d, { door: true, ribbon: opt.ribbon });
  if (opt.door !== false) {
    b.box(0.95, 1.25, 0.08, COL.door, 0, 0.62, d / 2 + 0.03);
    b.box(1.9, 0.12, 0.95, opt.accent || COL.slate, 0, 1.55, d / 2 + 0.42);
  }
}

// ---------------------------------------------------------------- the scene factory
const TOWER_YAW = 0;
function prepareTower(gltf) {                                                     // scale to a fixed height, stand on the ground, centred
  const root = gltf.scene, box = new THREE.Box3().setFromObject(root), size = box.getSize(new THREE.Vector3()), k = TOWER_HEIGHT / size.y, c = box.getCenter(new THREE.Vector3());
  const holder = new THREE.Group(); root.scale.setScalar(k); root.position.set(-c.x * k, -box.min.y * k, -c.z * k); holder.add(root);
  holder.traverse(o => { if (o.isMesh) { o.castShadow = true; o.receiveShadow = true; o.userData.noPick = true; if (o.material) { o.material.roughness = 0.85; o.material.metalness = 0; } } });
  return holder;
}
export function createCampus3D(container, opts) {
  const POS = opts.positions, handlers = opts.handlers || {};
  const renderer = new THREE.WebGLRenderer({ antialias: true, powerPreference: 'high-performance' });
  if (!renderer.getContext()) throw new Error('WebGL not available');
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
  renderer.shadowMap.enabled = true; renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  container.appendChild(renderer.domElement);
  renderer.domElement.style.cssText = 'width:100%;height:100%;display:block;touch-action:none;outline:none';
  renderer.domElement.tabIndex = 0;

  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0xcfe0ea);
  scene.fog = new THREE.Fog(0xcfe0ea, 150, 290);
  const camera = new THREE.PerspectiveCamera(45, 1, 0.5, 600);
  camera.layers.enable(1);
  const controls = new OrbitControls(camera, renderer.domElement);
  controls.enableDamping = true; controls.dampingFactor = 0.08; controls.maxPolarAngle = 1.42; controls.minDistance = 10; controls.maxDistance = 170; controls.screenSpacePanning = false;

  scene.add(new THREE.HemisphereLight(0xffffff, 0x7a9a6a, 1.05));
  const sun = new THREE.DirectionalLight(0xfff1dc, 1.9);
  sun.position.set(-45, 80, 35); sun.castShadow = true; sun.shadow.mapSize.set(2048, 2048);
  Object.assign(sun.shadow.camera, { left: -72, right: 72, top: 58, bottom: -58, near: 20, far: 220 }); sun.shadow.bias = -0.0006; sun.shadow.normalBias = 0.04;
  scene.add(sun);

  // shared materials
  const solidMat = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.9, metalness: 0.0 });
  const glassMat = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.15, metalness: 0.2, transparent: true, opacity: 0.45 });
  const matCache = new Map(), geoCache = new Map();
  const M = (key, make) => { if (!matCache.has(key)) matCache.set(key, make()); return matCache.get(key); };
  const G = (key, make) => { if (!geoCache.has(key)) { const g = make(); g.userData.shared = true; geoCache.set(key, g); } return geoCache.get(key); };
  const lit = (c, extra) => M('l' + c + JSON.stringify(extra || {}), () => new THREE.MeshStandardMaterial(Object.assign({ color: c, roughness: 0.7 }, extra)));
  const glow = (c, op) => M('g' + c + op, () => new THREE.MeshBasicMaterial({ color: c, transparent: op < 1, opacity: op, depthWrite: op >= 1 }));

  const world = new THREE.Group(); scene.add(world);
  let staticGroup = null, dyn = null, staticSig = '', S = null, nodeInfo = [], roadInfo = [];
  const pickables = [], infoCounts = {};
  const labels = [];                                   // live sprites, resized each frame so text stays readable close up
  const anims = [];                                    // per-frame animations of dynamic objects
  let carBody, carCabin, route = null;

  const P = i => { const p = POS[i] || [500 + 380 * Math.cos(i * 2.4), 365 + 300 * Math.sin(i * 2.4)]; return { x: (p[0] - 500) * SCALE, z: (p[1] - 365) * SCALE }; };

  // ------------------------------------------------------------ text labels (sprites, cached)
  const labelCache = new Map();
  function labelTexture(lines) {
    const key = JSON.stringify(lines);
    if (labelCache.has(key)) return labelCache.get(key);
    if (labelCache.size > 220) { const first = labelCache.keys().next().value; labelCache.get(first).tex.dispose(); labelCache.delete(first); }
    const W = 320, H = lines.length > 1 ? 92 : 56, c = document.createElement('canvas'); c.width = W; c.height = H;
    const g = c.getContext('2d'); g.fillStyle = 'rgba(22,41,59,0.82)'; g.beginPath(); g.roundRect(2, 2, W - 4, H - 4, 14); g.fill();
    g.textAlign = 'center'; g.textBaseline = 'middle';
    lines.forEach((l, i) => { g.fillStyle = l.color || '#fff'; g.font = (l.bold === false ? '' : '600 ') + (l.size || 26) + 'px "Segoe UI", Arial, sans-serif'; g.fillText(l.text, W / 2, lines.length > 1 ? 28 + i * 34 : H / 2 + 1, W - 16); });
    const tex = new THREE.CanvasTexture(c); tex.colorSpace = THREE.SRGBColorSpace; tex.anisotropy = 4;
    const v = { tex, aspect: H / W }; labelCache.set(key, v); return v;
  }
  function label(lines, width, nodeId) {
    const { tex, aspect } = labelTexture(lines);
    const s = new THREE.Sprite(new THREE.SpriteMaterial({ map: tex, depthTest: false, transparent: true, fog: false }));
    s.userData.w = width; s.userData.aspect = aspect; s.scale.set(width, width * aspect, 1); labels.push(s); s.renderOrder = 20; if (nodeId !== undefined) s.userData.nodeId = nodeId; return s;
  }

  function loadTower() {                                                           // once; on success the static layer is rebuilt with the model
    if (towerTried) return; towerTried = true;
    new GLTFLoader().load(TOWER_URL, g => { towerScene = prepareTower(g); if (S) { staticSig = ''; api.update(lastCtx); } }, undefined, e => console.warn('Clock tower model not loaded, using the plain plaza:', e && e.message));
  }
  // ------------------------------------------------------------ static layer
  function layoutOf(n) {
    const name = n.name.toLowerCase();
    if (n.type === TYPE.GATE) return { kind: 'gate', r: 2.5 };
    if (n.type === TYPE.JUNCTION) return name.includes('plaza') ? { kind: 'plaza', r: 3.3 } : { kind: 'round', r: 1.8 };
    if (n.type === TYPE.SHELTER) return { kind: name.includes('cricket') ? 'cricket' : name.includes('sports') ? 'sports' : name.includes('parking') ? 'parking' : name.includes('convocation') ? 'convocation' : name.includes('hostel') ? 'field' : 'lawn', r: 3.8 };
    const k = /cafe|canteen/.test(name) ? 'cafe' : /library/.test(name) ? 'library' : /lecture/.test(name) ? 'lecture' : /hostel/.test(name) ? 'hostel' : /medical|clinic|health/.test(name) ? 'medical'
      : /admin/.test(name) ? 'admin' : /workshop|maintenance/.test(name) ? 'workshop' : /engineering/.test(name) ? 'engineering' : /computer/.test(name) ? 'cs' : /science|lab/.test(name) ? 'science' : 'office';
    return { kind: k, r: k === 'cafe' ? 3.9 : k === 'hostel' ? 3.5 : 3.2 };
  }

  function buildBuilding(b, n, kind, h, yaw) {
    const girls = /girls/i.test(n.name);
    b.push(0, 0, 0, yaw);
    if (kind === 'cafe') {                                                      // low glass-fronted cafe with striped awning and a terrace
      b.push(0, 0, -0.9, 0);
      b.box(4.2, 2.3, 2.3, 0xf0e2c6, 0, 1.15, 0); b.box(4.45, 0.18, 2.55, 0x8a4b2d, 0, 2.39, 0);
      windowsOn(b, 4.2, 2.3, 2.3, { door: false });
      b.box(3.4, 1.4, 0.05, COL.glass2, 0, 1.0, 1.16);                          // shop front
      for (let i = 0; i < 7; i++) b.box(0.55, 0.12, 1.5, i % 2 ? 0xffffff : 0xd9412e, -1.8 + i * 0.6, 2.05, 1.7, 0, -0.38);   // awning stripes
      b.box(0.9, 1.7, 0.06, COL.door, 1.55, 0.85, 1.17);
      b.box(2.2, 0.55, 0.1, 0x2d2926, 0, 2.95, 1.12); b.box(2.0, 0.4, 0.04, 0xf4d58d, 0, 2.95, 1.19);                   // sign board
      b.cyl(0.22, 0.22, 0.4, 0x6d4c41, 2.35, 2.75, -0.3);                       // chimney-like roof vent
      b.pop();
      b.box(4.9, 0.1, 2.6, 0xb98a5a, 0, 0.05, 1.45);                            // wooden terrace
      [[-1.5, 1.6], [0, 2.3], [1.5, 1.6]].forEach(([x, z], i) => {              // tables, chairs, umbrellas
        b.cyl(0.4, 0.4, 0.06, 0xffffff, x, 0.8, z); b.cyl(0.05, 0.05, 0.8, 0x555555, x, 0.4, z);
        [[-0.55, 0], [0.55, 0]].forEach(([dx]) => { b.box(0.38, 0.06, 0.38, 0x2f6f8f, x + dx, 0.45, z); b.box(0.38, 0.4, 0.05, 0x2f6f8f, x + dx, 0.7, z + 0.17); });
        if (i !== 1) { b.cyl(0.03, 0.03, 1.7, 0x888888, x, 0.85, z - 0.45); b.cone(1.0, 0.38, [0xe05d44, 0xf2b134, 0x4aa3a2][i], x, 1.8, z - 0.45, 12); }
      });
    } else if (kind === 'library') {
      bodyBox(b, 4.8, h, 3.1, 0xe9e1cf, 0x7a6a58, { door: false, accent: 0x7a6a58 });
      b.box(5.2, 0.35, 1.0, 0xdcd3bf, 0, 0.18, 2.0); b.box(4.8, 0.3, 0.8, 0xd3c9b3, 0, 0.5, 1.95);                    // steps
      for (let i = 0; i < 6; i++) b.cyl(0.17, 0.17, h - 0.4, 0xf6f1e3, -2.0 + i * 0.8, (h - 0.4) / 2 + 0.6, 2.0, 12);
      b.box(5.0, 0.3, 1.3, 0xe9e1cf, 0, h + 0.4, 2.0); b.prism(5.0, 0.95, 1.3, 0xd9cfb9, 0, h + 0.55, 2.0, 0);
      b.box(1.2, 1.8, 0.08, COL.door, 0, 1.4, 1.58);
      b.cyl(0.9, 1.0, 0.5, 0xd9cfb9, 0, h + 0.4, -0.3, 20); b.sphere(0.9, 0x6f9a8c, 0, h + 0.65, -0.3, 16, 8);          // small dome
    } else if (kind === 'lecture') {
      bodyBox(b, 5.0, h, 3.4, 0xd9cdb8, 0x5b6670, { accent: 0x8a5a44 });
      b.arch(5.0, 1.55, 0x6f7f8c, 0, h + 0.16, 0);
      b.box(2.6, 1.7, 0.08, COL.glass2, 0, 1.0, 1.76); b.box(0.12, 1.7, 0.1, 0x444444, 0, 1.0, 1.8);
    } else if (kind === 'hostel') {
      const hh = Math.min(h + 0.8, 6.2), wall = girls ? 0xe9cfd6 : 0xc9d3df;
      bodyBox(b, 4.4, hh, 2.8, wall, 0x6a5a5a, { accent: girls ? 0xb86a82 : 0x4a6b93 });
      b.push(1.4, 0, -2.0, 0); b.box(1.8, hh * 0.65, 1.4, wall, 0, hh * 0.325, 0); windowsOn(b, 1.8, hh * 0.65, 1.4); b.pop();      // side wing behind the main block
      for (let f = 1; f < Math.round(hh / 1.3); f++) b.box(4.0, 0.08, 0.55, 0xe8e8e8, 0, f * (hh / Math.round(hh / 1.3)), 1.65);   // balconies
    } else if (kind === 'medical') {
      bodyBox(b, 4.4, h, 3.0, 0xf5f5f2, 0x8fa3ad, { accent: 0xd33a3a });
      b.box(1.0, 0.3, 0.1, 0xd33a3a, 0, h * 0.75, 1.55); b.box(0.3, 1.0, 0.1, 0xd33a3a, 0, h * 0.75, 1.55);
      b.box(2.6, 0.14, 1.4, 0xffffff, -1.2, 2.1, 2.1); b.box(0.12, 2.1, 0.12, 0xaaaaaa, -2.4, 1.05, 2.7); b.box(0.12, 2.1, 0.12, 0xaaaaaa, 0.0, 1.05, 2.7);   // ambulance bay roof
      b.box(4.4, 0.25, 0.1, 0x3fa56f, 0, 0.9, 1.52);
    } else if (kind === 'admin') {
      bodyBox(b, 4.6, h, 3.0, 0xe7dcc9, 0x6b5546, { accent: 0x6b5546 });
      b.box(1.1, h + 2.6, 1.1, 0xe7dcc9, -1.6, (h + 2.6) / 2, -0.6); b.cone(0.95, 1.1, 0x6b5546, -1.6, h + 3.15, -0.6, 4, Math.PI / 4);
      b.box(0.7, 0.7, 0.05, 0xffffff, -1.6, h + 1.7, -0.02); b.cyl(0.03, 0.03, 3.0, 0xcccccc, 2.0, 1.5, 2.2); b.box(0.7, 0.4, 0.04, 0xd33a3a, 2.35, 2.7, 2.2);
    } else if (kind === 'workshop') {
      b.box(4.6, 2.0, 3.2, 0xb9b5ad, 0, 1.0, 0); windowsOn(b, 4.6, 2.0, 3.2, { door: true });
      for (let i = 0; i < 3; i++) b.prism(1.55, 0.8, 3.3, i % 2 ? 0x7a8590 : 0x8a95a0, -1.5 + i * 1.5, 2.0, 0);
      b.box(2.2, 1.6, 0.08, 0x59616a, 0.2, 0.8, 1.62);                                                              // roller door
      b.cyl(0.25, 0.3, 2.6, 0x8a5a44, 1.9, 2.6, -1.1, 10);
      b.box(1.8, 0.9, 0.8, 0xd9822b, -2.8, 0.45, 2.4); b.box(1.8, 0.9, 0.8, 0x3f6f8f, 2.6, 0.45, 2.5);                // containers
    } else if (kind === 'engineering') {
      bodyBox(b, 4.3, h, 3.2, 0xd8dce0, 0x5b6670, { accent: 0xe08a2e });
      b.box(4.4, 0.28, 3.3, 0xe08a2e, 0, h * 0.5, 0); b.box(1.1, h + 0.9, 1.1, COL.glass, 2.0, (h + 0.9) / 2, -1.4); b.box(1.25, 0.14, 1.25, 0xe08a2e, 2.0, h + 0.95, -1.4);
    } else if (kind === 'cs') {
      bodyBox(b, 4.2, h, 3.1, 0xc8d4de, 0x44525e, { ribbon: true, accent: 0x2e6f9a });
      b.cyl(0.07, 0.07, 0.9, 0x888888, 1.2, h + 0.6, -0.8); b.add(new THREE.ConeGeometry(0.55, 0.3, 14), 0xeeeeee, 1.2, h + 1.2, -0.8, 0, -0.5);
    } else if (kind === 'science') {
      bodyBox(b, 4.3, h, 3.1, 0xdfe3dc, 0x5b6670, { accent: 0x3d8f6f });
      b.cyl(0.7, 0.7, 1.3, 0xb9c2c8, -1.2, h + 0.85, -0.5, 16); b.cone(0.72, 0.4, 0x8a959c, -1.2, h + 1.7, -0.5, 16);
      b.box(0.35, 0.9, 0.35, 0x999999, 1.2, h + 0.6, -0.6); b.box(0.35, 0.7, 0.35, 0x999999, 0.5, h + 0.5, 0.5); b.box(4.4, 0.22, 3.2, 0x3d8f6f, 0, h * 0.45, 0);
    } else {
      bodyBox(b, 4.2, h, 3.1, 0xe3d5c1, COL.slate, { accent: 0x3f6f8f });
      b.box(0.9, 0.5, 0.9, 0x999999, -1, h + 0.4, -0.5); b.box(0.9, 0.5, 0.9, 0x999999, 0.9, h + 0.4, 0.4);
    }
    b.pop();
  }

  function buildShelterScenery(b, kind, r) {
    b.disc(r, COL.lawn, 0, 0.07, 0, 40);
    if (kind === 'cricket') {
      b.ring(2.9, 3.05, 0xffffff, 0, 0.14, 0); b.box(0.9, 0.04, 3.4, 0xdcc99a, 0, 0.14, 0);
      [-1.6, 1.6].forEach(z => [-0.15, 0, 0.15].forEach(x => b.box(0.04, 0.5, 0.04, 0xf3e8c9, x, 0.38, z)));
    } else if (kind === 'sports') {
      b.ring(2.0, 3.2, 0xb5533c, 0, 0.14, 0); b.disc(2.0, 0x86b968, 0, 0.12, 0, 36); b.box(0.04, 0.04, 3.4, 0xffffff, 0, 0.17, 0);
      [-1.5, 1.5].forEach(z => { b.box(0.05, 0.9, 0.05, 0xffffff, -0.5, 0.5, z); b.box(0.05, 0.9, 0.05, 0xffffff, 0.5, 0.5, z); b.box(1.05, 0.05, 0.05, 0xffffff, 0, 0.95, z); });
    } else if (kind === 'parking') {
      b.disc(r, 0x4a525a, 0, 0.09, 0, 40);
      for (let i = 0; i < 6; i++) b.box(0.06, 0.02, 1.1, 0xffffff, -2.2 + i * 0.88, 0.15, -2.6);
      [[-1.7, 0xc0392b], [-0.0, 0x2e6f9a], [1.7, 0xe0a100]].forEach(([x, c]) => { b.box(0.9, 0.3, 0.5, c, x, 0.3, -2.6, Math.PI / 2); b.box(0.5, 0.24, 0.42, 0xdde7ee, x, 0.57, -2.6, Math.PI / 2); });
    } else if (kind === 'convocation') {
      b.box(2.8, 0.4, 1.2, 0x8a6b4b, 0, 0.3, -2.5); b.box(2.9, 0.12, 1.3, 0xb53a3a, 0, 0.55, -2.5);
      [-1.3, 1.3].forEach(x => b.box(0.1, 1.8, 0.1, 0xcccccc, x, 1.4, -2.9)); b.box(3.0, 0.1, 1.5, 0xf4efe4, 0, 2.3, -2.6);
      b.box(0.9, 0.03, 3.6, 0xb53a3a, 0, 0.15, -0.2);
    } else if (kind === 'field') {
      b.ring(0.7, 0.78, 0xffffff, 0, 0.14, 0, 28); b.box(5.4, 0.03, 0.06, 0xffffff, 0, 0.14, 0); b.box(0.06, 0.03, 4.4, 0xffffff, 0, 0.14, 0);
      [-1, 1].forEach(s => { b.box(0.05, 0.8, 0.05, 0xffffff, s * 2.8, 0.45, -0.5); b.box(0.05, 0.8, 0.05, 0xffffff, s * 2.8, 0.45, 0.5); b.box(0.05, 0.05, 1.05, 0xffffff, s * 2.8, 0.85, 0); });
    } else {
      b.ring(r - 0.25, r - 0.05, 0xe9e2cc, 0, 0.14, 0);
      [[-2.6, 2.0, 0xe56b8a], [2.5, 2.2, 0xf2b134], [-2.4, -2.3, 0xb36bd1]].forEach(([x, z, c]) => { b.cyl(0.55, 0.6, 0.18, 0x7a5a3a, x, 0.15, z, 12); b.cyl(0.47, 0.47, 0.2, c, x, 0.22, z, 12); });
    }
  }

  function buildGate(b, yaw) {
    b.push(0, 0, 0, yaw);
    b.disc(2.5, COL.apron, 0, 0.07, 0, 24);
    [-1.9, 1.9].forEach(x => { b.box(0.7, 3.4, 0.7, 0xd4c9b1, x, 1.7, 0); b.box(0.9, 0.2, 0.9, 0x8a7a66, x, 3.5, 0); });
    b.box(4.9, 0.6, 0.8, 0x2f4a66, 0, 3.15, 0); b.box(3.4, 0.38, 0.05, 0xf4d58d, 0, 3.15, 0.43);
    b.box(1.3, 1.6, 1.3, 0xe3d5c1, 2.7, 0.8, -1.4); b.box(1.5, 0.14, 1.5, 0x6b5546, 2.7, 1.7, -1.4); b.box(0.6, 0.5, 0.05, COL.glass2, 2.7, 1.1, -0.74);
    b.box(1.8, 0.12, 0.12, 0xd33a3a, -0.9, 1.1, 0.6); b.box(0.4, 0.12, 0.13, 0xffffff, -1.5, 1.1, 0.6); b.box(0.4, 0.12, 0.13, 0xffffff, -0.5, 1.1, 0.6); b.box(0.15, 1.1, 0.15, 0x555555, -1.9, 0.55, 0.6);
    b.pop();
  }

  function buildStatic(snapshot) {
    if (staticGroup) { world.remove(staticGroup); staticGroup.traverse(o => { if (o.geometry && !o.userData.shared) o.geometry.dispose(); }); }
    pickables.length = 0; nodeInfo = []; roadInfo = [];
    Object.assign(infoCounts, { buildings: 0, gates: 0, junctions: 0, shelters: 0, roads: 0, trees: 0, benches: 0, lamps: 0, hasCafe: 0, hasAuditorium: 0 });
    staticGroup = new THREE.Group(); world.add(staticGroup);
    const solid = new Batch(), glass = new Batch(), rand = rng(20261219);

    // ground
    const gTex = (() => { const c = document.createElement('canvas'); c.width = c.height = 256; const g = c.getContext('2d'); g.fillStyle = '#7fa56e'; g.fillRect(0, 0, 256, 256); const r = rng(7);
      for (let i = 0; i < 2600; i++) { g.fillStyle = `rgba(${60 + r() * 50},${110 + r() * 60},${50 + r() * 40},0.18)`; g.fillRect(r() * 256, r() * 256, 2 + r() * 4, 2 + r() * 4); }
      const t = new THREE.CanvasTexture(c); t.wrapS = t.wrapT = THREE.RepeatWrapping; t.repeat.set(30, 22); t.colorSpace = THREE.SRGBColorSpace; return t; })();
    const ground = new THREE.Mesh(new THREE.PlaneGeometry(320, 240), new THREE.MeshStandardMaterial({ map: gTex, roughness: 1 }));
    ground.rotation.x = -Math.PI / 2; ground.position.y = -0.3; ground.receiveShadow = true; staticGroup.add(ground);
    const plate = new THREE.Mesh(new THREE.BoxGeometry(112, 0.4, 86), new THREE.MeshStandardMaterial({ color: COL.plate, roughness: 1 }));
    plate.position.y = -0.2; plate.receiveShadow = true; staticGroup.add(plate);
    const border = new THREE.Mesh(new THREE.BoxGeometry(113.2, 0.3, 87.2), new THREE.MeshStandardMaterial({ color: 0xcfd4cf, roughness: 1 }));
    border.position.y = -0.3; border.receiveShadow = true; staticGroup.add(border);

    const nodes = snapshot.nodes, edges = snapshot.edges;
    // layout info and orientation (first road decides which way the front faces)
    nodes.forEach(n => { const L = layoutOf(n), p = P(n.id); nodeInfo[n.id] = Object.assign({ x: p.x, z: p.z, yaw: 0, top: 3, id: n.id }, L); });
    edges.forEach(e => {
      [[e.u, e.v], [e.v, e.u]].forEach(([a, c]) => { const A = nodeInfo[a], C = nodeInfo[c]; if (A.yawSet) return; A.yaw = Math.atan2(C.x - A.x, C.z - A.z); A.yawSet = true; });
    });

    // roads
    const dashAt = [];
    edges.forEach((e, idx) => {
      const A = nodeInfo[e.u], C = nodeInfo[e.v], dx = C.x - A.x, dz = C.z - A.z, L = Math.hypot(dx, dz), ux = dx / L, uz = dz / L;
      const s0 = A.r - 0.2, s1 = L - C.r + 0.2, len = s1 - s0; if (len < 0.5) { roadInfo[idx] = null; return; }
      const mid = (s0 + s1) / 2, cx = A.x + ux * mid, cz = A.z + uz * mid, ry = -Math.atan2(dz, dx), y = 0.05 + idx * 0.0012;
      solid.box(len, 0.1, 3.0, COL.sidewalk, cx, y, cz, ry);
      solid.box(len, 0.12, 2.0, COL.asphalt, cx, y + 0.02, cz, ry);
      infoCounts.roads++;
      roadInfo[idx] = { e, idx, cx, cz, ry, len, ux, uz, s0, s1, A, C };
      const hit = new THREE.Mesh(new THREE.BoxGeometry(len, 0.9, 3.0), new THREE.MeshBasicMaterial({ visible: false })); hit.position.set(cx, 0.45, cz); hit.rotation.y = ry;
      hit.userData.edge = [e.u, e.v]; hit.layers.enable(1); staticGroup.add(hit); pickables.push(hit);
      for (let t = 0.8; t < len - 0.6; t += 1.7) dashAt.push({ x: A.x + ux * (s0 + t), z: A.z + uz * (s0 + t), ry, y: y + 0.09, idx });
    });
    const nearOtherRoad = (x, z, skip, d) => roadInfo.some(r => r && r.idx !== skip && distSeg(x, z, r.A.x, r.A.z, r.C.x, r.C.z) < d);
    dashAt.forEach(d => { if (!nearOtherRoad(d.x, d.z, d.idx, 1.7) && !nodeInfo.some(n => Math.hypot(n.x - d.x, n.z - d.z) < n.r + 0.2)) solid.box(0.9, 0.02, 0.12, 0xf2f2ea, d.x, d.y, d.z, d.ry); });

    // locations
    nodes.forEach(n => {
      const I = nodeInfo[n.id];
      solid.push(I.x, 0, I.z, 0);
      if (n.type === TYPE.BUILDING) {
        infoCounts.buildings++;
        solid.disc(I.r, COL.apron, 0, 0.07, 0, 28);
        const h = Math.min(2.4 + n.pop / 140, 5.6); I.top = h + (I.kind === 'admin' ? 3.4 : I.kind === 'cafe' ? 3.3 : 1.6);
        if (I.kind === 'cafe') infoCounts.hasCafe = 1;
        buildBuilding(solid, n, I.kind, h, I.yaw);
      } else if (n.type === TYPE.GATE) {
        infoCounts.gates++; I.top = 4.3; buildGate(solid, I.yaw);
      } else if (n.type === TYPE.JUNCTION) {
        infoCounts.junctions++; I.top = 1.6;
        if (I.kind === 'plaza') {
          solid.disc(I.r, 0xd9d3c4, 0, 0.07, 0, 36); solid.ring(2.2, 2.35, 0xb5ad9a, 0, 0.14, 0, 36); I.top = 3;
          if (towerScene) { I.top = TOWER_HEIGHT + 0.5; I.tower = true; }                // the model replaces the fountain
          else {                                                                          // fallback fountain while the model loads or if it is missing
            solid.cyl(1.25, 1.3, 0.4, 0xcfc8b8, 0, 0.3, 0, 24); solid.cyl(1.05, 1.05, 0.42, 0x6fb7d9, 0, 0.31, 0, 24);
            solid.cyl(0.18, 0.25, 1.4, 0xcfc8b8, 0, 1.0, 0, 10); solid.sphere(0.3, 0x8fd0ee, 0, 1.8, 0);
            loadTower();
          }
          for (let i = 0; i < 6; i++) { const a = i / 6 * Math.PI * 2 + 0.5; benchBatch.push({ x: I.x + Math.cos(a) * 2.7, z: I.z + Math.sin(a) * 2.7, ry: -a - Math.PI / 2 }); }
        } else {
          solid.disc(I.r, COL.asphalt, 0, 0.1, 0, 24); solid.disc(0.85, 0x86b36e, 0, 0.14, 0, 18); solid.cyl(0.1, 0.12, 0.7, COL.trunk, 0, 0.5, 0, 6); solid.sphere(0.6, 0x4f9157, 0, 1.1, 0, 8, 6);
        }
      } else {
        infoCounts.shelters++; I.top = 3.2; buildShelterScenery(solid, I.kind, I.r);
      }
      solid.pop();
      const hitMesh = new THREE.Mesh(new THREE.CylinderGeometry(I.r * 0.95, I.r * 0.95, Math.max(I.top, 1.5) + 0.5, 12), new THREE.MeshBasicMaterial({ visible: false }));
      hitMesh.position.set(I.x, (Math.max(I.top, 1.5) + 0.5) / 2, I.z); hitMesh.userData.nodeId = n.id; hitMesh.layers.enable(1); staticGroup.add(hitMesh); pickables.push(hitMesh);
    });

    if (towerScene) {                                                            // clock tower on the Central Plaza node only
      const pl = nodes.find(n => n.type === TYPE.JUNCTION && /plaza/i.test(n.name)), Ip = pl && nodeInfo[pl.id];
      if (Ip) { const t = towerScene.clone(true); t.position.set(Ip.x, 0.1, Ip.z); t.rotation.y = TOWER_YAW; staticGroup.add(t); infoCounts.towerModel = 1; }
    }
    // auditorium landmark beside "Auditorium Lawn" (scenery; clicking it selects the lawn)
    const lawn = nodes.find(n => /auditorium/i.test(n.name));
    const aud = { x: 0, z: 0 };
    if (lawn) {
      const Lw = nodeInfo[lawn.id]; aud.x = Lw.x - 9.5; aud.z = Lw.z - 11.0; const yaw = Math.atan2(Lw.x - aud.x, Lw.z - aud.z);
      infoCounts.hasAuditorium = 1;
      solid.push(aud.x, 0, aud.z, yaw);
      solid.disc(5.4, COL.apron, 0, 0.07, 0, 36);
      solid.add(new THREE.CylinderGeometry(4.0, 4.0, 4.2, 28, 1, false, Math.PI / 2, Math.PI), 0xd9d0c0, 0, 2.1, -1.2);    // fan-shaped hall (half drum, curved side at the back)
      solid.box(8.0, 4.2, 0.01, 0xd9d0c0, 0, 2.1, -1.2);
      solid.add(new THREE.CylinderGeometry(4.15, 4.15, 0.3, 28, 1, false, Math.PI / 2, Math.PI), 0x5b6670, 0, 4.35, -1.2);
      solid.box(8.3, 0.3, 0.01, 0x5b6670, 0, 4.35, -1.2);
      solid.box(6.2, 3.0, 2.6, 0xe6ddcc, 0, 1.5, 0); solid.box(6.5, 0.22, 2.9, 0x7a6a58, 0, 3.1, 0);                          // foyer
      for (let i = 0; i < 5; i++) solid.cyl(0.2, 0.2, 2.9, 0xf6f1e3, -2.4 + i * 1.2, 1.45, 1.9, 12);                              // portico columns
      solid.box(6.4, 0.25, 1.1, 0xe6ddcc, 0, 3.0, 1.75);
      glass.box(4.4, 1.9, 0.06, COL.glass2, 0, 1.2, 1.33);
      solid.box(5.0, 0.6, 0.12, 0x2d2926, 0, 3.7, 1.34); solid.box(4.5, 0.42, 0.04, 0xf4d58d, 0, 3.7, 1.41);
      solid.pop();
      // short paved path between the auditorium and the lawn
      const d0 = Math.hypot(Lw.x - aud.x, Lw.z - aud.z), ux = (Lw.x - aud.x) / d0, uz = (Lw.z - aud.z) / d0, s0 = 5.3, s1 = d0 - Lw.r + 0.2;
      if (s1 > s0) solid.box(s1 - s0, 0.1, 1.8, COL.sidewalk, aud.x + ux * (s0 + s1) / 2, 0.06, aud.z + uz * (s0 + s1) / 2, -Math.atan2(uz, ux));
      const hit = new THREE.Mesh(new THREE.CylinderGeometry(5, 5, 5, 12), new THREE.MeshBasicMaterial({ visible: false })); hit.position.set(aud.x, 2.5, aud.z); hit.userData.nodeId = lawn.id; hit.layers.enable(1); staticGroup.add(hit); pickables.push(hit);
      nodeInfo.aud = { x: aud.x, z: aud.z, top: 6 };
    }

    // benches and lamps beside the roads
    const lampAt = [];
    roadInfo.forEach(r => {
      if (!r) return;
      const side = [1, -1];
      const ts = r.len > 16 ? [0.28, 0.5, 0.72] : r.len > 9 ? [0.33, 0.67] : [0.5];
      ts.forEach((t, k) => {
        const s = side[(r.idx + k) % 2], px = r.A.x + r.ux * (r.s0 + r.len * t) + (-r.uz) * s * 2.2, pz = r.A.z + r.uz * (r.s0 + r.len * t) + r.ux * s * 2.2;
        if (!nearOtherRoad(px, pz, r.idx, 2.1) && !nodeInfo.some(n => Math.hypot(n.x - px, n.z - pz) < n.r + 0.6)) benchBatch.push({ x: px, z: pz, ry: -Math.atan2(r.uz, r.ux) + (s > 0 ? Math.PI : 0) });
      });
      [0.18, 0.5, 0.82].forEach((t, k) => {
        if (r.len < 9 && k !== 1) return; const s = -side[(r.idx + k) % 2], px = r.A.x + r.ux * (r.s0 + r.len * t) + (-r.uz) * s * 1.85, pz = r.A.z + r.uz * (r.s0 + r.len * t) + r.ux * s * 1.85;
        if (!nearOtherRoad(px, pz, r.idx, 1.9) && !nodeInfo.some(n => Math.hypot(n.x - px, n.z - pz) < n.r + 0.4)) lampAt.push({ x: px, z: pz });
      });
    });
    // cafe terrace benches / the plaza ring are already in benchBatch; add a few around the cafe and library
    nodes.forEach(n => { const I = nodeInfo[n.id]; if (I.kind === 'library') [-1, 1].forEach(s => benchBatch.push({ x: I.x + Math.cos(I.yaw) * s * 2.9 + Math.sin(I.yaw) * 1.9, z: I.z - Math.sin(I.yaw) * s * 2.9 + Math.cos(I.yaw) * 1.9, ry: I.yaw })); });

    // trees (instanced): random scatter that stays off roads, aprons and the auditorium
    const keepOut = (x, z) => nodeInfo.some(n => Math.hypot(n.x - x, n.z - z) < n.r + 1.3) || roadInfo.some(r => r && distSeg(x, z, r.A.x, r.A.z, r.C.x, r.C.z) < 3.0)
      || (lawn && Math.hypot(aud.x - x, aud.z - z) < 7.0) || benchBatch.some(q => Math.hypot(q.x - x, q.z - z) < 1.1) || lampAt.some(q => Math.hypot(q.x - x, q.z - z) < 0.8);
    const trees = [];
    for (let i = 0; i < 3600 && trees.length < 230; i++) {
      const x = (rand() - 0.5) * 104, z = (rand() - 0.5) * 80;
      if (keepOut(x, z) || trees.some(t => Math.hypot(t.x - x, t.z - z) < 2.3)) continue;
      trees.push({ x, z, pine: rand() < 0.45, s: 0.8 + rand() * 0.7, tint: 0.75 + rand() * 0.5, hue: rand() });
    }
    infoCounts.trees = trees.length;
    const pineG = (() => { const t = new Batch(); t.cyl(0.12, 0.17, 0.9, COL.trunk, 0, 0.45, 0, 7); t.cone(1.15, 1.6, 0x2f6b43, 0, 1.45, 0, 9); t.cone(0.9, 1.4, 0x3a7a4d, 0, 2.2, 0, 9); t.cone(0.62, 1.2, 0x468a58, 0, 2.9, 0, 9); return mergeGeometries(t.parts, false); })();
    const roundG = (() => { const t = new Batch(); t.cyl(0.14, 0.2, 1.4, COL.trunk, 0, 0.7, 0, 7); t.sphere(1.2, 0x4f9157, 0, 2.2, 0, 9, 7); t.sphere(0.8, 0x5da064, 0.7, 1.8, 0.3, 8, 6); t.sphere(0.7, 0x468a58, -0.6, 2.7, -0.2, 8, 6); return mergeGeometries(t.parts, false); })();
    const treeMat = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.95 });
    [[pineG, trees.filter(t => t.pine)], [roundG, trees.filter(t => !t.pine)]].forEach(([geo, list]) => {
      const im = new THREE.InstancedMesh(geo, treeMat, Math.max(list.length, 1)); im.count = list.length; im.castShadow = true; im.receiveShadow = true;
      const m = new THREE.Matrix4(), q = new THREE.Quaternion(), c = new THREE.Color();
      list.forEach((t, i) => { q.setFromEuler(new THREE.Euler(0, t.hue * 6.28, 0)); m.compose(new THREE.Vector3(t.x, 0, t.z), q, new THREE.Vector3(t.s, t.s * (0.9 + t.hue * 0.3), t.s)); im.setMatrixAt(i, m); c.setRGB(0.85 + t.tint * 0.3, 0.9 + t.tint * 0.25 + (t.hue - 0.5) * 0.1, 0.85 + t.tint * 0.2); im.setColorAt(i, c); });
      im.instanceMatrix.needsUpdate = true; staticGroup.add(im);
    });
    // benches
    const benchG = (() => { const t = new Batch(); t.box(1.5, 0.08, 0.46, COL.wood, 0, 0.46, 0); t.box(1.5, 0.42, 0.07, COL.wood, 0, 0.8, -0.2, 0, -0.12); t.box(0.08, 0.46, 0.42, COL.metal, -0.62, 0.23, 0); t.box(0.08, 0.46, 0.42, COL.metal, 0.62, 0.23, 0); return mergeGeometries(t.parts, false); })();
    const benchMesh = new THREE.InstancedMesh(benchG, new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.8 }), Math.max(benchBatch.length, 1)); benchMesh.count = benchBatch.length; benchMesh.castShadow = true;
    benchBatch.forEach((q, i) => { const m = new THREE.Matrix4().compose(new THREE.Vector3(q.x, 0.05, q.z), new THREE.Quaternion().setFromEuler(new THREE.Euler(0, q.ry, 0)), new THREE.Vector3(1, 1, 1)); benchMesh.setMatrixAt(i, m); });
    staticGroup.add(benchMesh); infoCounts.benches = benchBatch.length;
    // lamps
    const lampG = (() => { const t = new Batch(); t.cyl(0.05, 0.07, 2.7, 0x40464c, 0, 1.35, 0, 6); t.box(0.34, 0.12, 0.34, 0xf7e7a8, 0, 2.75, 0); t.cone(0.3, 0.2, 0x40464c, 0, 2.92, 0, 6); return mergeGeometries(t.parts, false); })();
    const lampMesh = new THREE.InstancedMesh(lampG, new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.6, emissive: 0x332a10 }), Math.max(lampAt.length, 1)); lampMesh.count = lampAt.length; lampMesh.castShadow = true;
    lampAt.forEach((q, i) => lampMesh.setMatrixAt(i, new THREE.Matrix4().makeTranslation(q.x, 0.05, q.z))); staticGroup.add(lampMesh); infoCounts.lamps = lampAt.length;

    const sm = solid.mesh(solidMat); if (sm) { sm.userData.shared = false; staticGroup.add(sm); }
    const gm = glass.mesh(glassMat); if (gm) { gm.castShadow = false; staticGroup.add(gm); }
    benchBatch.length = 0;
    // cars share two instanced meshes (bodies + cabins) used for traffic on loaded roads
    const bodyG = new THREE.BoxGeometry(0.95, 0.28, 0.48); bodyG.translate(0, 0.26, 0);
    const cabG = new THREE.BoxGeometry(0.5, 0.24, 0.42); cabG.translate(-0.05, 0.52, 0);
    carBody = new THREE.InstancedMesh(bodyG, new THREE.MeshStandardMaterial({ roughness: 0.5 }), 500); carCabin = new THREE.InstancedMesh(cabG, new THREE.MeshStandardMaterial({ color: 0xdde7ee, roughness: 0.3 }), 500);
    [carBody, carCabin].forEach(m => { m.count = 0; m.castShadow = true; staticGroup.add(m); });
    staticGroup.userData.sigDone = true;
  }
  const benchBatch = [];
  function distSeg(px, pz, ax, az, bx, bz) { const dx = bx - ax, dz = bz - az, t = Math.max(0, Math.min(1, ((px - ax) * dx + (pz - az) * dz) / (dx * dx + dz * dz))); return Math.hypot(px - (ax + t * dx), pz - (az + t * dz)); }

  // ------------------------------------------------------------ dynamic layer
  const mk = (geo, mat, x, y, z) => { const m = new THREE.Mesh(geo, mat); m.position.set(x, y, z); m.castShadow = true; return m; };
  const boxG = (w, h, d) => G(`b${w},${h},${d}`, () => new THREE.BoxGeometry(w, h, d));
  const cylG = (r, h, s = 12) => G(`c${r},${h},${s}`, () => new THREE.CylinderGeometry(r, r, h, s));
  const coneG = (r, h, s = 10) => G(`n${r},${h},${s}`, () => new THREE.ConeGeometry(r, h, s));
  const sphG = r => G(`s${r}`, () => new THREE.SphereGeometry(r, 12, 9));

  function incidentModel(type, sev) {
    const g = new THREE.Group(), k = 0.75 + sev * 0.12;
    const fire = lit(0xff6a13, { emissive: 0xff4a00, emissiveIntensity: 1.3 }), fire2 = lit(0xffc533, { emissive: 0xffa000, emissiveIntensity: 1.2 });
    if (type === 0) {                                                            // fire
      [[0, 0, 1.3, fire], [0.45, 0.25, 0.9, fire2], [-0.4, -0.2, 0.8, fire2], [0.1, -0.5, 0.6, fire]].forEach(([x, z, h, mat], i) => { const c = mk(coneG(0.42 * k, h * k * 1.4, 7), mat, x * k, h * k * 0.7, z * k); g.add(c); anims.push(t => { c.scale.y = 1 + Math.sin(t * 9 + i * 1.7) * 0.18; c.scale.x = c.scale.z = 1 + Math.cos(t * 7 + i) * 0.08; }); });
      g.add(mk(cylG(0.8 * k, 0.05, 14), lit(0x2b2b2b), 0, 0.03, 0));
    } else if (type === 1 || type === 6) {                                      // gas leak / chemical spill
      const col = type === 1 ? 0xd7e35a : 0x9b59d0;
      for (let i = 0; i < 4; i++) { const s = mk(sphG(0.55 * k), glow(col, 0.45), Math.cos(i * 1.9) * 0.6 * k, 0.9 + i * 0.35, Math.sin(i * 1.9) * 0.6 * k); s.castShadow = false; g.add(s); anims.push(t => { s.position.y = 0.9 + i * 0.35 + Math.sin(t * 1.5 + i) * 0.12; }); }
      g.add(mk(cylG(0.9 * k, 0.04, 16), glow(col, 0.55), 0, 0.04, 0)); if (type === 6) g.add(mk(cylG(0.25, 0.7, 10), lit(0x2f8f5f), 0.9, 0.35, 0.3));
    } else if (type === 2) {                                                     // structural damage: rubble + tape
      for (let i = 0; i < 7; i++) { const m = mk(boxG(0.5, 0.35, 0.4), lit(i % 2 ? 0x8d8d8d : 0x6f6f6f), Math.cos(i * 2.1) * 0.7 * k, 0.2 + (i % 3) * 0.15, Math.sin(i * 2.1) * 0.6 * k); m.rotation.set(i, i * 1.3, 0); g.add(m); }
      g.add(mk(boxG(0.06, 1.3, 0.06), lit(0xe0a100), 1.2, 0.65, 0)); g.add(mk(boxG(0.06, 1.3, 0.06), lit(0xe0a100), -1.2, 0.65, 0)); g.add(mk(boxG(2.4, 0.1, 0.03), lit(0xe0a100), 0, 1.1, 0));
    } else if (type === 3 || type === 4) {                                       // medical / trapped persons: beacon + sign
      g.add(mk(cylG(0.06, 1.9, 6), lit(0x666666), 0, 0.95, 0));
      const beacon = mk(cylG(0.28, 0.4, 12), glow(type === 3 ? 0x2d7ff9 : 0xff2d2d, 1), 0, 2.05, 0); g.add(beacon);
      anims.push(t => { beacon.scale.setScalar(0.85 + 0.35 * Math.abs(Math.sin(t * 5))); });
      g.add(mk(boxG(0.8, 0.8, 0.06), lit(type === 3 ? 0xffffff : 0xffb000), 0, 1.5, 0.1)); g.add(mk(boxG(0.5, 0.14, 0.08), lit(type === 3 ? 0xd33a3a : 0x222222), 0, 1.5, 0.12)); g.add(mk(boxG(0.14, 0.5, 0.08), lit(type === 3 ? 0xd33a3a : 0x222222), 0, 1.5, 0.12));
    } else if (type === 5) {                                                     // flooding
      const w = mk(cylG(1.5 * k, 0.08, 24), glow(0x3d8fe0, 0.6), 0, 0.1, 0); w.castShadow = false; g.add(w); anims.push(t => { w.scale.setScalar(1 + Math.sin(t * 2) * 0.04); });
      g.add(mk(cylG(1.1 * k, 0.1, 24), glow(0x8cc4f5, 0.45), 0.2, 0.16, 0.1));
    } else {                                                                     // other: warning cone
      g.add(mk(coneG(0.35, 0.9, 10), lit(0xff7a00), 0, 0.45, 0)); g.add(mk(cylG(0.3, 0.06, 10), lit(0xffffff), 0, 0.45, 0));
    }
    return g;
  }

  function vehicleModel(type, busy) {
    const g = new THREE.Group(), body = [0xc62828, 0xffffff, 0x546e7a, 0xf2c200, 0x1d4f91][type] || 0x888888;
    g.add(mk(boxG(1.9, 0.55, 0.85), lit(body), 0, 0.5, 0)); g.add(mk(boxG(0.6, 0.45, 0.8), lit(type === 1 ? 0xffffff : body), 0.85, 0.95, 0)); g.add(mk(boxG(0.05, 0.3, 0.7), lit(0x9ad4f5), 1.16, 0.97, 0));
    [[-0.6, 0.42], [0.6, 0.42], [-0.6, -0.42], [0.6, -0.42]].forEach(([x, z]) => { const w = mk(cylG(0.22, 0.14, 10), lit(0x222222), x, 0.22, z); w.rotation.x = Math.PI / 2; g.add(w); });
    if (type === 0) { g.add(mk(boxG(1.4, 0.1, 0.12), lit(0xcfd4d8), -0.2, 1.0, 0)); g.add(mk(boxG(0.1, 0.45, 0.8), lit(0xffffff), -0.9, 0.9, 0)); }
    if (type === 1) { g.add(mk(boxG(0.7, 0.14, 0.88), lit(0xd33a3a), -0.3, 0.76, 0)); g.add(mk(boxG(0.14, 0.7, 0.88), lit(0xd33a3a), -0.3, 0.76, 0)); }
    if (type === 3) g.add(mk(cylG(0.2, 0.55, 10), lit(0x555555), -0.4, 1.0, 0.2));
    const light = mk(boxG(0.5, 0.12, 0.3), glow(type === 4 ? 0x2d7ff9 : 0xff3b30, 1), 0.85, 1.25, 0); g.add(light); if (busy) anims.push(t => { light.visible = Math.sin(t * 10) > 0; });
    return g;
  }

  function rebuildDynamic(ctx) {
    if (dyn) { world.remove(dyn); dyn.traverse(o => { if (o.geometry && !o.geometry.userData.shared) o.geometry.dispose(); if (o.material && o.material.isSpriteMaterial) o.material.dispose(); }); }
    dyn = new THREE.Group(); world.add(dyn); anims.length = 0; labels.length = 0; route = null;
    const nodes = S.nodes, curIdx = { n: 0 };
    let incidentMarkers = 0, vehicles = 0;
    const nodeMeshes = [];
    // road conditions
    let carN = 0, blockedN = 0, hazardN = 0; const cm = new THREE.Matrix4(), cc = new THREE.Color(), palette = [0xc0392b, 0x2e6f9a, 0xe0a100, 0xf2f2f2, 0x4a4a4a, 0x2e8b6a, 0x8e44ad];
    roadInfo.forEach(r => {
      if (!r) return; const e = S.edges[r.idx];                               // always the newest snapshot, never the one the static layer was built from
      if (e.st !== 0) { const o = mk(boxG(r.len * 0.96, 0.05, 0.42), glow(ROAD_STATUS_COLOR[e.st], 1), r.cx, 0.2 + r.idx * 0.0012, r.cz); o.rotation.y = r.ry; o.castShadow = false; dyn.add(o); }
      if (e.st === 2) {                                                         // blocked: striped barriers and cones
        blockedN++;
        [-1, 1].forEach(s => { const px = r.cx + r.ux * s * 0.9, pz = r.cz + r.uz * s * 0.9; for (let i = 0; i < 5; i++) { const seg = mk(boxG(0.14, 0.2, 0.42), lit(i % 2 ? 0xffffff : 0xd33a3a), px, 0.85, pz + 0); seg.position.set(px - r.uz * (i - 2) * 0.4, 0.85, pz + r.ux * (i - 2) * 0.4); seg.rotation.y = r.ry; dyn.add(seg); }
          [-0.7, 0.7].forEach(o => dyn.add(mk(boxG(0.08, 0.7, 0.08), lit(0x555555), px - r.uz * o * 1.6, 0.4, pz + r.ux * o * 1.6))); });
        [-0.8, 0, 0.8].forEach((o, i) => dyn.add(mk(coneG(0.2, 0.55), lit(0xff6a13), r.cx - r.uz * o * 1.1 + r.ux * 1.9, 0.3, r.cz + r.ux * o * 1.1 + r.uz * 1.9)));
      } else if (e.st === 3) {                                                  // hazardous: cones and a warning sign
        hazardN++;
        [-1.3, -0.4, 0.4, 1.3].forEach((o, i) => dyn.add(mk(coneG(0.2, 0.6), lit(i % 2 ? 0x8e44ad : 0xf2c200), r.cx + r.ux * o * 1.2, 0.35, r.cz + r.uz * o * 1.2)));
        const sign = mk(coneG(0.55, 0.12, 3), lit(0xf2c200), r.cx - r.uz * 1.4, 1.5, r.cz + r.ux * 1.4); sign.rotation.x = Math.PI / 2; sign.rotation.z = r.ry; dyn.add(sign); dyn.add(mk(boxG(0.06, 1.5, 0.06), lit(0x555555), r.cx - r.uz * 1.4, 0.75, r.cz + r.ux * 1.4));
      }
      const frac = Math.min(e.load / Math.max(e.cap, 1), 1), n = e.st === 2 ? 0 : Math.min(Math.round(frac * 5) + (e.st === 1 ? 2 : 0), 7);
      for (let i = 0; i < n && carN < 500; i++) {                              // cars on loaded or congested roads
        const t = (i + 0.5) / n, lane = (i % 2 ? 0.5 : -0.5), s = r.s0 + 1.0 + (r.len - 2.0) * t, dir = i % 2 ? 1 : -1;
        const x = r.A.x + r.ux * s - r.uz * lane, z = r.A.z + r.uz * s + r.ux * lane, ry = -Math.atan2(r.uz, r.ux) + (dir > 0 ? 0 : Math.PI);
        cm.compose(new THREE.Vector3(x, 0.12, z), new THREE.Quaternion().setFromEuler(new THREE.Euler(0, ry, 0)), new THREE.Vector3(1, 1, 1));
        carBody.setMatrixAt(carN, cm); carCabin.setMatrixAt(carN, cm); carBody.setColorAt(carN, cc.set(palette[(r.idx + i) % palette.length])); carN++;
      }
    });
    carBody.count = carCabin.count = carN; carBody.instanceMatrix.needsUpdate = carCabin.instanceMatrix.needsUpdate = true; if (carBody.instanceColor) carBody.instanceColor.needsUpdate = true;
    if (ctx.sel.edge) {                                                          // selected road highlight
      const r = roadInfo.find(q => q && q.e.u === ctx.sel.edge.u && q.e.v === ctx.sel.edge.v), re = r && S.edges[r.idx];
      if (r) { const o = mk(boxG(r.len, 0.07, 2.6), glow(0x1c7ef2, 0.55), r.cx, 0.24, r.cz); o.rotation.y = r.ry; o.castShadow = false; dyn.add(o); const l = label([{ text: 'distance ' + re.d + ', load ' + re.load + '/' + re.cap, size: 24 }], 6.5); l.position.set(r.cx, 2.2, r.cz); dyn.add(l); }
    }

    // shelters: tents by occupancy, gauge post, unsafe tape
    const sheltAt = {}; S.shelters.forEach(s => sheltAt[s.loc] = s);
    nodes.forEach(n => {
      const I = nodeInfo[n.id], sh = sheltAt[n.id];
      if (n.type === TYPE.SHELTER && sh) {
        const frac = Math.min(sh.occ / Math.max(sh.cap, 1), 1), count = sh.occ > 0 ? Math.max(1, Math.round(frac * 8)) : 0, tc = sh.safe ? [0xf28c28, 0x2e86c1, 0x27ae60, 0xe74c3c] : [0x8a8f94, 0x6d7378];
        for (let i = 0; i < count; i++) { const col = i % 4, row = Math.floor(i / 4), x = I.x - 1.95 + col * 1.3, z = I.z + 0.5 + row * 1.35 - (I.kind === 'parking' ? 0.2 : 0.4); const t = mk(coneG(0.7, 0.85, 4), lit(tc[i % tc.length]), x, 0.55, z); t.rotation.y = Math.PI / 4; dyn.add(t); }
        const gx = I.x + I.r * 0.9 * 0.7, gz = I.z - I.r * 0.9 * 0.7;                // occupancy gauge
        dyn.add(mk(boxG(0.34, 2.3, 0.34), lit(0xf2f2f2), gx, 1.15, gz)); const fh = Math.max(0.05, 2.1 * frac); dyn.add(mk(boxG(0.42, fh, 0.42), glow(sh.safe ? (frac > 0.9 ? 0xe0a100 : 0x2e8b6a) : 0xc0392b, 1), gx, 0.1 + fh / 2, gz));
        if (!sh.safe) { for (let i = 0; i < 4; i++) { const a = i * Math.PI / 2 + Math.PI / 4; const post = mk(boxG(0.1, 0.9, 0.1), lit(0xc0392b), I.x + Math.cos(a) * 3.2, 0.5, I.z + Math.sin(a) * 3.2); dyn.add(post); const tape = mk(boxG(4.5, 0.08, 0.04), lit(i % 2 ? 0xf2c200 : 0xc0392b), I.x + Math.cos(a + Math.PI / 4) * 3.2 * 0.9, 0.85, I.z + Math.sin(a + Math.PI / 4) * 3.2 * 0.9); tape.rotation.y = -(a + Math.PI / 4) + Math.PI / 2 + Math.PI; dyn.add(tape); } }
      }
    });
    // incidents
    const stack = {};
    S.incidents.forEach(inc => {
      if (inc.st > 1) return; const I = nodeInfo[inc.loc]; if (!I) return; const k = stack[inc.loc] = (stack[inc.loc] || 0) + 1, a = -0.9 + (k - 1) * 1.7, rad = I.r * 0.62 + 0.9;
      const g = incidentModel(inc.type, inc.sev); g.position.set(I.x + Math.cos(a) * rad, 0.1, I.z + Math.sin(a) * rad); g.scale.setScalar(1.6); g.userData.nodeId = inc.loc; dyn.add(g);
      const l = label([{ text: '#' + inc.id + ' ' + S.names.incident[inc.type], size: 25 }, { text: 'severity ' + inc.sev + (inc.st ? ', dispatched' : ', waiting'), size: 21, color: inc.st ? '#9ad4f5' : '#ffb27a', bold: false }], 6.2, inc.loc);
      l.position.set(I.x + Math.cos(a) * rad, 4.6 + inc.sev * 0.2, I.z + Math.sin(a) * rad); dyn.add(l); incidentMarkers++;
    });
    // resources: parked at base, or at the incident when working
    const spot = {};
    S.resources.forEach(r => {
      const inc = r.st === 1 ? S.incidents.find(i => i.id === r.inc) : null, at = inc ? inc.loc : r.loc, I = nodeInfo[at]; if (!I) return;
      const k = spot[at] = (spot[at] || 0) + 1, a = Math.PI * (inc ? 0.75 : 1.15) + (k - 1) * 0.75, rad = I.r * 0.62 + 1.2;
      const v = vehicleModel(r.type, !!inc); v.position.set(I.x + Math.cos(a) * rad, 0.1, I.z + Math.sin(a) * rad); v.rotation.y = -a + Math.PI / 2; v.userData.nodeId = at; dyn.add(v); vehicles++;
      if (inc && r.loc !== at) {                                                 // dashed line from base to the incident
        const A = nodeInfo[r.loc], pts = [new THREE.Vector3(A.x, 0.6, A.z), new THREE.Vector3(I.x, 0.6, I.z)], ln = new THREE.Line(new THREE.BufferGeometry().setFromPoints(pts), new THREE.LineDashedMaterial({ color: 0x4d6272, dashSize: 0.5, gapSize: 0.35 })); ln.computeLineDistances(); dyn.add(ln);
      }
    });
    // plans, route, visit numbers, selection
    const seg = (a, b, r, mat, y) => { const d = new THREE.Vector3(b.x - a.x, 0, b.z - a.z), L = d.length(); const m = new THREE.Mesh(G(`t${r}`, () => new THREE.CylinderGeometry(r, r, 1, 8)), mat); m.scale.set(1, L, 1); m.position.set((a.x + b.x) / 2, y, (a.z + b.z) / 2); m.rotation.z = Math.PI / 2; m.rotation.y = -Math.atan2(d.z, d.x); m.rotation.order = 'YZX'; m.castShadow = false; return m; };
    if (ctx.showPlans) S.allocations.forEach((al, ai) => { for (let i = 0; i + 1 < al.path.length; i++) dyn.add(seg(nodeInfo[al.path[i]], nodeInfo[al.path[i + 1]], 0.1, glow(0x2e8b6a, 0.55), 0.45 + (ai % 3) * 0.12)); });
    if (ctx.route && ctx.route.length > 1) {
      const pts = ctx.route.map(i => nodeInfo[i]), mat = glow(COL.route, 0.9); let total = 0; const cum = [0];
      for (let i = 0; i + 1 < pts.length; i++) { dyn.add(seg(pts[i], pts[i + 1], 0.2, mat, 0.55)); total += Math.hypot(pts[i + 1].x - pts[i].x, pts[i + 1].z - pts[i].z); cum.push(total); }
      pts.forEach(p => { const s = mk(sphG(0.25), mat, p.x, 0.55, p.z); s.castShadow = false; dyn.add(s); });
      const beads = []; const nb = Math.max(2, Math.round(total / 2.4));
      for (let i = 0; i < nb; i++) { const bd = mk(sphG(0.34), glow(0xffffff, 1), 0, 0.8, 0); bd.castShadow = false; dyn.add(bd); beads.push(bd); }
      anims.push(t => beads.forEach((bd, i) => { const d = (((t * 4 + i * total / nb) % total) + total) % total; let k = 1; while (k < cum.length - 1 && cum[k] < d) k++; const f = (d - cum[k - 1]) / Math.max(cum[k] - cum[k - 1], 1e-6), A = pts[k - 1], B = pts[k]; bd.position.set(A.x + (B.x - A.x) * f, 0.85, A.z + (B.z - A.z) * f); }));
      route = pts;
    }
    for (let i = 0; i < ctx.visitShown && i < ctx.visit.length; i++) { const I = nodeInfo[ctx.visit[i]]; if (!I) continue; const l = label([{ text: String(i + 1), size: 40 }], 1.5, ctx.visit[i]); l.position.set(I.x + 1.4, I.top + 2.6, I.z); l.material.color.set(0x7ab8ff); dyn.add(l); }
    [['a', 'A'], ['b', 'B']].forEach(([k, letter]) => { const id = ctx.sel[k]; if (id === null || id === undefined) return; const I = nodeInfo[id]; if (!I) return;
      const ring = new THREE.Mesh(new THREE.TorusGeometry(I.r + 0.3, 0.14, 8, 48), glow(COL.route, 0.95)); ring.rotation.x = Math.PI / 2; ring.position.set(I.x, 0.3, I.z); dyn.add(ring);
      const l = label([{ text: letter, size: 44 }], 1.7); l.position.set(I.x - I.r * 0.7, 2.6, I.z - I.r * 0.7); dyn.add(l); });
    // name labels
    if (ctx.showLabels) nodes.forEach(n => {
      const I = nodeInfo[n.id], sh = sheltAt[n.id]; let second;
      if (n.type === TYPE.BUILDING) second = { text: n.waiting > 0 ? n.waiting + ' waiting' : 'all sheltered', size: 22, color: n.waiting > 0 ? '#ffc56e' : '#8fe0b5', bold: false };
      else if (sh) second = { text: sh.occ + '/' + sh.cap + (sh.safe ? '' : ' UNSAFE'), size: 22, color: sh.safe ? '#8fe0b5' : '#ff9b8f', bold: false };
      const lines = [{ text: n.name, size: n.type === TYPE.JUNCTION ? 22 : 26 }]; if (second) lines.push(second);
      const l = label(lines, n.type === TYPE.JUNCTION ? 4.6 : 7.2, n.id); l.position.set(I.x, I.top + 1.6, I.z); dyn.add(l); nodeMeshes.push(l);
    });
    if (nodeInfo.aud && ctx.showLabels) { const l = label([{ text: 'Auditorium', size: 26 }], 4.2, (S.nodes.find(n => /auditorium/i.test(n.name)) || {}).id); l.position.set(nodeInfo.aud.x, 7.4, nodeInfo.aud.z); dyn.add(l); }
    infoCounts.incidentMarkers = incidentMarkers; infoCounts.vehicles = vehicles; infoCounts.cars = carN; infoCounts.blockedRoads = blockedN; infoCounts.hazardRoads = hazardN;
  }

  // ------------------------------------------------------------ picking
  const ray = new THREE.Raycaster(); ray.layers.set(1); const mouse = new THREE.Vector2();
  function pickAt(ev) {
    const r = renderer.domElement.getBoundingClientRect(); mouse.set(((ev.clientX - r.left) / r.width) * 2 - 1, -((ev.clientY - r.top) / r.height) * 2 + 1);
    ray.setFromCamera(mouse, camera);
    const hits = ray.intersectObjects(pickables, false), nodeHit = hits.find(h => h.object.userData.nodeId !== undefined), edgeHit = hits.find(h => h.object.userData.edge);
    if (nodeHit) return { node: nodeHit.object.userData.nodeId };
    if (edgeHit) return { edge: edgeHit.object.userData.edge };
    return null;
  }
  let down = null;
  renderer.domElement.addEventListener('pointerdown', ev => { down = { x: ev.clientX, y: ev.clientY, b: ev.button }; });
  renderer.domElement.addEventListener('pointerup', ev => {
    if (!down || down.b !== 0 || Math.hypot(ev.clientX - down.x, ev.clientY - down.y) > 5) { down = null; return; } down = null;
    const hit = pickAt(ev);
    if (hit && hit.node !== undefined) handlers.onNode && handlers.onNode(hit.node); else if (hit && hit.edge) handlers.onEdge && handlers.onEdge(hit.edge[0], hit.edge[1]); else handlers.onEmpty && handlers.onEmpty();
  });
  let hoverTick = 0;
  renderer.domElement.addEventListener('pointermove', ev => {
    if (ev.buttons) { handlers.onHover && handlers.onHover(null); return; }
    const now = performance.now(); if (now - hoverTick < 60) return; hoverTick = now;
    const hit = pickAt(ev); renderer.domElement.style.cursor = hit ? 'pointer' : 'grab';
    handlers.onHover && handlers.onHover(hit, ev.clientX, ev.clientY);
  });
  renderer.domElement.addEventListener('pointerleave', () => handlers.onHover && handlers.onHover(null));

  // ------------------------------------------------------------ camera, loop, resize
  let tween = null;
  function flyTo(pos, target, ms = 700) { tween = { t0: performance.now(), ms, p0: camera.position.clone(), q0: controls.target.clone(), p1: pos, q1: target }; }
  const VIEWS = { overview: [[0, 54, 68], [0, 0, 3]], top: [[0, 118, 0.1], [0, 0, 0]], street: [[-4, 6, 50], [-2, 2, 10]] };
  function setView(name, instant) { const v = VIEWS[name] || VIEWS.overview; const p = new THREE.Vector3(...v[0]), q = new THREE.Vector3(...v[1]); if (instant) { camera.position.copy(p); controls.target.copy(q); controls.update(); } else flyTo(p, q); }
  function focusNode(id) { const I = nodeInfo[id]; if (!I) return; const q = new THREE.Vector3(I.x, 1, I.z), dir = camera.position.clone().sub(controls.target).normalize(); flyTo(q.clone().add(dir.multiplyScalar(30)), q, 650); }
  setView('overview', true);

  let running = false, visible = true, clock0 = performance.now();
  function frame() {
    if (!running) return;
    const t = (performance.now() - clock0) / 1000;
    if (tween) { const k = Math.min((performance.now() - tween.t0) / tween.ms, 1), e = k < 0.5 ? 2 * k * k : 1 - Math.pow(-2 * k + 2, 2) / 2; camera.position.lerpVectors(tween.p0, tween.p1, e); controls.target.lerpVectors(tween.q0, tween.q1, e); if (k >= 1) tween = null; }
    controls.update(); anims.forEach(f => f(t)); fitLabels(); renderer.render(scene, camera);
  }
  function fitLabels() { for (const l of labels) { const d = camera.position.distanceTo(l.position), k = Math.max(0.18, Math.min(1, d / 70)); l.scale.set(l.userData.w * k, l.userData.w * l.userData.aspect * k, 1); } }
  function start() { if (running) return; running = true; renderer.setAnimationLoop(frame); }
  function stop() { running = false; renderer.setAnimationLoop(null); }
  function resize() { const w = container.clientWidth, h = container.clientHeight; if (!w || !h) return; renderer.setSize(w, h, false); camera.aspect = w / h; camera.updateProjectionMatrix(); }
  new ResizeObserver(resize).observe(container);
  document.addEventListener('visibilitychange', () => { if (document.hidden) stop(); else if (visible) start(); });

  let lastCtx = null;
  const api = {
    update(ctx) {
      S = ctx.S; lastCtx = ctx;
      const sig = S.nodes.map(n => n.name + n.type).join('|') + S.edges.map(e => e.u + '-' + e.v).join(',');
      if (sig !== staticSig) { staticSig = sig; buildStatic(S); }
      rebuildDynamic(ctx);
    },
    setVisible(v) { visible = v; container.style.display = v ? 'block' : 'none'; if (v) { resize(); start(); } else stop(); },
    setView, focusNode,
    stats() { const i = renderer.info; return Object.assign({ drawCalls: i.render.calls, triangles: i.render.triangles, geometries: i.memory.geometries, textures: i.memory.textures, labelCache: labelCache.size }, infoCounts); },
    renderOnce() { controls.update(); anims.forEach(f => f(1.3)); fitLabels(); renderer.render(scene, camera); },
    camera, controls,
  };
  return api;
}
