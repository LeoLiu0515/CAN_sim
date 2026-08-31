/* Three.js vehicle scene for the CAN simulation dashboard.
 *
 * ADDING A CAR TO THE GARAGE
 *
 * Drop a .glb into tools/vendor/cars/. That is the whole procedure - the
 * server lists that directory and this file works the rest out from the
 * model: which way it faces, which way is up, how big a wheel is, where the
 * ground is, and usually which nodes the wheels are. Nothing about a car is
 * hard-coded here.
 *
 * An optional same-named .json alongside it can override anything the
 * guessing gets wrong:
 *
 *   {
 *     "name":   "shown in the menu",
 *     "credit": "attribution line under the viewport",
 *     "wheels": ["FL","FR","RL","RR"],   // if the names are unusual, OR
 *                                        // ["FrontAxle","RearAxle"] if the
 *                                        // export fused each axle's pair of
 *                                        // wheels into one object - common
 *                                        // from Sketchfab exports
 *     "brakeLights": "regex matching the lamp material or node name",
 *     "draco":  true,                    // Draco-compressed mesh
 *     "ao":     "/vendor/cars/x_ao.png", // baked contact shadow, if shipped
 *     "aoSize": [width, length],
 *     "frontHint": [x, y, z],            // a point nearer the front than
 *                                        // the rear (need not be exact) -
 *                                        // only used in axle-mode, where
 *                                        // shape alone cannot tell nose
 *                                        // from tail; see orientToFront()
 *     "reskin": { ... }                  // only for models with flat
 *   }                                    // placeholder materials
 *
 * Measuring rather than declaring is deliberate. An early version read the
 * axis convention out of the glTF by hand and got it wrong: the Khronos
 * asset's wheel translations look Z-up, but glTF requires Y-up, so its root
 * node already carries the correction and applying a second one stood the
 * car on its nose. Geometry cannot make that mistake.
 *
 * Wheels are also straightened on load. Show models are often shipped posed
 * - the Khronos car has all four wheels rotated differently, the front pair
 * steered and cambered, which reads as a permanent splay. measureAxle()
 * finds each wheel's true axle from its own vertices and squares it up.
 *
 * WHY IT LOOKS LIKE A RENDER AND NOT A DECAL
 *
 * Car paint is almost entirely a mirror: what sells it is what it reflects.
 * An early version lit the scene with a procedural studio box and replaced
 * the models' materials with flat colours, so there was nothing to reflect
 * and nothing left of the authored surfaces - it read as a flat shape with a
 * shadow pasted under it. What actually matters, in order:
 *
 *   1. A real HDRI environment. Every reflective surface reflects an actual
 *      sky and horizon, and the high dynamic range is what makes highlights
 *      bright rather than grey.
 *   2. Keeping each model's own PBR materials.
 *   3. Tone mapping and bloom, so highlights roll off like a camera instead
 *      of clipping, and lamps read as light sources.
 *   4. Grounding: a tight shadow map plus a soft contact shadow. Without the
 *      contact shadow a car floats no matter how good the lighting is.
 *
 * UNITS AND THE ROLLING CONSTRAINT
 *
 * 1 scene unit = 1 metre. The wheel radius is measured from the loaded
 * geometry. Wheel spin and ground scroll are both derived from the same
 * speed in m/s and that same radius, so they satisfy rolling-without-
 * slipping by construction:
 *
 *     omega = v / r          (rad/s, wheel)
 *     ground moves at v      (m/s, same v)
 *
 * There is deliberately no separate "road speed" value to tune: if they ever
 * look out of step, the bug is in how the radius is measured, not in a
 * number that needs nudging.
 */

import * as THREE from "three";
import { OrbitControls } from "./vendor/jsm/controls/OrbitControls.js";
import { GLTFLoader } from "./vendor/jsm/loaders/GLTFLoader.js";
import { DRACOLoader } from "./vendor/jsm/loaders/DRACOLoader.js";
import { RGBELoader } from "./vendor/jsm/loaders/RGBELoader.js";
import { EffectComposer } from "./vendor/jsm/postprocessing/EffectComposer.js";
import { RenderPass } from "./vendor/jsm/postprocessing/RenderPass.js";
import { UnrealBloomPass } from "./vendor/jsm/postprocessing/UnrealBloomPass.js";
import { OutputPass } from "./vendor/jsm/postprocessing/OutputPass.js";

/* Wheel node names, in the order [front-left, front-right, rear-left,
 * rear-right]. Left and right may be swapped without harm - which way is up
 * is resolved from the body, not from the naming.
 *
 * These patterns exist so a model dropped into tools/vendor/cars/ usually
 * needs no sidecar at all. They cover the three conventions the sample
 * assets already between them use (wheel_fl, WheelFrontL, wheelLF) plus the
 * obvious spelling variants. A model that names its wheels something else
 * entirely just needs "wheels" listed in its .json. */
/* Every side marker is anchored to the END of the name. Without that,
 * "wheel.*front.*r" happily matches "WheelFrontLRim" on the r of "Rim" and
 * picks a rim as the front-right wheel - which is exactly what it did before
 * these anchors were added. Sub-parts (rims, discs, calipers) always carry a
 * suffix, so anchoring is what separates the wheel group from its children. */
const WHEEL_PATTERNS = [
  [/(wheel|tyre|tire)[_\-\s]*(fl|lf)$/i, /(wheel|tyre|tire)[_\-\s]*(fr|rf)$/i,
   /(wheel|tyre|tire)[_\-\s]*(rl|bl|lb|lr)$/i, /(wheel|tyre|tire)[_\-\s]*(rr|br|rb)$/i],
  [/wheel.*front.*(l|left)$/i, /wheel.*front.*(r|right)$/i,
   /wheel.*(rear|back).*(l|left)$/i, /wheel.*(rear|back).*(r|right)$/i],
  [/(front|f)[_\-\s]*(l|left)[_\-\s]*wheel$/i, /(front|f)[_\-\s]*(r|right)[_\-\s]*wheel$/i,
   /(rear|back)[_\-\s]*(l|left)[_\-\s]*wheel$/i, /(rear|back)[_\-\s]*(r|right)[_\-\s]*wheel$/i],
];

function detectWheels(model) {
  const names = [];
  model.traverse((o) => { if (o.name) names.push(o.name); });
  for (const set of WHEEL_PATTERNS) {
    const found = set.map((re) => names.find((n) => re.test(n)));
    if (found.every(Boolean) && new Set(found).size === 4) return found;
  }
  return null;
}

/* Finds wheels by shape, with no dependency on node names or hierarchy at
 * all - the fallback for when a model's wheel nodes cannot be looked up by
 * name even though they are present in the source glTF. That happened with
 * a Sketchfab-downloaded Porsche: its wheel transform nodes carry no mesh of
 * their own (only Blender-numbered children do), and looking that parent
 * node up by name failed at runtime despite the name being confirmed,
 * byte-for-byte, in the raw glTF JSON - some quirk of how it round-tripped
 * through Sketchfab's conversion pipeline, not a typo to fix. Naming is not
 * load-bearing here at all: this reads the actual mesh geometry, which has
 * to be positioned correctly for the model to look right when rendered.
 *
 * Two distinct wheel shapes show up across real exports and both are looked
 * for, since which one a given model uses cannot be known in advance:
 *   - a DISC: one small extent, two similar large ones - a single wheel's
 *     tyre, rim or brake disc.
 *   - a ROD: one large extent, two similar SMALL ones - a circular
 *     cross-section swept along an axle. This is what the Porsche's wheels
 *     turned out to be: each mesh spans the FULL axle, both left and right
 *     wheels fused into one object.
 * Both signatures also match the occasional unrelated part by accident (a
 * bumper trim, a window frame happen to have similar proportions), so this
 * does not trust individual matches - it clusters them by proximity, keeps
 * only the most corroborated clusters (more matching parts in one place is
 * stronger evidence of a real wheel than one stray part), and rejects the
 * whole result if the survivors do not have plausible car proportions. That
 * three-stage filter is what tells six genuine wheel-part hits, on the same
 * Porsche, apart from four coincidental single-part matches elsewhere on
 * the body - discovered by running this against that exact model, not
 * assumed to be enough in the abstract.
 *
 * Returns 4 groups, or 2 for a model whose axles are each a single fused
 * object, or null if nothing resembling wheels survives all three checks. */
function clusterWheelsByGeometry(model, frontHint) {
  const meshes = [];
  model.traverse((o) => {
    if (!o.isMesh || !o.geometry || o.visible === false) return;
    o.geometry.computeBoundingBox();
    const box = o.geometry.boundingBox.clone().applyMatrix4(o.matrixWorld);
    if (box.isEmpty()) return;
    meshes.push({ obj: o, size: box.getSize(new THREE.Vector3()),
                  centre: box.getCenter(new THREE.Vector3()) });
  });
  if (meshes.length < 2) return null;

  const wholeMax = Math.max(...new THREE.Box3().setFromObject(model)
    .getSize(new THREE.Vector3()).toArray());

  const candidates = meshes.filter(({ size }) => {
    const s = [size.x, size.y, size.z].sort((a, b) => a - b);
    const isDisc = s[0] < s[1] * 0.6 && s[1] > s[2] * 0.7 && s[2] > wholeMax * 0.05;
    const isRod = s[1] < s[0] * 1.4 && s[2] > s[1] * 1.8
                && s[2] > wholeMax * 0.15 && s[2] < wholeMax * 0.85;
    return isDisc || isRod;
  });
  if (candidates.length < 2) return null;

  // Merge radius from each candidate's OWN wheel-scale dimension - the
  // middle of its three sorted extents, which lands on the actual wheel
  // diameter for both shapes (a disc's face, or a rod's cross-section) -
  // rather than its largest extent, which for a rod is the axle span and
  // would merge in anything within a metre or more, sweeping up unrelated
  // parts (confirmed on the Porsche: using the largest extent merged two
  // stray body panels straight into the true axle clusters).
  const wheelScale = (size) => [size.x, size.y, size.z].sort((a, b) => a - b)[1];
  const radius = median(candidates.map((c) => wheelScale(c.size))) * 0.9;

  const clusters = [];
  for (const c of candidates) {
    let hit = clusters.find((cl) => cl.centre.distanceTo(c.centre) < radius);
    if (!hit) { hit = { centre: c.centre.clone(), objects: [], n: 0 }; clusters.push(hit); }
    hit.centre.multiplyScalar(hit.n).add(c.centre).divideScalar(hit.n + 1);
    hit.n++;
    hit.objects.push(c.obj);
  }

  // Most-corroborated first: a cluster several matching parts agree on is
  // much stronger evidence than one stray part that happened to pass the
  // shape test. Real proportions are checked next, in order of how much
  // evidence backs each candidate wheel count - 4, then 2 - and the first
  // one to check out wins, rather than accepting whichever is tried first.
  clusters.sort((a, b) => b.n - a.n);

  if (clusters.length >= 4 && evidenceBalanced(clusters.slice(0, 4))) {
    const four = pairAxles(clusters.slice(0, 4).map(toGroup));
    if (plausibleFourWheels(four, wholeMax)) return orientToFront(four, frontHint);
  }
  if (clusters.length >= 2) {
    const two = clusters.slice(0, 2).map(toGroup);
    if (plausibleTwoAxles(two, wholeMax)) return orientToFront(two, frontHint);
  }
  return null;

  function toGroup(c) { return { centre: c.centre, objects: sweepIn(c) }; }

  // Non-candidate meshes (a caliper, hub hardware, another primitive of the
  // same wheel that did not itself pass the shape test) get pulled in by
  // proximity so they move with the wheel they belong to, rather than
  // staying fixed to the body. Only runs on clusters that already survived
  // the plausibility checks, so a rejected false-positive cluster cannot
  // pull in extra geometry on its way to being discarded anyway.
  function sweepIn(cluster) {
    const objs = cluster.objects.slice();
    for (const m of meshes) {
      if (cluster.objects.includes(m.obj)) continue;
      if (cluster.centre.distanceTo(m.centre) < radius * 0.8) objs.push(m.obj);
    }
    return objs;
  }
}

/* Nothing about pure geometry says which end of a symmetric front/rear axle
 * pair is the front - a car is not left/right symmetric, but it has no
 * comparable front/back tell a generic shape test can read (this is why a
 * Sketchfab-downloaded Porsche came out facing backwards: the two axle
 * clusters get sorted by how many mesh parts corroborate each one, which
 * has nothing to do with which is the nose). A sidecar's "frontHint" - one
 * point known to be nearer the front than the rear, not necessarily exact -
 * settles it by proximity. Without a hint the order is left as found,
 * cosmetically arbitrary but still level and right-side up. */
function orientToFront(groups, frontHint) {
  if (!frontHint) return groups;
  const hint = new THREE.Vector3(...frontHint);
  if (groups.length === 2) {
    return groups[0].centre.distanceTo(hint) <= groups[1].centre.distanceTo(hint)
      ? groups : [groups[1], groups[0]];
  }
  const [p0, p1, p2, p3] = groups;
  const axleA = p0.centre.clone().add(p1.centre).multiplyScalar(0.5);
  const axleB = p2.centre.clone().add(p3.centre).multiplyScalar(0.5);
  return axleA.distanceTo(hint) <= axleB.distanceTo(hint)
    ? groups : [p2, p3, p0, p1];
}

function median(xs) {
  const s = xs.slice().sort((a, b) => a - b);
  const mid = Math.floor(s.length / 2);
  return s.length % 2 ? s[mid] : (s[mid - 1] + s[mid]) / 2;
}

// The top 4 clusters must be comparably well-evidenced, not 2 strong + 2
// weak - otherwise a pair of confident real wheels plus two coincidental
// single-part matches elsewhere would "complete a rectangle" plausibly
// enough to pass the proportion check below despite being wrong, exactly
// what happened on the Porsche before this was added (3, 3, 1, 1 members).
function evidenceBalanced(top4) {
  const counts = top4.map((c) => c.n);
  return Math.min(...counts) / Math.max(...counts) >= 0.5;
}

// Real cars vary, but not arbitrarily: track width is always noticeably
// smaller than wheelbase, and the two track widths (front/rear) are always
// close to each other. Thresholds are loose on purpose - this only needs to
// reject geometric nonsense, not validate a specific vehicle class.
function plausibleFourWheels(four, wholeMax) {
  if (!four) return false;
  const [p0, p1, p2, p3] = four;
  const trackA = p0.centre.distanceTo(p1.centre);
  const trackB = p2.centre.distanceTo(p3.centre);
  const axleA = p0.centre.clone().add(p1.centre).multiplyScalar(0.5);
  const axleB = p2.centre.clone().add(p3.centre).multiplyScalar(0.5);
  const wheelbase = axleA.distanceTo(axleB);
  const balanced = Math.abs(trackA - trackB) < 0.5 * Math.max(trackA, trackB);
  const proportioned = wheelbase > Math.max(trackA, trackB) * 1.1
    && wheelbase > wholeMax * 0.35 && wheelbase < wholeMax * 0.9;
  return balanced && proportioned;
}

function plausibleTwoAxles(two, wholeMax) {
  const wheelbase = two[0].centre.distanceTo(two[1].centre);
  return wheelbase > wholeMax * 0.4 && wheelbase < wholeMax * 0.9;
}

/* Groups 4 wheels found by shape (in no particular order) into two same-axle
 * pairs, so orientFromWheels can treat them like named FL/FR/RL/RR wheels
 * without actually knowing which is which.
 *
 * Of the 3 ways to split 4 points into two pairs, the correct one - the two
 * same-axle (track/left-right) pairs - has the smallest total pair distance,
 * for a fact true of virtually every car ever built: track width (left to
 * right) is smaller than wheelbase (front to back), so a same-axle pair is
 * always the SHORT edge, never the long one or a diagonal.
 *
 * This resolves which two points share an axle, not which axle is the front
 * - that would need knowing the car's nose from its tail, which nothing
 * here measures. A wrong guess there only flips the car end-for-end (it
 * would face backwards); it stays level and right-side up either way,
 * because orientFromWheels's up-vector sign is corrected independently, from
 * which side the body sits on - see its own comment. */
function pairAxles(groups) {
  if (groups.length !== 4) return groups;   // already an axle-pair count; nothing to split
  const [a, b, c, d] = groups;
  const dist = (p, q) => p.centre.distanceTo(q.centre);
  const options = [
    { pairs: [[a, b], [c, d]], total: dist(a, b) + dist(c, d) },
    { pairs: [[a, c], [b, d]], total: dist(a, c) + dist(b, d) },
    { pairs: [[a, d], [b, c]], total: dist(a, d) + dist(b, c) },
  ];
  options.sort((x, y) => x.total - y.total);
  const [[p0, p1], [p2, p3]] = options[0].pairs;
  return [p0, p1, p2, p3];
}

const ROAD_STRIPE_M = 12.0;    // one dash + gap cycle (real markings: 3 m in 12 m)
const ROAD_LENGTH_M = 200;
const ROAD_WIDTH_M  = 14;

export function createScene(canvas, onStatus) {
  const say = onStatus || function () {};

  const renderer = new THREE.WebGLRenderer({
    canvas, antialias: true, alpha: false, powerPreference: "high-performance",
  });
  renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
  renderer.shadowMap.enabled = true;
  renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.1;

  const scene = new THREE.Scene();
  // Haze, so the road fades into the horizon instead of ending at a hard
  // edge in mid-air. Tuned to sit near the HDRI's own horizon brightness -
  // fog that does not match the visible sky reads as a grey wall.
  scene.fog = new THREE.Fog(0x9fa8b4, 38, 130);

  const camera = new THREE.PerspectiveCamera(34, 1, 0.1, 400);
  const HOME = { pos: [6.0, 1.9, 5.2], target: [0, 0.65, 0] };
  camera.position.set(...HOME.pos);

  const controls = new OrbitControls(camera, canvas);
  controls.enableDamping = true;
  controls.dampingFactor = 0.07;
  controls.target.set(...HOME.target);
  controls.minDistance = 3.0;
  controls.maxDistance = 22;
  controls.maxPolarAngle = Math.PI * 0.495;   // never let the camera under the road
  controls.enablePan = false;
  controls.autoRotateSpeed = 0.7;

  /* --------------------------------------------------- post-processing */
  const composer = new EffectComposer(renderer);
  composer.addPass(new RenderPass(scene, camera));
  // A high threshold means only genuinely bright things bloom - sun
  // highlights and the lamps - rather than hazing the whole frame.
  const bloom = new UnrealBloomPass(new THREE.Vector2(1, 1), 0.32, 0.5, 0.85);
  composer.addPass(bloom);
  composer.addPass(new OutputPass());

  /* ------------------------------------------------------------ lights */
  // The HDRI does nearly all of the lighting. This is the key light, and it
  // exists mainly to cast a crisp shadow: image-based lighting alone gives
  // soft ambient light but no directional shadow at all.
  const sun = new THREE.DirectionalLight(0xfff1dd, 2.2);
  sun.position.set(6, 9, 5);
  sun.castShadow = true;
  sun.shadow.mapSize.set(2048, 2048);
  sun.shadow.camera.near = 1;
  sun.shadow.camera.far = 34;
  sun.shadow.bias = -0.0005;
  sun.shadow.normalBias = 0.02;
  scene.add(sun);

  /* -------------------------------------------------------------- road */
  const roadTex = makeRoadTexture();
  const roadNrm = makeRoadNormalMap();
  for (const t of [roadTex, roadNrm]) {
    t.wrapS = t.wrapT = THREE.RepeatWrapping;
    // One tile spans ROAD_STRIPE_M metres along X, which is what lets the
    // scroll offset in update() be computed straight from metres travelled.
    t.repeat.set(ROAD_LENGTH_M / ROAD_STRIPE_M, 1);
    t.anisotropy = renderer.capabilities.getMaxAnisotropy();
  }

  const road = new THREE.Mesh(
    new THREE.PlaneGeometry(ROAD_LENGTH_M, ROAD_WIDTH_M),
    // Not matte: real asphalt has a sheen and picks up the sky, and with an
    // HDRI in place that reflection is most of what stops the ground reading
    // as flat grey paper. The normal map breaks the reflection up so it
    // looks like a surface rather than a mirror.
    new THREE.MeshStandardMaterial({
      map: roadTex, normalMap: roadNrm,
      normalScale: new THREE.Vector2(0.55, 0.55),
      roughness: 0.58, metalness: 0.0, envMapIntensity: 0.9,
    })
  );
  road.rotation.x = -Math.PI / 2;
  road.receiveShadow = true;
  scene.add(road);

  /* --------------------------------------------------------------- car */
  // carRoot carries only the nose-dive pitch. The loaded model hangs off an
  // inner group that holds the measured orientation, and the wheel pivots
  // are siblings of that group so they inherit the pitch but not the
  // model's own arbitrary axis convention.
  const carRoot = new THREE.Group();
  scene.add(carRoot);

  const brakeSpill = new THREE.PointLight(0xff2b2b, 0, 7, 2);
  brakeSpill.position.set(-3.2, 0.6, 0);
  scene.add(brakeSpill);

  let car = null;            // { group, pivots, brakeMats, radius, credit }
  let envReady = false;
  let pendingId = null;
  let garage = [];           // filled from /cars, which lists vendor/cars/*.glb
  let garageError = null;    // why it is empty, when it is empty for a reason

  /* ------------------------------------------------------- environment */
  say("loading environment");
  const pmrem = new THREE.PMREMGenerator(renderer);
  pmrem.compileEquirectangularShader();

  new RGBELoader().load("/vendor/textures/venice_sunset_1k.hdr", (hdr) => {
    const env = pmrem.fromEquirectangular(hdr).texture;
    scene.environment = env;
    // Same map as the background so reflections agree with what is behind
    // the car; blurred so it never competes with the readouts around it.
    scene.background = env;
    scene.backgroundBlurriness = 0.5;
    scene.backgroundIntensity = 0.7;
    hdr.dispose();
    pmrem.dispose();
    envReady = true;
    if (pendingId) selectCar(pendingId);
  }, undefined, (err) => {
    console.error(err);
    say("environment failed to load - check the console");
    envReady = true;
    if (pendingId) selectCar(pendingId);
  });

  /* ------------------------------------------------------ car loading */
  function disposeCar() {
    if (!car) return;
    carRoot.remove(car.group);
    for (const p of car.pivots) carRoot.remove(p);
    if (car.shadow) {
      // Parented to the scene rather than the car, so it needs removing
      // explicitly - switching cars repeatedly would otherwise stack a new
      // shadow under every previous one.
      car.shadow.parent?.remove(car.shadow);
      car.shadow.traverse((o) => {
        if (o.isMesh) { o.geometry?.dispose(); o.material?.map?.dispose?.(); o.material?.dispose?.(); }
      });
    }
    car.group.traverse((o) => {
      if (o.isMesh) {
        o.geometry?.dispose();
        for (const m of [].concat(o.material || [])) {
          for (const k of ["map", "normalMap", "roughnessMap", "metalnessMap",
                           "emissiveMap", "aoMap", "clearcoatMap"]) {
            m[k]?.dispose?.();
          }
          m.dispose?.();
        }
      }
    });
    car = null;
  }

  function selectCar(id) {
    const spec = garage.find((c) => c.id === id) || garage[0];
    if (!spec) return;
    if (!envReady) { pendingId = spec.id; return; }
    pendingId = null;
    // A sidecar supplies these as strings, since JSON has no regex literal.
    if (typeof spec.brakeLights === "string") {
      spec.brakeLights = new RegExp(spec.brakeLights, "i");
    }

    say("loading " + spec.name);
    const watchdog = setTimeout(() => {
      if (!car || car.id !== spec.id) {
        say("still loading after 40s - check the browser console");
      }
    }, 40000);

    const loader = new GLTFLoader();
    if (spec.draco) {
      const draco = new DRACOLoader();
      draco.setDecoderPath("/vendor/jsm/libs/draco/gltf/");
      loader.setDRACOLoader(draco);
    }

    // Declared outside the try block so the catch below can reach them: a
    // failure partway through (wheels not found, orientation failed) must
    // not leave a half-built car sitting in the scene at its raw, un-
    // oriented transform - sunk into the road and facing the wrong way is
    // exactly what that looked like before this cleanup existed.
    let group = null, pivots = [], shadow = null;

    loader.load(spec.file, (gltf) => {
     try {
      clearTimeout(watchdog);
      disposeCar();

      const model = gltf.scene;
      hideBackdropPlanes(model);            // strip a baked-in ground, if any
      group = new THREE.Group();           // holds the measured orientation
      group.add(model);
      carRoot.add(group);

      const brakeMats = [];
      const reskinned = buildReskin(spec.reskin);
      model.traverse((o) => {
        if (!o.isMesh) return;
        o.castShadow = true;
        o.receiveShadow = true;
        let m = o.material;
        if (!m) return;
        const target = spec.reskin?.map?.[o.name];
        if (target && reskinned[target]) {
          o.material = m = reskinned[target];
        }
        if (m.envMapIntensity !== undefined) m.envMapIntensity = 1.0;
        if (spec.brakeLights?.test((m.name || "") + " " + o.name)) {
          if (!brakeMats.includes(m)) {
            m.emissive = new THREE.Color(0xff1512);
            brakeMats.push(m);
          }
        }
      });

      // Find the wheels. Three ways, tried in order, each one a fallback for
      // when the last one cannot apply:
      //
      //   1. Named nodes - a sidecar's "wheels", or names this file
      //      recognises. Cheap and exact when it works.
      //   2. Geometric clustering - group the model's own meshes by shape
      //      (a wheel is a disc) and proximity, with no dependency on node
      //      names or hierarchy at all. This is the one that matters: a
      //      Sketchfab-downloaded Porsche has wheel geometry sitting under
      //      transform nodes ("Cylinder.001") that carry no mesh of their
      //      own - only Blender-numbered children do - and named lookup for
      //      that parent node failed at runtime despite the name being
      //      present, byte-for-byte, in the raw glTF JSON. Whatever glTF
      //      import quirk causes that, clustering does not depend on the
      //      node surviving at all: it works from final mesh positions,
      //      which have to be right or the car would visibly be missing
      //      wheels - and it is not.
      //   3. Fail loudly, naming what was actually tried, rather than
      //      leaving the previous car on screen with no explanation - which
      //      is what a silent failure here did before this was added.
      let groups = null;
      const wheelNames = spec.wheels || detectWheels(model);
      if (wheelNames) {
        groups = wheelNames.map((n) => {
          const o = model.getObjectByName(n);
          if (!o) return null;
          // The node's own origin is the rotation centre the author placed
          // it at - NOT its bounding-box centre. A brake caliper hanging
          // off one side of the wheel drags a bounding box across, off the
          // true axle, and spinning about that off-centre point makes the
          // whole wheel orbit rather than spin in place. This was corrected
          // once already, then reintroduced when this path was rewritten to
          // return the same {centre, objects} shape geometric clustering
          // uses - which has no single node to call this on, so it
          // legitimately needs its own centroid-of-candidates approach
          // (see clusterWheelsByGeometry). The two paths only look similar;
          // they are not interchangeable here.
          if (new THREE.Box3().setFromObject(o).isEmpty()) return null;   // no geometry
          return { centre: o.getWorldPosition(new THREE.Vector3()), objects: [o] };
        });
        if (groups.some((g) => !g)) groups = null;   // any miss - try clustering instead
      }
      if (!groups) {
        groups = clusterWheelsByGeometry(model, spec.frontHint);
      }
      if (!groups) {
        throw new Error("could not identify wheels by name or shape"
                        + (wheelNames ? " (tried: " + wheelNames.join(", ") + ")" : ""));
      }
      spec.wheels = wheelNames;   // kept for reference only; groups drive everything below

      // Orientation only here - grounding and the wheel radius are finished
      // below, after the wheels are straightened. See orientFromWheels's
      // own comment for why that order is required, not just tidier.
      const oriented = orientFromWheels(model, group, carRoot, groups);
      if (!oriented) throw new Error("wheel geometry found but orientation failed");

      // Wheel pivots live on carRoot, not inside the model, so spinning them
      // is a rotation about carRoot's Z - the axle after orientation -
      // regardless of how the model's own hierarchy is built.
      pivots = [];
      const axleTarget = new THREE.Vector3(0, 0, 1);   // the axle after orientation
      group.updateMatrixWorld(true);   // orientFromWheels just moved group; make sure it stuck
      for (const { centre, objects } of groups) {
        // `centre` was measured back when the wheels were first found, before
        // orientFromWheels() rotated and grounded `group` - so numerically it
        // is a point in group's LOCAL (pre-rotation) frame, not a currently
        // valid world position. localToWorld() carries it through group's
        // (now final) rotation and carRoot's own transform to find out where
        // that point actually is now. Using it as-is, as a stale world
        // position, is what scattered every wheel to the wrong place: this
        // was applying the mistake orientFromWheels exists to prevent one
        // step later, to the one thing that still needed the old value
        // corrected. It affected every car, named lookup or geometric
        // clustering alike, since both compute `centre` at that same early
        // point before any rotation is known.
        const worldCentre = group.localToWorld(centre.clone());
        const pivot = new THREE.Group();
        carRoot.add(pivot);
        carRoot.updateWorldMatrix(true, false);
        pivot.position.copy(carRoot.worldToLocal(worldCentre));
        pivot.updateMatrixWorld(true);

        for (const w of objects) pivot.attach(w);   // preserves each object's world transform

        /* Straighten the wheel. Models are often shipped posed - one of
         * these (a Sketchfab download) has both front wheels steered and
         * cambered by different amounts, which reads as a permanent splay
         * no matter how they are spun; this is a static "does it look
         * crooked at rest" fix, unrelated to and unaffected by which axis
         * it later spins around (that is pivot's own local Z, fixed by
         * orientFromWheels, regardless of any child's own rotation).
         *
         * Measured ONCE from the pivot as a whole - not once per attached
         * object - and the SAME resulting rotation applied to every object
         * in it. A geometry-clustered wheel can be several pieces (tyre,
         * rim, disc) that started out perfectly coincident; measuring and
         * correcting each independently let their individually-estimated
         * axles disagree by a few degrees, which is enough to visibly pull
         * a wheel apart into its separate pieces once each was spinning
         * about a slightly different axis - confirmed on the Porsche. One
         * shared correction keeps whatever relative alignment the pieces
         * originally had. */
        const axle = measureAxle(pivot);
        if (axle) {
          if (axle.dot(axleTarget) < 0) axle.negate();
          const correction = new THREE.Quaternion().setFromUnitVectors(axle, axleTarget);
          for (const w of objects) w.quaternion.premultiply(correction);
        }
        pivots.push(pivot);
      }

      // Ground and measure the wheel now that it is straightened - its
      // axis-aligned box is only a tight fit, and only reads its true
      // diameter, once the axle is actually along local Z. Pivots sit on
      // carRoot as group's siblings, not its children, so grounding by
      // moving group alone would desync the (already positioned) wheels
      // from the body it just moved out from under them; shifting both by
      // the same amount keeps them together, and is why pivot placement is
      // deliberately still done in carRoot's frame, not group's, elsewhere
      // in this file - see wheelC / body-position notes.
      const wheelBox = new THREE.Box3();
      for (const o of groups[0].objects) wheelBox.expandByObject(o);
      const wheelRadius = (wheelBox.max.y - wheelBox.min.y) / 2;
      const currentPivotY = pivots[0].getWorldPosition(new THREE.Vector3()).y;
      const groundShift = currentPivotY - wheelRadius;
      group.position.y -= groundShift;
      for (const p of pivots) p.position.y -= groundShift;
      carRoot.updateWorldMatrix(true, true);

      const bodyBox = new THREE.Box3().setFromObject(model);
      const fit = {
        wheelRadius,
        size: bodyBox.getSize(new THREE.Vector3()),
        centre: bodyBox.getCenter(new THREE.Vector3()),
      };

      shadow = addContactShadow(scene, fit, spec);

      // Tighten the shadow camera to the car so the 2048 map is all spent on it.
      const reach = Math.max(fit.size.x, fit.size.z) * 0.7 + 0.8;
      sun.shadow.camera.left = -reach;
      sun.shadow.camera.right = reach;
      sun.shadow.camera.top = reach;
      sun.shadow.camera.bottom = -reach;
      sun.shadow.camera.updateProjectionMatrix();

      car = { id: spec.id, group, pivots, brakeMats, shadow,
              radius: fit.wheelRadius, credit: spec.credit };
      say("");
      if (onCarChanged) onCarChanged(spec);
     } catch (err) {
      clearTimeout(watchdog);
      console.error(err);
      say("loaded but setup failed: " + (err.message || err));
      // A partial failure (wheels not found, orientation failed) must not
      // leave a broken car sitting in the scene at its raw, un-oriented
      // transform - which is what this replaced: sunk into the road and
      // rotated the wrong way, because the model was attached to carRoot
      // before any of that was known to have gone wrong.
      if (group) {
        carRoot.remove(group);
        for (const p of pivots) carRoot.remove(p);
        shadow?.parent?.remove(shadow);
      }
     }
    },
    (ev) => {
      if (ev.total) {
        say("loading " + spec.name + " " + Math.round((ev.loaded / ev.total) * 100) + "%");
      }
    },
    (err) => {
      clearTimeout(watchdog);
      console.error(err);
      say("failed to load " + spec.name + ": " + ((err && (err.message || err.type)) || "see console"));
    });
  }

  let onCarChanged = null;

  /* ------------------------------------------------------------- state */
  let wheelAngle = 0;       // radians
  let roadDistance = 0;     // metres travelled, drives the texture offset

  function resize() {
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (w === 0 || h === 0) return;
    if (canvas.width !== w || canvas.height !== h) {
      renderer.setSize(w, h, false);
      composer.setSize(w, h);
      camera.aspect = w / h;
      camera.updateProjectionMatrix();
    }
  }

  // Right-stick camera orbit. camX/camY are raw stick deflection (-1..1),
  // not a position, so this treats them as a rotation RATE - holding the
  // stick over keeps turning, same feel as a flight-stick camera - rather
  // than mapping deflection straight to an angle, which would snap the
  // view to wherever the stick last was. Reused across calls to avoid a
  // fresh allocation every frame.
  const ORBIT_RATE = 2.0;   // radians/second at full deflection
  const orbitOffset = new THREE.Vector3();
  const orbitSpherical = new THREE.Spherical();

  function orbitCamera(dt, camX, camY) {
    if (!camX && !camY) return;   // deadzoned to exactly 0 by the sender when idle
    orbitOffset.copy(camera.position).sub(controls.target);
    orbitSpherical.setFromVector3(orbitOffset);
    orbitSpherical.theta -= camX * ORBIT_RATE * dt;
    orbitSpherical.phi = THREE.MathUtils.clamp(
      orbitSpherical.phi + camY * ORBIT_RATE * dt,
      0.05, controls.maxPolarAngle);   // stay off both poles - same ceiling as mouse drag
    orbitOffset.setFromSpherical(orbitSpherical);
    camera.position.copy(controls.target).add(orbitOffset);
    // controls.update() re-derives its own spherical state from the
    // camera's CURRENT position every call, so moving it here and calling
    // that next (already happens below) is enough - no separate API to
    // tell OrbitControls "rotate by this delta" is needed.
  }

  /* speedKmh and brakeLevel come from the board, already smoothed by the
   * caller so this stays fluid between the board's own updates. */
  function update(dt, speedKmh, braking, brakeLevel, camX, camY) {
    orbitCamera(dt, camX || 0, camY || 0);

    const v = speedKmh / 3.6;                 // m/s - the single source for both

    if (car) {
      // omega = v / r. Negative about carRoot's Z because the car faces +X
      // with +Y up: a positive rotation would carry the top of the wheel
      // backwards.
      wheelAngle -= (v / car.radius) * dt;
      for (const p of car.pivots) p.rotation.z = wheelAngle;

      // Emissive strength rather than a swapped colour, so the lamp keeps
      // its own material and bloom picks it up as a real light source.
      const lit = 0.5 + (braking ? 6.0 + (brakeLevel / 100) * 7.0 : 0);
      for (const m of car.brakeMats) {
        m.emissiveIntensity += (lit - m.emissiveIntensity) * Math.min(dt * 12, 1);
      }
    }

    roadDistance += v * dt;                   // same v, so the contact patch matches
    // three.js samples uv*repeat + offset, so a RISING offset slides the
    // pattern toward -u (here -X): ground moving backwards past a car
    // driving forwards.
    roadTex.offset.x = (roadDistance / ROAD_STRIPE_M) % 1;
    roadNrm.offset.x = roadTex.offset.x;

    const spill = braking ? 2.2 + (brakeLevel / 100) * 2.4 : 0;
    brakeSpill.intensity += (spill - brakeSpill.intensity) * Math.min(dt * 12, 1);

    // A touch of nose-dive under braking - small, but it is what makes the
    // car look loaded. Negative about Z: the car faces +X, so a positive
    // rotation would lift the nose.
    const pitch = braking ? -0.014 * (brakeLevel / 100) : 0;
    carRoot.rotation.z += (pitch - carRoot.rotation.z) * Math.min(dt * 6, 1);

    controls.update();
    resize();
    composer.render();
  }

  function setAutoRotate(on) { controls.autoRotate = on; }
  function resetView() {
    camera.position.set(...HOME.pos);
    controls.target.set(...HOME.target);
    controls.update();
  }

  /* The garage is whatever .glb files are sitting in tools/vendor/cars/ -
   * the server enumerates them. Fetched rather than hard-coded so adding a
   * car needs no edit to this file. */
  function loadGarage() {
    return fetch("/cars")
      .then((r) => {
        // Distinguish "the endpoint isn't there" from "the folder is empty".
        // These need completely different fixes, and reporting the first as
        // the second sent one debugging session down the wrong path: a stale
        // preview server still served the current HTML and JS (both are read
        // from disk per request) while lacking this route, which had been
        // added to dashboard_server.py after that process started.
        if (!r.ok) {
          throw new Error("GET /cars returned " + r.status
            + " - the server process predates this endpoint; restart it");
        }
        return r.json();
      })
      .then((list) => { garage = list; return list; })
      .catch((err) => {
        console.error(err);
        garage = [];
        garageError = err.message || String(err);
        return [];
      });
  }

  resize();
  return {
    update, setAutoRotate, resetView, selectCar, loadGarage,
    get garage() { return garage; },
    get garageError() { return garageError; },
    onCarChanged(fn) { onCarChanged = fn; },
    // Live scene introspection for diagnosing exactly this kind of "looks
    // wrong but the source file's own numbers check out" bug from outside -
    // reading the actual runtime Object3D state directly, rather than
    // re-guessing from the glTF file, which has repeatedly disagreed with
    // what GLTFLoader actually built at runtime in this project.
    _debug: {
      get car() { return car; },
      get carRoot() { return carRoot; },
      get scene() { return scene; },
      get camera() { return camera; },
      get controls() { return controls; },
      groundGap() {
        if (!car) return null;
        const bodyBox = new THREE.Box3().setFromObject(car.group);
        const shadowBox = car.shadow ? new THREE.Box3().setFromObject(car.shadow) : null;
        return {
          bodyLowestY: bodyBox.min.y,
          bodyCentreXZ: [ (bodyBox.min.x + bodyBox.max.x) / 2, (bodyBox.min.z + bodyBox.max.z) / 2 ],
          shadowBoxXZ: shadowBox && [[shadowBox.min.x, shadowBox.max.x], [shadowBox.min.z, shadowBox.max.z]],
          shadowY: shadowBox && shadowBox.min.y,
          carRootY: carRoot.position.y,
          groupY: car.group.position.y,
        };
      },
    },
  };
}

/* Works out which way a model faces, which way is up, where its wheels are
 * and how big they are - entirely from the wheel centres the caller found
 * (by name or by shape - see clusterWheelsByGeometry), so no model needs its
 * authoring package's axis convention written down anywhere.
 *
 * forward comes from front-axle-centre minus rear-axle-centre. up is
 * perpendicular to that and to the axle line, with its sign resolved by
 * requiring the body's centre to be on the up side of the wheels - which is
 * why left/right identification does not have to be exact. The three
 * vectors then form a basis whose inverse rotates the car to face +X with
 * +Y up. */
function orientFromWheels(model, group, carRoot, groups) {
  const centres = groups.map((g) => g.centre);
  group.quaternion.identity();
  group.position.set(0, 0, 0);
  carRoot.updateWorldMatrix(true, true);

  const bodyC = new THREE.Box3().setFromObject(model).getCenter(new THREE.Vector3());
  let frontC, rearC, f, up;

  if (centres.length === 4) {
    const [fl, fr, rl, rr] = centres;
    frontC = fl.clone().add(fr).multiplyScalar(0.5);
    rearC = rl.clone().add(rr).multiplyScalar(0.5);
    f = frontC.clone().sub(rearC).normalize();
    const axle = fr.clone().sub(fl).normalize();
    up = new THREE.Vector3().crossVectors(f, axle).normalize();
  } else {
    /* Axle mode: two nodes, each holding a whole axle's worth of wheels
     * merged into one object. Common in exported models, and it leaves no
     * left/right pair to take the axle direction from - so the two axes
     * perpendicular to "forward" are told apart by extent instead, using
     * the one fact true of every car: it is wider than it is tall. */
    [frontC, rearC] = centres;
    f = frontC.clone().sub(rearC).normalize();
    const seed = Math.abs(f.x) < 0.9 ? new THREE.Vector3(1, 0, 0)
                                     : new THREE.Vector3(0, 1, 0);
    const a = new THREE.Vector3().crossVectors(f, seed).normalize();
    const b = new THREE.Vector3().crossVectors(f, a).normalize();
    up = extentAlong(model, a) >= extentAlong(model, b) ? b : a;
  }

  // Resolve the sign: the body sits above the wheels, never below them.
  const wheelC = frontC.clone().add(rearC).multiplyScalar(0.5);
  if (bodyC.clone().sub(wheelC).dot(up) < 0) up.negate();

  const side = new THREE.Vector3().crossVectors(f, up).normalize();
  const basis = new THREE.Matrix4().makeBasis(f, up, side);
  group.quaternion.setFromRotationMatrix(basis).invert();
  carRoot.updateWorldMatrix(true, true);

  // Deliberately no grounding and no radius measurement here. Both need a
  // wheel's TIGHT bounding box, and a wheel straight off the model can be
  // posed (steered, cambered) - its axis-aligned box read against a tilted
  // disc is inflated past its true diameter, exactly the "posed wheel"
  // problem measureAxle()'s straightening pass exists to fix. That pass
  // runs after this function returns, on the wheel objects once they are
  // in their own pivots - so grounding has to wait for it too, done by the
  // caller once straightening has actually happened. Trying to ground here
  // was worse than just early: a wheel-based measurement taken before
  // straightening (radius read as 0.52 m on a real 0.38 m wheel here) is
  // actively wrong, not merely premature.
  return {};
}

/* Returns a wheel's axle direction in world space, or null if it has no
 * usable geometry.
 *
 * A single wheel (a DISC - tyre, rim, brake disc, each roughly circular) has
 * vertices spreading widely in the two directions perpendicular to the
 * axle and narrowly along it: the covariance matrix C of those vertices has
 * one small eigenvalue, and the axle is ITS eigenvector.
 *
 * A model whose export fused a whole axle's left and right wheels into one
 * object (a ROD, elongated along the axle rather than flat across it - see
 * GARAGE's "axle-mode" note) has the OPPOSITE signature: one LARGE
 * eigenvalue along the axle, two similar small ones for the roughly
 * circular cross-section. Using the disc rule on a rod picks a
 * cross-section direction instead of the axle - confirmed against a real
 * Sketchfab-exported Porsche, where it aligned "straightening" rotations to
 * a direction roughly 90 degrees from the true axle and scattered the wheel
 * geometry across the scene once spinning was applied on top of that.
 *
 * Both cases are found with the same two power iterations - one directly on
 * C for the largest eigenvector, one on (trace*I - C) for the smallest -
 * and whichever eigenvalue is the outlier (compared through the Rayleigh
 * quotient, vTCv, against the implied middle eigenvalue from the trace)
 * decides which eigenvector is returned as the axle.
 *
 * Vertices are subsampled - a wheel can carry tens of thousands and the
 * direction is not a close call either way.
 *
 * Brake calipers and pads are excluded from the sample. They are real
 * children of a wheel node (CarConcept's "WheelFrontL" has a
 * "WheelFrontLBrakePad" child) but are bolted to the suspension upright on
 * a real car, not to the hub - they do not rotate with the wheel, and a
 * caliper sits at one specific angle around the disc rather than being
 * symmetric about the axle. Left in, they bias the measured axle off by a
 * few degrees toward that one asymmetric feature, which a spinning wheel
 * then visibly wobbles around. */
function measureAxle(wheel) {
  const pts = [];
  wheel.updateWorldMatrix(true, true);
  wheel.traverse((o) => {
    if (/caliper|pad/i.test(o.name || "")) return;
    const pos = o.isMesh && o.geometry?.attributes?.position;
    if (!pos) return;
    const step = Math.max(1, Math.floor(pos.count / 400));
    const v = new THREE.Vector3();
    for (let i = 0; i < pos.count; i += step) {
      v.fromBufferAttribute(pos, i).applyMatrix4(o.matrixWorld);
      pts.push(v.x, v.y, v.z);
    }
  });
  if (pts.length / 3 < 24) return null;

  const whole = covarianceAxes(pts);
  if (!whole) return null;

  if (whole.kind !== "ROD") return whole.axis;

  /* Refine a rod's axle by fitting each wheel separately rather than
   * trusting the whole fused object's own PCA.
   *
   * Confirmed on the Porsche: splitting the fused axle at its midpoint and
   * measuring each half as its own disc gives left/right axles only ~4
   * degrees apart (real toe/steer angle) - but the WHOLE object's rod axis
   * sat 15-19 degrees from BOTH of them. Suspension and steering-knuckle
   * geometry bundled into the same mesh as the tyres pulls the one-shot
   * whole-object estimate well off the true spin axis, on the front axle
   * far more than the rear (this model's front wheels are posed turned,
   * the rear are not) - which is exactly the "front wheels wobble much
   * worse than rear" symptom this fixes.
   *
   * Splitting along the already-known rod axis (projecting each point onto
   * it and dividing at the median) reliably separates left wheel from
   * right regardless of which world axis happens to be the axle. Each half
   * is then just a single wheel - a disc - so the ordinary smallest-
   * eigenvector rule applies with no further rod/disc test needed. */
  const axis = whole.axis;
  const projections = [];
  for (let i = 0; i < pts.length; i += 3) {
    projections.push((pts[i] - whole.mean[0]) * axis.x
                    + (pts[i + 1] - whole.mean[1]) * axis.y
                    + (pts[i + 2] - whole.mean[2]) * axis.z);
  }
  const sorted = projections.slice().sort((a, b) => a - b);
  const median = sorted[Math.floor(sorted.length / 2)];

  const leftPts = [], rightPts = [];
  for (let i = 0, p = 0; i < pts.length; i += 3, p++) {
    (projections[p] < median ? leftPts : rightPts).push(pts[i], pts[i + 1], pts[i + 2]);
  }
  const left = covarianceAxes(leftPts);
  const right = covarianceAxes(rightPts);
  if (!left || !right) return whole.axis;   // one side too sparse - fall back rather than fail

  // Eigenvectors have no inherent sign; align before averaging or an
  // accidental near-180-degree mismatch would average two good axes into a
  // near-zero vector.
  const rightAxis = left.axis.dot(right.axis) < 0 ? right.axis.clone().negate() : right.axis;
  return left.axis.clone().add(rightAxis).normalize();
}

/* Covariance-based principal axes of a flat [x,y,z,x,y,z,...] point array.
 * Returns the rod axis (largest eigenvalue direction) and the disc axis
 * (smallest), classified by whichever eigenvalue is the bigger outlier
 * relative to the implied middle one - large for a rod (elongated: an axle
 * or a fused pair of wheels), small for a disc (flat: a single wheel's
 * tyre, rim, or brake disc). Both power iterations converge in a handful
 * of steps because the eigenvalues are always well separated for these
 * shapes - no general eigensolver needed. */
function covarianceAxes(pts) {
  const n = pts.length / 3;
  if (n < 8) return null;

  let mx = 0, my = 0, mz = 0;
  for (let i = 0; i < pts.length; i += 3) { mx += pts[i]; my += pts[i + 1]; mz += pts[i + 2]; }
  mx /= n; my /= n; mz /= n;

  let xx = 0, xy = 0, xz = 0, yy = 0, yz = 0, zz = 0;
  for (let i = 0; i < pts.length; i += 3) {
    const dx = pts[i] - mx, dy = pts[i + 1] - my, dz = pts[i + 2] - mz;
    xx += dx * dx; xy += dx * dy; xz += dx * dz;
    yy += dy * dy; yz += dy * dz; zz += dz * dz;
  }
  const tr = xx + yy + zz;
  if (tr <= 0) return null;
  const C = [xx, xy, xz, xy, yy, yz, xz, yz, zz];

  const power = (m) => {
    let vx = 1, vy = 1, vz = 1;
    for (let it = 0; it < 24; it++) {
      const nx = m[0] * vx + m[1] * vy + m[2] * vz;
      const ny = m[3] * vx + m[4] * vy + m[5] * vz;
      const nz = m[6] * vx + m[7] * vy + m[8] * vz;
      const len = Math.hypot(nx, ny, nz);
      if (len < 1e-12) return null;
      vx = nx / len; vy = ny / len; vz = nz / len;
    }
    return new THREE.Vector3(vx, vy, vz);
  };
  const rayleigh = (v) => {
    const cx = C[0] * v.x + C[1] * v.y + C[2] * v.z;
    const cy = C[3] * v.x + C[4] * v.y + C[5] * v.z;
    const cz = C[6] * v.x + C[7] * v.y + C[8] * v.z;
    return v.x * cx + v.y * cy + v.z * cz;
  };

  // Largest eigenvector of C directly; smallest via (trace*I - C), which
  // swaps the ordering so the smallest becomes that matrix's dominant
  // eigenvector.
  const rodAxis = power(C);
  const discAxis = power([tr - xx, -xy, -xz, -xy, tr - yy, -yz, -xz, -yz, tr - zz]);
  if (!rodAxis || !discAxis) return null;

  const lambdaMax = rayleigh(rodAxis);
  const lambdaMin = rayleigh(discAxis);
  const lambdaMid = tr - lambdaMax - lambdaMin;   // the one eigenvalue neither power iteration found

  const rodRatio = lambdaMid > 1e-9 ? lambdaMax / lambdaMid : Infinity;
  const discRatio = lambdaMin > 1e-9 ? lambdaMid / lambdaMin : Infinity;
  const isRod = rodRatio > discRatio;
  return { axis: isRod ? rodAxis : discAxis, kind: isRod ? "ROD" : "DISC", mean: [mx, my, mz] };
}

/* Hides any mesh that is a baked backdrop rather than part of the car: flat
 * (near-zero extent on one axis) and covering nearly the model's whole
 * footprint on the other two. Some exports - this happened with a Sketchfab
 * download - ship a ground plane baked into the scene, which then fights the
 * dashboard's own procedural road (two floors, and the seam between the
 * car's shadow and the real one is visible). A license plate or a body
 * panel is also flat, but nowhere near the size of the whole car, which is
 * the distinction this uses. */
function hideBackdropPlanes(model) {
  const whole = new THREE.Box3().setFromObject(model).getSize(new THREE.Vector3());
  const wholeDims = [whole.x, whole.y, whole.z];
  // Indexed by thin axis: the area of the OTHER two axes, i.e. axis 0 thin
  // (x) needs y*z, axis 1 (y) needs x*z, axis 2 (z) needs x*y.
  const wholeArea = [whole.y * whole.z, whole.x * whole.z, whole.x * whole.y];

  model.traverse((o) => {
    if (!o.isMesh) return;
    const size = new THREE.Box3().setFromObject(o).getSize(new THREE.Vector3());
    const dims = [size.x, size.y, size.z];
    const thinAxis = dims.indexOf(Math.min(...dims));
    if (dims[thinAxis] > Math.max(...wholeDims) * 0.01) return;   // not flat enough
    const others = dims.filter((_, i) => i !== thinAxis);
    const area = others[0] * others[1];
    if (area > wholeArea[thinAxis] * 0.7) {
      o.visible = false;
    }
  });
}

/* How far a model's vertices spread along a given world-space direction -
 * used by orientFromWheels()'s axle-node fallback to tell "up" from "side"
 * by the one fact true of every car: it is wider than it is tall. Coarse on
 * purpose - a sampled AABB projection, not a tight convex hull - because the
 * two candidate directions differ enough in practice not to need one. */
function extentAlong(model, dir) {
  let lo = Infinity, hi = -Infinity;
  const v = new THREE.Vector3();
  const box = new THREE.Box3().setFromObject(model);
  const corners = [
    [box.min.x, box.min.y, box.min.z], [box.max.x, box.min.y, box.min.z],
    [box.min.x, box.max.y, box.min.z], [box.max.x, box.max.y, box.min.z],
    [box.min.x, box.min.y, box.max.z], [box.max.x, box.min.y, box.max.z],
    [box.min.x, box.max.y, box.max.z], [box.max.x, box.max.y, box.max.z],
  ];
  for (const c of corners) {
    const d = v.set(...c).dot(dir);
    lo = Math.min(lo, d);
    hi = Math.max(hi, d);
  }
  return hi - lo;
}

/* A soft dark patch directly under the car. The shadow map alone leaves a
 * gap of light between the tyres and the road at grazing angles, and that
 * gap is what makes a car look like it is hovering. Models that ship their
 * own baked occlusion texture use it; the rest get one sized to their own
 * measured footprint. */
function addContactShadow(scene, fit, spec) {
  const mat = new THREE.MeshBasicMaterial({
    blending: THREE.MultiplyBlending, transparent: true,
    depthWrite: false, toneMapped: false,
  });

  // Deliberately parented to the scene, not to the car: the car's group
  // carries the measured orientation rotation, so a plane added there would
  // be tilted by it, and carRoot carries the braking pitch, which would tip
  // the shadow into the road.
  //
  // Positioned at fit.centre's X/Z rather than left at the world origin.
  // orientFromWheels() only ever adjusts group's Y (to ground it) - X and Z
  // stay at the model's raw, as-authored offset from its own local origin,
  // which is not necessarily near (0,0). Confirmed on CarConcept: its body
  // sits 0.24 m off origin along the car's own length, so a shadow fixed at
  // the origin left a gap past the far end of the shadow with nothing under
  // it - which reads as that end of the car floating, not as a car with a
  // slightly misplaced shadow.
  const holder = new THREE.Group();
  holder.position.set(fit.centre.x, 0.006, fit.centre.z);   // 0.006: just clear of the road, no z-fighting
  scene.add(holder);

  let mesh;
  if (spec.ao) {
    // A baked top-down shadow, authored with the car's length along the
    // texture's V axis. Yawing the holder puts that length along world X,
    // which is where the car points once oriented.
    const [w, l] = spec.aoSize;
    mesh = new THREE.Mesh(new THREE.PlaneGeometry(w, l), mat);
    holder.rotation.y = Math.PI / 2;
    new THREE.TextureLoader().load(spec.ao, (tex) => {
      tex.colorSpace = THREE.SRGBColorSpace;
      mat.map = tex;
      mat.needsUpdate = true;
    });
  } else {
    // No baked shadow shipped with this model: fall back to a soft blob
    // sized to the footprint measured from the model itself.
    mesh = new THREE.Mesh(
      new THREE.PlaneGeometry(fit.size.x * 1.15, fit.size.z * 1.25), mat);
    mat.map = makeBlobShadowTexture();
  }
  mesh.rotation.x = -Math.PI / 2;
  mesh.renderOrder = 2;
  holder.add(mesh);
  return holder;
}

function makeBlobShadowTexture() {
  const S = 256, c = document.createElement("canvas");
  c.width = c.height = S;
  const g = c.getContext("2d");
  g.fillStyle = "#ffffff";
  g.fillRect(0, 0, S, S);
  const grad = g.createRadialGradient(S / 2, S / 2, 0, S / 2, S / 2, S / 2);
  grad.addColorStop(0.00, "rgba(40,44,52,0.80)");
  grad.addColorStop(0.45, "rgba(70,76,86,0.45)");
  grad.addColorStop(0.75, "rgba(140,146,156,0.15)");
  grad.addColorStop(1.00, "rgba(255,255,255,0)");
  g.fillStyle = grad;
  g.fillRect(0, 0, S, S);
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

/* Builds the replacement materials for a car that needs re-skinning. Only
 * models shipping flat placeholder materials want this - anything authored
 * with real PBR maps is left alone, because overriding those is what made an
 * earlier version look like plastic. */
function buildReskin(spec) {
  if (!spec) return {};
  const out = {};
  for (const [name, def] of Object.entries(spec)) {
    if (name === "map") continue;
    out[name] = new THREE.MeshPhysicalMaterial(def);
  }
  return out;
}

/* Asphalt with a dashed centre line, drawn once into a canvas. One tile is
 * ROAD_STRIPE_M metres of road, which is what lets the scroll offset be
 * computed directly from metres travelled. */
function makeRoadTexture() {
  const W = 512, H = 512;
  const c = document.createElement("canvas");
  c.width = W; c.height = H;
  const g = c.getContext("2d");

  g.fillStyle = "#2b3037";
  g.fillRect(0, 0, W, H);

  for (let i = 0; i < 14000; i++) {         // asphalt grain
    const v = 32 + Math.random() * 32;
    g.fillStyle = `rgb(${v},${v + 3},${v + 8})`;
    g.fillRect(Math.random() * W, Math.random() * H, 2, 2);
  }

  // Real markings are a 3 m line in a 12 m cycle, so the painted quarter of
  // this tile is literally a 3 m dash - which doubles as a speed reference:
  // one dash passing the car is 12 m travelled.
  g.fillStyle = "#dde5ee";
  g.globalAlpha = 0.92;
  g.fillRect(0, H / 2 - 7, W * 0.25, 14);
  g.globalAlpha = 1;

  g.fillStyle = "#b3bec9";                  // lane edges
  g.globalAlpha = 0.55;
  g.fillRect(0, 26, W, 9);
  g.fillRect(0, H - 35, W, 9);
  g.globalAlpha = 1;

  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

/* Fine random bumps for the road. Without this the asphalt reflects the sky
 * as a perfect mirror across the whole plane, which is the single clearest
 * "this is a flat polygon" tell in the scene. Normal maps are linear data,
 * so this one must NOT be tagged sRGB. */
function makeRoadNormalMap() {
  const S = 256, c = document.createElement("canvas");
  c.width = c.height = S;
  const g = c.getContext("2d");
  const img = g.createImageData(S, S);

  // Height field first, then a central difference for the normal - cheaper
  // and smoother than perturbing the normal directly.
  const h = new Float32Array(S * S);
  for (let i = 0; i < h.length; i++) h[i] = Math.random();
  const at = (x, y) => h[((y + S) % S) * S + ((x + S) % S)];

  for (let y = 0; y < S; y++) {
    for (let x = 0; x < S; x++) {
      const dx = at(x + 1, y) - at(x - 1, y);
      const dy = at(x, y + 1) - at(x, y - 1);
      const n = [-dx, -dy, 1];
      const len = Math.hypot(n[0], n[1], n[2]);
      const o = (y * S + x) * 4;
      img.data[o]     = ((n[0] / len) * 0.5 + 0.5) * 255;
      img.data[o + 1] = ((n[1] / len) * 0.5 + 0.5) * 255;
      img.data[o + 2] = ((n[2] / len) * 0.5 + 0.5) * 255;
      img.data[o + 3] = 255;
    }
  }
  g.putImageData(img, 0, 0);
  return new THREE.CanvasTexture(c);
}
