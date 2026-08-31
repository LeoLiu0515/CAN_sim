/* Three.js vehicle scene for the CAN simulation dashboard.
 *
 * The car is a real glTF model - a Ferrari 458 Italia by vicent091036
 * (sketchfab.com/models/57bf6cc56931426e87494f554df1dab6), the same asset
 * three.js ships with its own car-materials example. It is vendored under
 * tools/vendor/ along with three.js itself so this tool keeps working with
 * no internet. Credit is shown in the page footer; keep it there.
 *
 * Everything is in real-world units: 1 scene unit = 1 metre, and the model's
 * own wheel centres sit 0.358 m above the ground, which is the wheel radius
 * used below. That matters for more than tidiness - the wheel spin and the
 * ground scroll are both derived from the same speed in metres per second
 * and the same wheel radius, so they satisfy rolling-without-slipping by
 * construction:
 *
 *     omega = v / r          (rad/s, wheel)
 *     ground moves at v      (m/s, same v)
 *
 * An earlier version had them as two independently guessed constants with no
 * relationship to each other, and the tyres visibly outran the road. There is
 * deliberately no separate "road speed" tuning value here: if the road ever
 * looks out of step with the tyres again, the bug is in this file's use of
 * WHEEL_RADIUS_M, not a number that needs nudging.
 *
 * Model axes (from the glTF node transforms): X is width, Y is up, Z is
 * length with the nose at -Z. The whole model is yawed to face +X to match
 * the road, and the wheels therefore spin about their own local X.
 */

import * as THREE from "three";
import { OrbitControls } from "./vendor/OrbitControls.js";
import { RoomEnvironment } from "./vendor/RoomEnvironment.js";
import { GLTFLoader } from "./vendor/GLTFLoader.js";
import { DRACOLoader } from "./vendor/DRACOLoader.js";

const WHEEL_RADIUS_M = 0.358;    // the model's own wheel-centre height
const ROAD_STRIPE_M  = 12.0;     // one dash + gap cycle (real markings: 3 m in 12 m)
const ROAD_LENGTH_M  = 120;
const ROAD_WIDTH_M   = 11;

export function createScene(canvas, onStatus) {
  const say = onStatus || function () {};

  const renderer = new THREE.WebGLRenderer({
    canvas, antialias: true, alpha: false, powerPreference: "high-performance",
  });
  renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
  renderer.shadowMap.enabled = true;
  renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.0;

  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0x070a10);
  scene.fog = new THREE.Fog(0x070a10, 16, 46);

  // A room environment gives the paint something to reflect. Without it,
  // clearcoat and metalness have nothing to work with and the car reads as
  // flat coloured plastic no matter how the lights are set.
  const pmrem = new THREE.PMREMGenerator(renderer);
  scene.environment = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;

  const camera = new THREE.PerspectiveCamera(36, 1, 0.1, 200);
  const HOME = { pos: [5.6, 2.1, 4.9], target: [0, 0.62, 0] };
  camera.position.set(...HOME.pos);

  const controls = new OrbitControls(camera, canvas);
  controls.enableDamping = true;
  controls.dampingFactor = 0.07;
  controls.target.set(...HOME.target);
  controls.minDistance = 3.0;
  controls.maxDistance = 18;
  controls.maxPolarAngle = Math.PI * 0.495;   // never let the camera under the road
  controls.enablePan = false;
  controls.autoRotateSpeed = 0.7;

  /* ---------------------------------------------------------------- lights */
  scene.add(new THREE.HemisphereLight(0x9fc4ff, 0x0a0d12, 0.5));

  const key = new THREE.DirectionalLight(0xffffff, 2.2);
  key.position.set(5.5, 8.5, 4.5);
  key.castShadow = true;
  key.shadow.mapSize.set(2048, 2048);
  key.shadow.camera.near = 1;
  key.shadow.camera.far = 30;
  key.shadow.camera.left = -6;
  key.shadow.camera.right = 6;
  key.shadow.camera.top = 6;
  key.shadow.camera.bottom = -6;
  key.shadow.bias = -0.0009;
  scene.add(key);

  const rimL = new THREE.DirectionalLight(0x66ccff, 1.0);
  rimL.position.set(-6, 3, -5);
  scene.add(rimL);

  const rimR = new THREE.DirectionalLight(0xff8866, 0.45);
  rimR.position.set(-4, 2, 6);
  scene.add(rimR);

  /* ------------------------------------------------------------------ road */
  const roadTex = makeRoadTexture();
  roadTex.wrapS = roadTex.wrapT = THREE.RepeatWrapping;
  // One texture tile spans ROAD_STRIPE_M metres along X, which is what lets
  // the scroll offset in update() be computed straight from metres travelled.
  roadTex.repeat.set(ROAD_LENGTH_M / ROAD_STRIPE_M, 1);
  roadTex.anisotropy = renderer.capabilities.getMaxAnisotropy();

  const road = new THREE.Mesh(
    new THREE.PlaneGeometry(ROAD_LENGTH_M, ROAD_WIDTH_M),
    new THREE.MeshStandardMaterial({ map: roadTex, roughness: 0.93, metalness: 0.0 })
  );
  road.rotation.x = -Math.PI / 2;
  road.receiveShadow = true;
  scene.add(road);

  /* ------------------------------------------------------------------- car */
  const carRoot = new THREE.Group();
  // Model noses along -Z; yaw it to face +X, the direction the road scrolls.
  carRoot.rotation.y = -Math.PI / 2;
  scene.add(carRoot);

  const paintMat = new THREE.MeshPhysicalMaterial({
    color: 0x1c4e80, metalness: 0.55, roughness: 0.22,
    clearcoat: 1.0, clearcoatRoughness: 0.04,
  });
  const detailMat = new THREE.MeshStandardMaterial({
    color: 0xc4ccd4, metalness: 1.0, roughness: 0.28,
  });
  const glassMat = new THREE.MeshPhysicalMaterial({
    color: 0x111a22, metalness: 0.0, roughness: 0.06,
    transparent: true, opacity: 0.55, clearcoat: 1.0,
  });
  // Taillights: emissive is driven from the brake level every frame, so this
  // material is the one thing the board's brake reading physically changes
  // about the model rather than only about an overlay.
  const tailMat = new THREE.MeshStandardMaterial({
    color: 0x4a0d0d, emissive: 0xff1a1a, emissiveIntensity: 0.25,
    roughness: 0.3, metalness: 0.0,
  });

  const blurMat = new THREE.MeshBasicMaterial({
    map: makeSpinBlurTexture(), transparent: true, opacity: 0,
    depthWrite: false, side: THREE.DoubleSide,
  });

  const brakeSpill = new THREE.PointLight(0xff2b2b, 0, 6, 2);
  brakeSpill.position.set(-3.1, 0.55, 0);
  scene.add(brakeSpill);

  let wheels = [];
  let ready = false;

  say("loading model");
  const draco = new DRACOLoader();
  draco.setDecoderPath("/vendor/draco/");
  const gltfLoader = new GLTFLoader();
  gltfLoader.setDRACOLoader(draco);

  // A watchdog, because the failure mode this replaced was the loader simply
  // never calling any of its three callbacks and the page sitting on
  // "loading model" forever with nothing in the console to go on.
  const watchdog = setTimeout(() => {
    if (!ready) say("model still loading after 20s - check the browser console");
  }, 20000);

  gltfLoader.load("/vendor/ferrari.glb", (gltf) => {
   try {
    clearTimeout(watchdog);
    const model = gltf.scene.children[0];
    if (!model) throw new Error("glTF scene has no root child");

    model.traverse((o) => {
      if (o.isMesh) { o.castShadow = true; o.receiveShadow = true; }
    });

    // Re-skin the parts the dashboard cares about. The model ships with its
    // own materials; these replace them so the paint reacts to the scene's
    // environment map and the taillights can be driven by the brake.
    const skin = {
      body: paintMat,
      rim_fl: detailMat, rim_fr: detailMat, rim_rl: detailMat, rim_rr: detailMat,
      trim: detailMat,
      glass: glassMat,
    };
    for (const [name, mat] of Object.entries(skin)) {
      const part = model.getObjectByName(name);
      if (part) part.material = mat;
    }
    // The red lens parts are named differently across exports of this model,
    // so match on the material name too rather than relying on one node name.
    model.traverse((o) => {
      if (!o.isMesh || !o.material) return;
      const n = (o.material.name || "") + " " + (o.name || "");
      if (/taillight|lights_red/i.test(n)) o.material = tailMat;
    });

    for (const n of ["wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr"]) {
      const w = model.getObjectByName(n);
      if (!w) continue;
      wheels.push(w);

      // Motion-blur stand-in, parented to the wheel so it inherits the hub's
      // position without having to measure it. It is radially symmetric, so
      // spinning with the wheel costs nothing and shows nothing - which is
      // exactly the point: it has no angular detail left to strobe.
      const box = new THREE.Box3().setFromObject(w);
      const halfWidth = (box.max.x - box.min.x) / 2;
      const outward = w.position.x > 0 ? 1 : -1;
      const disc = new THREE.Mesh(
        new THREE.CircleGeometry(WHEEL_RADIUS_M * 0.68, 40), blurMat);
      disc.rotation.y = Math.PI / 2;                       // face along local X
      disc.position.x = outward * (halfWidth * 0.62);
      w.add(disc);
    }

    // Baked contact shadow that travels with the car, on top of the real
    // shadow map - it is what stops the car looking like it floats.
    new THREE.TextureLoader().load("/vendor/ferrari_ao.png", (tex) => {
      tex.colorSpace = THREE.SRGBColorSpace;
      const ao = new THREE.Mesh(
        new THREE.PlaneGeometry(0.655 * 4, 1.3 * 4),
        new THREE.MeshBasicMaterial({
          map: tex, blending: THREE.MultiplyBlending,
          toneMapped: false, transparent: true,
        }));
      ao.rotation.x = -Math.PI / 2;
      ao.position.y = 0.005;
      ao.renderOrder = 2;
      model.add(ao);
    });

    carRoot.add(model);
    ready = true;
    say("");
   } catch (err) {
    // Without this the exception is swallowed by the loader and the page
    // just sits on "loading model" with no clue what went wrong.
    clearTimeout(watchdog);
    console.error(err);
    say("model loaded but setup failed: " + (err.message || err));
   }
  },
  (ev) => {
    if (ev.total) say("loading model " + Math.round((ev.loaded / ev.total) * 100) + "%");
  },
  (err) => {
    clearTimeout(watchdog);
    console.error(err);
    say("model failed to load: " + ((err && (err.message || err.type)) || "see console"));
  });

  /* ------------------------------------------------------------------ state */
  let wheelAngle = 0;       // radians
  let roadDistance = 0;     // metres travelled, drives the texture offset

  function resize() {
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (w === 0 || h === 0) return;
    if (canvas.width !== w || canvas.height !== h) {
      renderer.setSize(w, h, false);
      camera.aspect = w / h;
      camera.updateProjectionMatrix();
    }
  }

  /* speedKmh and brakeLevel come from the board, already smoothed by the
   * caller so this stays fluid between the board's own slower updates. */
  function update(dt, speedKmh, braking, brakeLevel) {
    const v = speedKmh / 3.6;                 // m/s - the single source for both

    // omega = v / r. Negative because the model noses along -Z: a positive
    // rotation about local X would carry the top of the wheel toward +Z,
    // which is backwards.
    wheelAngle -= (v / WHEEL_RADIUS_M) * dt;
    for (const w of wheels) w.rotation.x = wheelAngle;

    roadDistance += v * dt;                   // same v, so the contact patch matches
    // three.js samples uv*repeat + offset, so a RISING offset slides the
    // pattern toward -u (here -X): the ground moving backwards past a car
    // driving forwards.
    roadTex.offset.x = (roadDistance / ROAD_STRIPE_M) % 1;

    /* A wheel turning at the physically correct rate crosses more than half
     * a spoke period per frame above roughly 45 km/h, so it aliases and
     * strobes backwards - the wagon-wheel effect, which reads exactly like
     * "the wheels are spinning the wrong way". Slowing the wheel to hide
     * that would break the rolling constraint above, so instead a blurred
     * disc fades in over 12-40 km/h, which is also what a real wheel looks
     * like at speed. */
    blurMat.opacity = Math.max(0, Math.min(1, (Math.abs(speedKmh) - 12) / 28)) * 0.85;

    const target = 0.25 + (braking ? 2.4 + (brakeLevel / 100) * 1.6 : 0);
    tailMat.emissiveIntensity += (target - tailMat.emissiveIntensity) * Math.min(dt * 12, 1);
    const spill = braking ? 2.0 + (brakeLevel / 100) * 2.2 : 0;
    brakeSpill.intensity += (spill - brakeSpill.intensity) * Math.min(dt * 12, 1);

    // A touch of nose-dive under braking - small, but it is what makes the
    // car look loaded. Negative about Z because the car faces +X after the
    // yaw above, so a positive rotation would lift the nose.
    const pitch = braking ? -0.015 * (brakeLevel / 100) : 0;
    carRoot.rotation.z += (pitch - carRoot.rotation.z) * Math.min(dt * 6, 1);

    controls.update();
    resize();
    renderer.render(scene, camera);
  }

  function setPaint(hex) { paintMat.color.setHex(hex); }
  function setAutoRotate(on) { controls.autoRotate = on; }
  function resetView() {
    camera.position.set(...HOME.pos);
    controls.target.set(...HOME.target);
    controls.update();
  }
  function isReady() { return ready; }

  resize();
  return { update, setPaint, setAutoRotate, resetView, isReady };
}

/* What a rim looks like once it is turning too fast for the eye to resolve
 * individual spokes: concentric bands, brightest where the spokes sweep,
 * fading between hub and rim. Drawn as rings precisely because a blur has no
 * angular detail left - that is what stops it strobing the way spokes do. */
function makeSpinBlurTexture() {
  const S = 256, c = document.createElement("canvas");
  c.width = c.height = S;
  const g = c.getContext("2d");
  const mid = S / 2;

  const grad = g.createRadialGradient(mid, mid, 0, mid, mid, mid);
  grad.addColorStop(0.00, "rgba(150,160,172,0.95)");
  grad.addColorStop(0.24, "rgba(140,152,166,0.80)");
  grad.addColorStop(0.40, "rgba(96,110,126,0.45)");
  grad.addColorStop(0.60, "rgba(132,146,162,0.66)");
  grad.addColorStop(0.80, "rgba(120,134,150,0.58)");
  grad.addColorStop(0.94, "rgba(160,172,186,0.80)");
  grad.addColorStop(1.00, "rgba(160,172,186,0.00)");
  g.fillStyle = grad;
  g.beginPath();
  g.arc(mid, mid, mid, 0, Math.PI * 2);
  g.fill();

  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

/* Asphalt with a dashed centre line, drawn once into a canvas. One tile is
 * ROAD_STRIPE_M metres of road, which is what lets the scroll offset be
 * computed directly from metres travelled. */
function makeRoadTexture() {
  const W = 512, H = 512;
  const c = document.createElement("canvas");
  c.width = W; c.height = H;
  const g = c.getContext("2d");

  g.fillStyle = "#1b2028";
  g.fillRect(0, 0, W, H);

  for (let i = 0; i < 9000; i++) {          // asphalt grain
    const v = 24 + Math.random() * 26;
    g.fillStyle = `rgb(${v},${v + 3},${v + 8})`;
    g.fillRect(Math.random() * W, Math.random() * H, 2, 2);
  }

  // Real markings are a 3 m line in a 12 m cycle, so the painted quarter of
  // this tile is literally a 3 m dash - which doubles as a speed reference:
  // one dash passing the car is 12 m travelled.
  g.fillStyle = "#c9d4e0";
  g.globalAlpha = 0.85;
  g.fillRect(0, H / 2 - 7, W * 0.25, 14);
  g.globalAlpha = 1;

  g.fillStyle = "#8f9dab";                  // lane edges
  g.globalAlpha = 0.5;
  g.fillRect(0, 24, W, 9);
  g.fillRect(0, H - 33, W, 9);
  g.globalAlpha = 1;

  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}
