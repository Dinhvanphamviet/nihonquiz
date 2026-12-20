import * as THREE from "three";

export interface SakuraSceneController {
  dispose: () => void;
}

interface PetalState {
  x: number;
  y: number;
  z: number;
  size: number;
  fallSpeed: number;
  windSpeed: number;
  swayAmp: number;
  swayFreq: number;
  phase: number;
  rotX: number;
  rotY: number;
  rotZ: number;
  rotSpeedX: number;
  rotSpeedY: number;
  rotSpeedZ: number;
}

const MAX_PETALS = 44;
const MIN_PETALS = 20;
const BASE_AREA_PER_PETAL = 31_000; // ~28 petals on a 1180x736 desktop window
const MAX_DELTA_SECONDS = 0.05;
const EDGE_MARGIN = 36;
const PETAL_ASPECT = 1.18;

const PALETTE: readonly { hex: string; weight: number }[] = [
  { hex: "#D6A5A8", weight: 0.48 },
  { hex: "#E5C6C5", weight: 0.38 },
  { hex: "#B96E75", weight: 0.14 },
];

function randomRange(min: number, max: number): number {
  return min + Math.random() * (max - min);
}

function pickPaletteColor(): THREE.Color {
  const r = Math.random();
  let acc = 0;
  for (const entry of PALETTE) {
    acc += entry.weight;
    if (r <= acc) {
      return new THREE.Color(entry.hex);
    }
  }
  return new THREE.Color(PALETTE[0].hex);
}

function computePetalCount(width: number, height: number): number {
  const count = Math.round((width * height) / BASE_AREA_PER_PETAL);
  return Math.max(MIN_PETALS, Math.min(MAX_PETALS, count));
}

function computePixelRatio(width: number, height: number): number {
  const dpr = window.devicePixelRatio || 1;
  // Cap drawing buffer density more aggressively on large high-DPI monitors
  const maxRatio = width * height > 1_400_000 ? 1.25 : 1.5;
  return Math.min(dpr, maxRatio);
}

function createPetalTexture(): THREE.CanvasTexture | null {
  const canvas = document.createElement("canvas");
  canvas.width = 128;
  canvas.height = 128;

  const ctx = canvas.getContext("2d");
  if (!ctx) return null;

  ctx.clearRect(0, 0, 128, 128);
  ctx.save();
  ctx.translate(64, 64);

  // Organic sakura petal silhouette with delicate top notch (sakura-kire)
  const drawPetalPath = () => {
    ctx.beginPath();
    ctx.moveTo(0, 50); // Tapered base
    ctx.bezierCurveTo(28, 34, 42, 4, 34, -26);
    ctx.bezierCurveTo(28, -46, 14, -54, 4, -46);
    ctx.lineTo(0, -35); // Subtle V-notch at tip
    ctx.lineTo(-4, -46);
    ctx.bezierCurveTo(-14, -54, -28, -46, -34, -26);
    ctx.bezierCurveTo(-42, 4, -28, 34, 0, 50);
    ctx.closePath();
  };

  // Neutral white-luminance gradient so per-instance palette colors stay faithful
  const fillGrad = ctx.createLinearGradient(0, -52, 0, 50);
  fillGrad.addColorStop(0, "rgba(255, 255, 255, 0.96)");
  fillGrad.addColorStop(0.55, "rgba(252, 248, 248, 0.92)");
  fillGrad.addColorStop(1, "rgba(235, 224, 224, 0.78)");

  drawPetalPath();
  ctx.fillStyle = fillGrad;
  ctx.fill();

  // Very subtle central crease highlight for organic depth
  const veinGrad = ctx.createLinearGradient(0, -34, 0, 44);
  veinGrad.addColorStop(0, "rgba(255, 255, 255, 0.0)");
  veinGrad.addColorStop(0.45, "rgba(255, 255, 255, 0.22)");
  veinGrad.addColorStop(1, "rgba(220, 200, 200, 0.14)");

  ctx.beginPath();
  ctx.moveTo(0, 44);
  ctx.quadraticCurveTo(2, 4, 0, -32);
  ctx.strokeStyle = veinGrad;
  ctx.lineWidth = 2;
  ctx.stroke();

  ctx.restore();

  const texture = new THREE.CanvasTexture(canvas);
  texture.colorSpace = THREE.SRGBColorSpace;
  texture.needsUpdate = true;
  return texture;
}

/**
 * Picks an X coordinate biased toward the left/right margins and open areas,
 * keeping the central area behind the headline and demo question card calmer.
 */
function sampleSpawnX(width: number, fromLeftEdge = false): number {
  const halfW = width / 2;
  if (fromLeftEdge) {
    return -halfW - randomRange(8, EDGE_MARGIN);
  }

  // Approximate half-width of the central text + card reading band
  const centerHalf = Math.min(halfW * 0.62, 470);
  const sideSpace = Math.max(0, halfW - centerHalf);

  // Prefer side bands (~74% of spawns) when margins exist, with sparser center drift (~26%)
  if (sideSpace > 48 && Math.random() < 0.74) {
    const isLeft = Math.random() < 0.54; // Slightly favor left to balance gentle rightward breeze
    return isLeft
      ? randomRange(-halfW - 12, -centerHalf)
      : randomRange(centerHalf, halfW + 12);
  }

  // Even on narrower viewports, softly bias toward the outer thirds
  if (Math.random() < 0.65) {
    const isLeft = Math.random() < 0.54;
    return isLeft
      ? randomRange(-halfW, -halfW * 0.38)
      : randomRange(halfW * 0.38, halfW);
  }

  return randomRange(-halfW * 0.65, halfW * 0.65);
}

function createPetalState(width: number, height: number, initial: boolean): PetalState {
  const halfH = height / 2;
  const fromLeft = !initial && Math.random() < 0.18;

  return {
    x: sampleSpawnX(width, fromLeft),
    y: initial
      ? randomRange(-halfH - EDGE_MARGIN, halfH + EDGE_MARGIN)
      : fromLeft
        ? randomRange(-halfH * 0.2, halfH)
        : halfH + randomRange(10, EDGE_MARGIN + 40),
    z: randomRange(-40, 40),
    size: randomRange(12, 20),
    fallSpeed: randomRange(18, 33),
    windSpeed: randomRange(7, 16),
    swayAmp: randomRange(10, 22),
    swayFreq: randomRange(0.45, 0.95),
    phase: randomRange(0, Math.PI * 2),
    rotX: randomRange(0, Math.PI * 2),
    rotY: randomRange(0, Math.PI * 2),
    rotZ: randomRange(0, Math.PI * 2),
    rotSpeedX: randomRange(0.35, 0.95) * (Math.random() < 0.5 ? 1 : -1),
    rotSpeedY: randomRange(0.3, 0.85) * (Math.random() < 0.5 ? 1 : -1),
    rotSpeedZ: randomRange(-0.5, 0.5),
  };
}

export function createSakuraScene(container: HTMLElement): SakuraSceneController | null {
  let renderer: THREE.WebGLRenderer;
  try {
    renderer = new THREE.WebGLRenderer({
      alpha: true,
      antialias: true,
      depth: false,
      powerPreference: "low-power",
    });
  } catch {
    return null;
  }

  const gl = renderer.getContext();
  if (!gl || gl.isContextLost()) {
    renderer.dispose();
    return null;
  }

  const texture = createPetalTexture();
  if (!texture) {
    renderer.dispose();
    return null;
  }

  const canvas = renderer.domElement;
  canvas.setAttribute("aria-hidden", "true");
  canvas.className = "pointer-events-none block h-full w-full";
  container.appendChild(canvas);

  renderer.setClearColor(0x000000, 0);
  renderer.outputColorSpace = THREE.SRGBColorSpace;

  let width = Math.max(1, container.clientWidth);
  let height = Math.max(1, container.clientHeight);

  const scene = new THREE.Scene();
  const camera = new THREE.OrthographicCamera(
    -width / 2,
    width / 2,
    height / 2,
    -height / 2,
    -200,
    200,
  );
  camera.position.z = 100;

  const geometry = new THREE.PlaneGeometry(1, PETAL_ASPECT);
  const material = new THREE.MeshBasicMaterial({
    map: texture,
    transparent: true,
    opacity: 0.78,
    side: THREE.DoubleSide,
    depthWrite: false,
    depthTest: false,
  });

  const mesh = new THREE.InstancedMesh(geometry, material, MAX_PETALS);
  mesh.frustumCulled = false;

  const petals: PetalState[] = [];
  for (let i = 0; i < MAX_PETALS; i++) {
    petals.push(createPetalState(width, height, true));
    mesh.setColorAt(i, pickPaletteColor());
  }
  if (mesh.instanceColor) {
    mesh.instanceColor.needsUpdate = true;
  }

  let activeCount = computePetalCount(width, height);
  mesh.count = activeCount;
  scene.add(mesh);

  const dummy = new THREE.Object3D();

  let disposed = false;
  let contextLost = false;
  let rafId: number | null = null;
  let lastTimestamp: number | null = null;
  let elapsed = 0;

  const reducedMotionQuery = window.matchMedia("(prefers-reduced-motion: reduce)");
  let reducedMotion = reducedMotionQuery.matches;

  const syncMatricesAndRender = () => {
    if (disposed || contextLost) return;

    for (let i = 0; i < activeCount; i++) {
      const p = petals[i];
      dummy.position.set(p.x, p.y, p.z);
      dummy.rotation.set(p.rotX, p.rotY, p.rotZ);
      dummy.scale.set(p.size, p.size, 1);
      dummy.updateMatrix();
      mesh.setMatrixAt(i, dummy.matrix);
    }

    mesh.instanceMatrix.needsUpdate = true;
    renderer.render(scene, camera);
  };

  const applySize = (nextWidth: number, nextHeight: number) => {
    const safeW = Math.max(1, Math.round(nextWidth));
    const safeH = Math.max(1, Math.round(nextHeight));
    const prevW = width;
    const prevH = height;

    width = safeW;
    height = safeH;

    camera.left = -width / 2;
    camera.right = width / 2;
    camera.top = height / 2;
    camera.bottom = -height / 2;
    camera.updateProjectionMatrix();

    renderer.setPixelRatio(computePixelRatio(width, height));
    renderer.setSize(width, height, false);

    // Keep existing petals proportionally distributed when window size changes
    if (prevW > 1 && prevH > 1 && (prevW !== width || prevH !== height)) {
      const scaleX = width / prevW;
      const scaleY = height / prevH;
      for (let i = 0; i < MAX_PETALS; i++) {
        petals[i].x *= scaleX;
        petals[i].y *= scaleY;
      }
    }

    activeCount = computePetalCount(width, height);
    mesh.count = activeCount;

    syncMatricesAndRender();
  };

  const stopLoop = () => {
    if (rafId !== null) {
      cancelAnimationFrame(rafId);
      rafId = null;
    }
    lastTimestamp = null;
  };

  const tick = (now: number) => {
    if (disposed || contextLost || reducedMotion || document.hidden) {
      rafId = null;
      lastTimestamp = null;
      return;
    }

    if (lastTimestamp === null) {
      lastTimestamp = now;
    }

    const dt = Math.min(Math.max((now - lastTimestamp) / 1000, 0), MAX_DELTA_SECONDS);
    lastTimestamp = now;
    elapsed += dt;

    const halfW = width / 2;
    const halfH = height / 2;
    const globalBreeze = Math.sin(elapsed * 0.24) * 5;

    for (let i = 0; i < activeCount; i++) {
      const p = petals[i];

      p.y -= p.fallSpeed * dt;
      p.x += (p.windSpeed + globalBreeze + Math.sin(elapsed * p.swayFreq + p.phase) * p.swayAmp) * dt;
      p.rotX += p.rotSpeedX * dt;
      p.rotY += p.rotSpeedY * dt;
      p.rotZ += p.rotSpeedZ * dt;

      if (p.y < -halfH - EDGE_MARGIN || p.x > halfW + EDGE_MARGIN || p.x < -halfW - EDGE_MARGIN * 1.5) {
        const recycled = createPetalState(width, height, false);
        p.x = recycled.x;
        p.y = recycled.y;
        p.z = recycled.z;
        p.size = recycled.size;
        p.fallSpeed = recycled.fallSpeed;
        p.windSpeed = recycled.windSpeed;
        p.swayAmp = recycled.swayAmp;
        p.swayFreq = recycled.swayFreq;
        p.phase = recycled.phase;
        p.rotX = recycled.rotX;
        p.rotY = recycled.rotY;
        p.rotZ = recycled.rotZ;
        p.rotSpeedX = recycled.rotSpeedX;
        p.rotSpeedY = recycled.rotSpeedY;
        p.rotSpeedZ = recycled.rotSpeedZ;
      }
    }

    syncMatricesAndRender();
    rafId = requestAnimationFrame(tick);
  };

  const startLoop = () => {
    if (disposed || contextLost || reducedMotion || document.hidden || rafId !== null) {
      return;
    }
    lastTimestamp = null;
    rafId = requestAnimationFrame(tick);
  };

  const handleVisibilityChange = () => {
    if (document.hidden) {
      stopLoop();
    } else {
      startLoop();
    }
  };

  const handleReducedMotionChange = (event: MediaQueryListEvent) => {
    reducedMotion = event.matches;
    if (reducedMotion) {
      stopLoop();
      syncMatricesAndRender();
    } else {
      startLoop();
    }
  };

  const handleContextLost = (event: Event) => {
    event.preventDefault();
    contextLost = true;
    stopLoop();
  };

  const handleContextRestored = () => {
    contextLost = false;
    syncMatricesAndRender();
    startLoop();
  };

  const resizeObserver = new ResizeObserver((entries) => {
    if (disposed) return;
    const entry = entries[0];
    if (!entry) return;
    const { width: nextW, height: nextH } = entry.contentRect;
    if (nextW > 0 && nextH > 0) {
      applySize(nextW, nextH);
    }
  });
  resizeObserver.observe(container);

  document.addEventListener("visibilitychange", handleVisibilityChange);
  reducedMotionQuery.addEventListener("change", handleReducedMotionChange);
  canvas.addEventListener("webglcontextlost", handleContextLost);
  canvas.addEventListener("webglcontextrestored", handleContextRestored);

  applySize(width, height);
  if (!reducedMotion && !document.hidden) {
    startLoop();
  }

  return {
    dispose() {
      if (disposed) return;
      disposed = true;

      stopLoop();
      resizeObserver.disconnect();
      document.removeEventListener("visibilitychange", handleVisibilityChange);
      reducedMotionQuery.removeEventListener("change", handleReducedMotionChange);
      canvas.removeEventListener("webglcontextlost", handleContextLost);
      canvas.removeEventListener("webglcontextrestored", handleContextRestored);

      scene.remove(mesh);
      mesh.dispose();
      geometry.dispose();
      texture.dispose();
      material.dispose();
      renderer.dispose();

      if (canvas.parentNode) {
        canvas.parentNode.removeChild(canvas);
      }
    },
  };
}
