/*
 * SpaceAnim SDK v1.0 — Modular 2D/2.5D Animation Engine for Space Engine Studio
 * Deterministic PRNG, articulated skeletal CharacterRig with 8-phoneme lip-sync,
 * whole-body emotion/action acting, 2.5D parallax StageMap + weather, safe-zone subtitles,
 * and window.__ANIM_DEBUG__ bridge for Qt6 WebView2 & headless QA/MP4 capture.
 */
(function (global) {
  'use strict';

  function clamp(v, lo, hi) {
    return v < lo ? lo : (v > hi ? hi : v);
  }
  function lerp(a, b, t) {
    return a + (b - a) * t;
  }
  function smoothstep(edge0, edge1, x) {
    const t = clamp((x - edge0) / Math.max(edge1 - edge0, 1e-6), 0, 1);
    return t * t * (3 - 2 * t);
  }
  function easeOutBack(x) {
    const c1 = 1.70158;
    const c3 = c1 + 1;
    const t = clamp(x, 0, 1);
    return 1 + c3 * Math.pow(t - 1, 3) + c1 * Math.pow(t - 1, 2);
  }
  function isFiniteNum(v) {
    return typeof v === 'number' && Number.isFinite(v);
  }

  // Deterministic Mulberry32 PRNG (strictly no Math.random() in animation scenes)
  class DeterministicRNG {
    constructor(seed) {
      this._state = (seed >>> 0) || 0x9E3779B9;
    }
    next() {
      let t = (this._state += 0x6D2B79F5);
      t = Math.imul(t ^ (t >>> 15), t | 1);
      t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    }
    range(min, max) {
      return min + (max - min) * this.next();
    }
    static hash01(n) {
      let x = Math.imul((n | 0) ^ 0x45d9f3b, 0x45d9f3b);
      x = Math.imul(x ^ (x >>> 16), 0x45d9f3b);
      return ((x ^ (x >>> 16)) >>> 0) / 4294967296;
    }
  }

  function shadeHex(hex, factor) {
    const clean = (hex || '#888888').replace('#', '');
    if (clean.length !== 6) return hex || '#888888';
    const r = clamp(Math.round(parseInt(clean.slice(0, 2), 16) * factor), 0, 255);
    const g = clamp(Math.round(parseInt(clean.slice(2, 4), 16) * factor), 0, 255);
    const b = clamp(Math.round(parseInt(clean.slice(4, 6), 16) * factor), 0, 255);
    return `rgb(${r},${g},${b})`;
  }

  // Exact 2D affine matrix matching HTML5 Canvas transforms (for world muzzle, eject & bone telemetry)
  const Mat2D = {
    identity() { return [1, 0, 0, 1, 0, 0]; },
    translate(m, tx, ty) {
      return [m[0], m[1], m[2], m[3], m[0] * tx + m[2] * ty + m[4], m[1] * tx + m[3] * ty + m[5]];
    },
    scale(m, sx, sy) {
      return [m[0] * sx, m[1] * sx, m[2] * sy, m[3] * sy, m[4], m[5]];
    },
    rotate(m, rad) {
      const c = Math.cos(rad), s = Math.sin(rad);
      return [
        m[0] * c + m[2] * s,
        m[1] * c + m[3] * s,
        -m[0] * s + m[2] * c,
        -m[1] * s + m[3] * c,
        m[4],
        m[5]
      ];
    },
    apply(m, x, y) {
      return { x: m[0] * x + m[2] * y + m[4], y: m[1] * x + m[3] * y + m[5] };
    },
    angle(m) {
      return Math.atan2(m[1], m[0]);
    },
    invert(m) {
      const det = m[0] * m[3] - m[1] * m[2];
      if (Math.abs(det) < 1e-8) return [1, 0, 0, 1, 0, 0];
      const inv = 1 / det;
      return [
        m[3] * inv, -m[1] * inv,
        -m[2] * inv, m[0] * inv,
        (m[2] * m[5] - m[3] * m[4]) * inv,
        (m[1] * m[4] - m[0] * m[5]) * inv
      ];
    }
  };

  // Exact Liang-Barsky line segment vs AABB intersection (used by anatomy anti-clipping & QA linter)
  function segIntersectsRect(ax, ay, bx, by, rx, ry, rw, rh) {
    const dx = bx - ax, dy = by - ay;
    let t0 = 0, t1 = 1;
    const checks = [
      [-dx, ax - rx],
      [dx, rx + rw - ax],
      [-dy, ay - ry],
      [dy, ry + rh - ay]
    ];
    for (let i = 0; i < 4; i++) {
      const p = checks[i][0], q = checks[i][1];
      if (Math.abs(p) < 1e-9) {
        if (q < 0) return false;
      } else {
        const r = q / p;
        if (p < 0) {
          if (r > t1) return false;
          if (r > t0) t0 = r;
        } else {
          if (r < t0) return false;
          if (r < t1) t1 = r;
        }
      }
    }
    return t0 <= t1;
  }

  // Analytical 2-Bone IK Solver with Strict Biomechanical Joint Constraints (NO hyperextension, NO reversed joints)
  // In rig-local coords (+X forward, +Y down):
  //   bendSign = +1 -> elbow bends down/back (cross <= 0, anatomically true human elbow)
  //   bendSign = -1 -> knee bends forward toward +X (cross >= 0, anatomically true human knee)
  function solveTwoBoneIK(p0, target, L1, L2, bendSign) {
    const dx = target.x - p0.x;
    const dy = target.y - p0.y;
    const rawDist = Math.hypot(dx, dy);
    const minR = Math.abs(L1 - L2) + 5.5;
    const maxR = (L1 + L2) * 0.9965; // crisp straight standing stance with zero hyperextension
    const dist = clamp(rawDist, minR, maxR);
    const baseAng = rawDist > 1e-5 ? Math.atan2(dy, dx) : Math.PI * 0.5;
    const cosA = clamp((L1 * L1 + dist * dist - L2 * L2) / (2 * L1 * dist), -1, 1);
    const angA = Math.acos(cosA);
    const sgn = bendSign >= 0 ? 1 : -1;
    const shAng = baseAng + sgn * angA;
    const elbow = {
      x: p0.x + Math.cos(shAng) * L1,
      y: p0.y + Math.sin(shAng) * L1
    };
    const end = {
      x: p0.x + Math.cos(baseAng) * dist,
      y: p0.y + Math.sin(baseAng) * dist
    };
    const cross = (elbow.x - p0.x) * (end.y - elbow.y) - (elbow.y - p0.y) * (end.x - elbow.x);
    return {
      p0: { x: p0.x, y: p0.y },
      elbow,
      end,
      upperAngle: shAng,
      lowerAngle: Math.atan2(end.y - elbow.y, end.x - elbow.x),
      cross,
      clamped: rawDist > maxR || rawDist < minR
    };
  }

  // 2-Pass Rigid Tapered Limb Renderer (STRICT straight bone segments — ZERO rubbery Bezier curves, ZERO internal black seams!)
  function drawOrganicLimb(ctx, p0, p1, p2, style) {
    const st = style || {};
    const color = st.color || '#344138';
    const darkFactor = isFiniteNum(st.darkFactor) ? st.darkFactor : 0.72;
    const r0 = isFiniteNum(st.r0) ? st.r0 : 9.2;
    const r1 = isFiniteNum(st.r1) ? st.r1 : 7.0;
    const r2 = isFiniteNum(st.r2) ? st.r2 : 5.2;
    const strokeCol = st.strokeColor || 'rgba(10, 12, 16, 0.72)';
    const lineW = isFiniteNum(st.lineWidth) ? st.lineWidth : 1.60;

    const v1x = p1.x - p0.x, v1y = p1.y - p0.y;
    const L1 = Math.max(1e-4, Math.hypot(v1x, v1y));
    const u1x = v1x / L1, u1y = v1y / L1;
    const n1x = -u1y, n1y = u1x;

    const v2x = p2.x - p1.x, v2y = p2.y - p1.y;
    const L2 = Math.max(1e-4, Math.hypot(v2x, v2y));
    const u2x = v2x / L2, u2y = v2y / L2;
    const n2x = -u2y, n2y = u2x;

    const traceUpper = () => {
      // Strictly STRAIGHT rigid tapered upper bone (shoulder->elbow or hip->knee) with rounded socket cap at p0
      const ang0 = Math.atan2(n1y, n1x);
      ctx.beginPath();
      ctx.arc(p0.x, p0.y, r0, ang0, ang0 + Math.PI, false);
      ctx.lineTo(p1.x - n1x * r1, p1.y - n1y * r1);
      ctx.lineTo(p1.x + n1x * r1, p1.y + n1y * r1);
      ctx.closePath();
    };

    const traceLower = () => {
      // Strictly STRAIGHT rigid tapered lower bone (elbow->wrist or knee->ankle) with crisp straight cuff at p2
      ctx.beginPath();
      ctx.moveTo(p1.x + n2x * r1, p1.y + n2y * r1);
      ctx.lineTo(p2.x + n2x * r2, p2.y + n2y * r2);
      ctx.lineTo(p2.x - n2x * r2, p2.y - n2y * r2);
      ctx.lineTo(p1.x - n2x * r1, p1.y - n2y * r1);
      ctx.closePath();
    };

    const traceJointCap = () => {
      ctx.beginPath();
      ctx.arc(p1.x, p1.y, r1, 0, Math.PI * 2);
    };

    ctx.save();

    // ---------- PASS 1: Unified Exterior Silhouette Outline (ZERO internal overlap lines!) ----------
    ctx.strokeStyle = strokeCol;
    ctx.lineWidth = lineW * 2.0;
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    traceUpper(); ctx.stroke();
    traceJointCap(); ctx.stroke();
    traceLower(); ctx.stroke();

    // ---------- PASS 2: Seamless Interior Fills, Longitudinal Shading, Cuff & Acute-Bend Crease ----------
    const makeSegGrad = (ax, ay, bx, by, nx, ny, rad) => {
      const mx = (ax + bx) * 0.5, my = (ay + by) * 0.5;
      // Keep top/front edge subtly lit and lower/back edge deeper across any bone angle
      const flip = (ny < 0 || (Math.abs(ny) < 0.2 && nx < 0)) ? 1 : -1;
      const gx = nx * flip * rad * 1.05;
      const gy = ny * flip * rad * 1.05;
      const g = ctx.createLinearGradient(mx - gx, my - gy, mx + gx, my + gy);
      g.addColorStop(0.0, shadeHex(color, 1.12));
      g.addColorStop(0.54, color);
      g.addColorStop(1.0, shadeHex(color, darkFactor));
      return g;
    };

    traceUpper();
    ctx.fillStyle = makeSegGrad(p0.x, p0.y, p1.x, p1.y, n1x, n1y, r0);
    ctx.fill();

    let jNx = n1x + n2x, jNy = n1y + n2y;
    const jLen = Math.hypot(jNx, jNy);
    if (jLen < 0.05) { jNx = n1x; jNy = n1y; } else { jNx /= jLen; jNy /= jLen; }
    traceJointCap();
    ctx.fillStyle = makeSegGrad(p1.x, p1.y, p1.x, p1.y, jNx, jNy, r1);
    ctx.fill();

    traceLower();
    ctx.fillStyle = makeSegGrad(p1.x, p1.y, p2.x, p2.y, n2x, n2y, r1);
    ctx.fill();

    // Tailored sleeve / trouser cuff band clipped cleanly to the straight lower segment
    ctx.save();
    traceLower();
    ctx.clip();
    const cuffDepth = st.isLeg ? 7.5 : 5.8;
    ctx.fillStyle = st.cuffColor || shadeHex(color, 0.72);
    ctx.beginPath();
    ctx.moveTo(p2.x + n2x * (r2 + 2), p2.y + n2y * (r2 + 2));
    ctx.lineTo(p2.x - n2x * (r2 + 2), p2.y - n2y * (r2 + 2));
    ctx.lineTo(p2.x - u2x * cuffDepth - n2x * (r2 + 2), p2.y - u2y * cuffDepth - n2y * (r2 + 2));
    ctx.lineTo(p2.x - u2x * cuffDepth + n2x * (r2 + 2), p2.y - u2y * cuffDepth + n2y * (r2 + 2));
    ctx.closePath();
    ctx.fill();
    ctx.restore();

    // Subtle deltoid shoulder cap highlight for near arm
    if (st.deltoidCap) {
      ctx.strokeStyle = 'rgba(255, 255, 255, 0.10)';
      ctx.lineWidth = 1.4;
      const backAng = Math.atan2(-u1y, -u1x);
      ctx.beginPath();
      ctx.arc(p0.x, p0.y, r0 - 1.6, backAng - 0.85, backAng + 0.85);
      ctx.stroke();
    }

    // Crisp single inner-crook fabric fold + flat tactical outer knee/elbow facet ONLY when interior angle < 145 deg (bendRad > 35 deg)
    const bendRad = Math.acos(clamp(u1x * u2x + u1y * u2y, -1, 1));
    if (bendRad > 0.61) {
      let inX = -u1x + u2x, inY = -u1y + u2y;
      const inLen = Math.hypot(inX, inY);
      if (inLen > 0.05) {
        inX /= inLen; inY /= inLen;
        const outX = -inX, outY = -inY;
        const creaseAlpha = clamp((bendRad - 0.61) * 0.45, 0.16, 0.42);
        // Inner-crook single fabric fold
        ctx.strokeStyle = `rgba(10, 12, 16, ${creaseAlpha.toFixed(2)})`;
        ctx.lineWidth = 1.3;
        ctx.lineCap = 'round';
        ctx.beginPath();
        ctx.moveTo(p1.x + inX * (r1 * 0.92), p1.y + inY * (r1 * 0.92));
        ctx.lineTo(p1.x + inX * (r1 * 0.16), p1.y + inY * (r1 * 0.16));
        ctx.stroke();
        // Subtle flat outer elbow/kneepad bevel edge (clean tonal accent without bright dot)
        const tanX = -outY, tanY = outX;
        const facetW = r1 * (st.isLeg ? 0.50 : 0.38);
        const facetD = r1 * 0.84;
        ctx.strokeStyle = st.isLeg ? 'rgba(215, 224, 218, 0.09)' : 'rgba(215, 224, 218, 0.07)';
        ctx.lineWidth = st.isLeg ? 1.5 : 1.2;
        ctx.beginPath();
        ctx.moveTo(p1.x + outX * facetD - tanX * facetW, p1.y + outY * facetD - tanY * facetW);
        ctx.lineTo(p1.x + outX * facetD + tanX * facetW, p1.y + outY * facetD + tanY * facetW);
        ctx.stroke();
      }
    }

    ctx.restore();

    return {
      upperAngle: Math.atan2(v1y, v1x) - Math.PI * 0.5,
      lowerAngle: Math.atan2(v2y, v2x) - Math.PI * 0.5,
      L1, L2
    };
  }

  // Stylized Multi-Pose Vector Hand Renderer (Kurzgesagt / Spine quality — ZERO empty circle hands!)
  // Poses: 'relaxed' | 'open' | 'point' | 'fist' | 'grip' | 'salute'
  const HAND_POSES = ['relaxed', 'open', 'point', 'fist', 'grip', 'salute'];
  const POSTURE_LIST = [
    'relaxed', 'attention', 'talk_active', 'hands_on_hips',
    'cross_arms', 'salute', 'lean_table', 'crouch_aim',
    'surrender', 'parachute_hang', 'parachute_fall'
  ];
  const PROP_TYPES = ['none', 'radio', 'folder', 'clipboard', 'flashlight', 'axe', 'tool', 'microphone'];
  const SCENE_MOODS = ['combat', 'tense', 'calm', 'victory'];
  let _activeSceneMood = 'calm';

  // Physical World Scale Table (reference standing soldier = 1.0 == 268 local px at scale 1.0)
  // Guarantees tanks, trucks, and houses NEVER appear smaller than soldiers at matching depth!
  const WORLD_SCALE = {
    soldierHeight: 1.0,
    tankHeight:    1.55,
    tankLength:    3.80,
    truckHeight:   1.90,
    houseHeight:   2.60,
    refSoldierPx:  268
  };

  function drawHand(ctx, wrist, angle, handPose, style) {
    const st = style || {};
    const pose = HAND_POSES.indexOf(handPose) !== -1 ? handPose : 'relaxed';
    const skin = st.skin || '#D9AE90';
    const dark = shadeHex(skin, 0.78);
    const outline = 'rgba(34, 20, 14, 0.62)';
    const pass = st.pass || 'both'; // 'back' | 'front' | 'both' for grip wrap around props!

    ctx.save();
    ctx.translate(wrist.x, wrist.y);
    ctx.rotate(angle);
    if (st.flipThumb) ctx.scale(1, -1);

    const skinGrad = ctx.createLinearGradient(0, -7, 16, 8);
    skinGrad.addColorStop(0, shadeHex(skin, 1.07));
    skinGrad.addColorStop(0.6, skin);
    skinGrad.addColorStop(1, dark);

    ctx.fillStyle = skinGrad;
    ctx.strokeStyle = outline;
    ctx.lineWidth = 1.25;
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';

    if (pose === 'relaxed') {
      // Natural tapered palm + softly curved fingers + inner thumb
      ctx.beginPath();
      ctx.moveTo(-1, -4.6);
      ctx.quadraticCurveTo(5, -5.8, 10.5, -4.4);
      ctx.quadraticCurveTo(15.5, -3.2, 16.5, 0.5);
      ctx.quadraticCurveTo(15.2, 4.8, 10.0, 5.4);
      ctx.quadraticCurveTo(4.0, 5.8, -1, 4.2);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      // Subtle resting thumb on top edge (-Y)
      ctx.beginPath();
      ctx.moveTo(2.5, -4.6);
      ctx.quadraticCurveTo(7.5, -7.8, 11.2, -5.0);
      ctx.quadraticCurveTo(9.2, -2.5, 5.5, -3.0);
      ctx.fill();
      ctx.stroke();
      // Delicate finger separation ticks
      ctx.strokeStyle = 'rgba(42, 24, 16, 0.34)';
      ctx.lineWidth = 0.9;
      ctx.beginPath();
      ctx.moveTo(10.5, -1.2); ctx.lineTo(15.2, -0.5);
      ctx.moveTo(10.2, 1.8);  ctx.lineTo(14.4, 2.2);
      ctx.stroke();
    } else if (pose === 'open') {
      // Expressive open hand for conversation: splayed thumb + fanned fingers
      // Back thumb
      ctx.beginPath();
      ctx.moveTo(2.0, -4.2);
      ctx.quadraticCurveTo(7.0, -10.5, 11.5, -9.2);
      ctx.quadraticCurveTo(13.0, -7.8, 9.5, -4.4);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      // Palm + fanned fingers silhouette
      ctx.beginPath();
      ctx.moveTo(-1, -4.5);
      ctx.lineTo(9.5, -5.2);
      ctx.quadraticCurveTo(18.5, -6.2, 19.2, -3.5);
      ctx.quadraticCurveTo(19.6, -1.8, 13.5, -1.5);
      ctx.quadraticCurveTo(20.5, -1.0, 20.4, 1.2);
      ctx.quadraticCurveTo(20.0, 3.0, 13.0, 2.6);
      ctx.quadraticCurveTo(18.2, 3.4, 17.6, 5.2);
      ctx.quadraticCurveTo(16.6, 6.8, 9.0, 5.6);
      ctx.quadraticCurveTo(3.5, 5.8, -1, 4.3);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
    } else if (pose === 'point') {
      // Curled lower fingers + crisp extended index finger pointing accurately along +X!
      ctx.beginPath();
      ctx.moveTo(-1, -4.4);
      ctx.lineTo(9.0, -4.8);
      // Extended index finger
      ctx.lineTo(21.5, -4.0);
      ctx.quadraticCurveTo(23.6, -3.0, 21.5, -1.4);
      ctx.lineTo(12.2, -0.8);
      // Curled middle/ring/pinky cluster
      ctx.quadraticCurveTo(14.2, 1.5, 12.6, 3.8);
      ctx.quadraticCurveTo(11.4, 6.2, 6.2, 5.8);
      ctx.quadraticCurveTo(2.0, 5.5, -1, 4.2);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      // Thumb tucked cleanly along upper knuckle
      ctx.beginPath();
      ctx.moveTo(2.5, -4.5);
      ctx.quadraticCurveTo(8.0, -7.8, 11.8, -4.8);
      ctx.quadraticCurveTo(9.2, -2.2, 5.5, -2.5);
      ctx.fill();
      ctx.stroke();
      // Fold lines on curled lower fingers
      ctx.strokeStyle = 'rgba(42, 24, 16, 0.36)';
      ctx.lineWidth = 0.9;
      ctx.beginPath();
      ctx.moveTo(8.5, 1.6); ctx.lineTo(12.4, 1.6);
      ctx.moveTo(8.0, 3.7); ctx.lineTo(11.5, 3.7);
      ctx.stroke();
    } else if (pose === 'fist') {
      // Compact clenched fist with thumb wrapped across front
      ctx.beginPath();
      ctx.roundRect(-1, -5.4, 14.5, 11.4, 4.2);
      ctx.fill();
      ctx.stroke();
      // Knuckle lines
      ctx.strokeStyle = 'rgba(42, 24, 16, 0.38)';
      ctx.lineWidth = 0.95;
      ctx.beginPath();
      ctx.moveTo(8.2, -2.0); ctx.lineTo(12.8, -2.0);
      ctx.moveTo(8.2, 1.0);  ctx.lineTo(12.8, 1.0);
      ctx.moveTo(8.2, 3.6);  ctx.lineTo(12.2, 3.6);
      ctx.stroke();
      // Thumb locked over knuckles
      ctx.fillStyle = shadeHex(skin, 1.05);
      ctx.strokeStyle = outline;
      ctx.lineWidth = 1.15;
      ctx.beginPath();
      ctx.roundRect(2.5, -6.2, 8.8, 4.2, 2.0);
      ctx.fill();
      ctx.stroke();
    } else if (pose === 'grip') {
      // Two-pass grip: 'back' palm behind held prop, 'front' fingers & thumb wrapped OVER handle!
      if (pass === 'back' || pass === 'both') {
        ctx.beginPath();
        ctx.roundRect(-1.5, -5.6, 12.5, 11.2, 4.0);
        ctx.fill();
        ctx.stroke();
      }
      if (pass === 'front' || pass === 'both') {
        // Wrapped opposing thumb + 3 curled fingers over handle
        ctx.fillStyle = shadeHex(skin, 1.04);
        ctx.beginPath();
        ctx.roundRect(4.5, -6.4, 7.6, 3.8, 1.8);
        ctx.fill();
        ctx.stroke();
        ctx.beginPath();
        ctx.roundRect(6.2, -1.6, 8.2, 7.4, 3.2);
        ctx.fill();
        ctx.stroke();
        ctx.strokeStyle = 'rgba(42, 24, 16, 0.40)';
        ctx.lineWidth = 0.9;
        ctx.beginPath();
        ctx.moveTo(7.4, 1.0); ctx.lineTo(13.6, 1.0);
        ctx.moveTo(7.4, 3.5); ctx.lineTo(13.2, 3.5);
        ctx.stroke();
      }
    } else if (pose === 'salute') {
      // Crisp straight military knife-edge salute hand
      ctx.beginPath();
      ctx.moveTo(-1, -4.0);
      ctx.lineTo(18.5, -3.5);
      ctx.quadraticCurveTo(21.2, -2.0, 20.5, 1.2);
      ctx.quadraticCurveTo(19.5, 3.8, 15.0, 4.2);
      ctx.lineTo(-1, 3.8);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      // Subtle tucked thumb ridge
      ctx.strokeStyle = 'rgba(42, 24, 16, 0.35)';
      ctx.lineWidth = 1.0;
      ctx.beginPath();
      ctx.moveTo(4.0, -0.5); ctx.lineTo(16.5, -0.5);
      ctx.stroke();
    }

    ctx.restore();
  }

  // Strict typed bone anchors for CharacterRig attachments & customLayers
  const STRICT_BONE_ANCHORS = [
    'head', 'torso', 'left_arm', 'right_arm', 'left_leg', 'right_leg', 'left_calf', 'right_calf'
  ];

  // Weapon definitions tuned for CharacterRig v2 3/4 shoulder sockets
  // (nearShoulder ~ -20.5, farShoulder ~ +18.5; stock in near/forward pocket, near hand on grip, far hand on handguard!)
  const WEAPON_MODELS = {
    ak74: {
      type: 'ak74',
      name: 'AK-74',
      stockAnchor:     { x: -32, y: 2 },
      gripAnchor:      { x: -4,  y: 13 },
      handguardAnchor: { x: 26,  y: 6 },
      ejectAnchor:     { x: 9,   y: -5 },
      muzzleAnchor:    { x: 76,  y: -3 },
      furnitureColor:  '#5E3C25',
      receiverColor:   '#24272B',
      barrelColor:     '#1B1D20',
      magColor:        '#382C26'
    },
    rifle: {
      type: 'ak74',
      name: 'AK-74',
      stockAnchor:     { x: -32, y: 2 },
      gripAnchor:      { x: -4,  y: 13 },
      handguardAnchor: { x: 26,  y: 6 },
      ejectAnchor:     { x: 9,   y: -5 },
      muzzleAnchor:    { x: 76,  y: -3 },
      furnitureColor:  '#5E3C25',
      receiverColor:   '#24272B',
      barrelColor:     '#1B1D20',
      magColor:        '#382C26'
    },
    m4: {
      type: 'm4',
      name: 'M4 Carbine',
      stockAnchor:     { x: -30, y: 2 },
      gripAnchor:      { x: -4,  y: 13 },
      handguardAnchor: { x: 24,  y: 6 },
      ejectAnchor:     { x: 8,   y: -5 },
      muzzleAnchor:    { x: 70,  y: -3 },
      furnitureColor:  '#2A2E33',
      receiverColor:   '#202328',
      barrelColor:     '#16181B',
      magColor:        '#26292E'
    },
    pistol: {
      type: 'pistol',
      name: 'Service Pistol',
      stockAnchor:     { x: -46, y: 0 },
      gripAnchor:      { x: 0,   y: 8 },
      handguardAnchor: { x: -2,  y: 11 },
      ejectAnchor:     { x: 4,   y: -5 },
      muzzleAnchor:    { x: 24,  y: -3 },
      furnitureColor:  '#1E2024',
      receiverColor:   '#2B2F36',
      barrelColor:     '#181A1E',
      magColor:        '#1B1D20'
    }
  };

  // ==================== 2.5D Camera & Auto-Directing DirectorCamera ====================
  class Camera25D {
    constructor(width, height) {
      this.width = width || 1920;
      this.height = height || 1080;
      this.reset();
    }
    reset() {
      this.x = this.width * 0.5;
      this.y = this.height * 0.5;
      this.zoom = 1.0;
      this.roll = 0.0;
      this.shakeX = 0.0;
      this.shakeY = 0.0;
      this.punchZoom = 0.0;
      this.punchRoll = 0.0;
      this._activeShotType = 'wide';
      this._shotTimeline = null;
    }
    resetPunch() {
      this.shakeX = 0.0;
      this.shakeY = 0.0;
      this.punchZoom = 0.0;
      this.punchRoll = 0.0;
    }
    setShot(opts) {
      if (!opts) return;
      if (isFiniteNum(opts.x)) this.x = opts.x;
      if (isFiniteNum(opts.y)) this.y = opts.y;
      if (isFiniteNum(opts.zoom)) this.zoom = clamp(opts.zoom, 0.5, 3.2);
      if (isFiniteNum(opts.roll)) this.roll = opts.roll;
      if (opts.shotType) this._activeShotType = opts.shotType;
    }
    lerpShot(a, b, alpha) {
      const k = smoothstep(0, 1, alpha);
      this.setShot({
        x: lerp(a.x, b.x, k),
        y: lerp(a.y, b.y, k),
        zoom: lerp(a.zoom || 1.0, b.zoom || 1.0, k),
        roll: lerp(a.roll || 0.0, b.roll || 0.0, k),
        shotType: k < 0.5 ? (a.shotType || this._activeShotType) : (b.shotType || this._activeShotType)
      });
    }
    // Controlled damped camera punch (short impact on dialogue/hits, deeper shockwave on explosions)
    punch(strength, elapsedSec, dirX, opts) {
      const o = opts || {};
      const isExplosion = !!o.explosion || (strength > 10);
      const maxDur = isExplosion ? 0.42 : 0.26;
      if (elapsedSec < 0 || elapsedSec > maxDur) return;
      const clampedStr = clamp(strength || 0, 0, isExplosion ? 24 : 10);
      const decayRate = isExplosion ? 10.5 : 16.5;
      const decay = Math.exp(-elapsedSec * decayRate);
      const env = Math.sin(clamp(elapsedSec / (isExplosion ? 0.032 : 0.045), 0, 1) * Math.PI * 0.5) * decay;
      const dir = dirX || 1;
      this.shakeX += Math.sin(elapsedSec * (isExplosion ? 28.0 : 22.0)) * clampedStr * (isExplosion ? 1.15 : 0.65) * env * dir;
      this.shakeY += Math.cos(elapsedSec * (isExplosion ? 24.0 : 18.0)) * clampedStr * (isExplosion ? 0.85 : 0.35) * env;
      this.punchZoom += Math.sin(clamp(elapsedSec / (isExplosion ? 0.24 : 0.16), 0, 1) * Math.PI) * (clampedStr * (isExplosion ? 0.0038 : 0.0022)) * decay;
      this.punchRoll += Math.sin(elapsedSec * (isExplosion ? 23.0 : 19.0)) * (clampedStr * (isExplosion ? 0.00075 : 0.00035)) * env * dir;
    }
    applyStageTransform(ctx, parallax) {
      const p = parallax === undefined ? 1.0 : parallax;
      const effZoom = 1.0 + ((this.zoom + this.punchZoom) - 1.0) * p;
      const dx = (this.x - this.width * 0.5) * p;
      const dy = (this.y - this.height * 0.5) * p;
      ctx.translate(this.width * 0.5 + this.shakeX * p, this.height * 0.5 + this.shakeY * p);
      const effRoll = (this.roll + (this.punchRoll || 0)) * p;
      if (Math.abs(effRoll) > 1e-5) ctx.rotate(effRoll);
      ctx.scale(effZoom, effZoom);
      ctx.translate(-this.width * 0.5 - dx, -this.height * 0.5 - dy);
    }
  }

  class DirectorCamera extends Camera25D {
    constructor(width, height) {
      super(width, height);
    }
    wide(opts) {
      const o = opts || {};
      const shot = {
        x: isFiniteNum(o.x) ? o.x : this.width * 0.5,
        y: isFiniteNum(o.y) ? o.y : this.height * 0.52,
        zoom: isFiniteNum(o.zoom) ? o.zoom : 1.02,
        roll: isFiniteNum(o.roll) ? o.roll : 0.0,
        shotType: 'wide'
      };
      if (o.apply !== false) this.setShot(shot);
      return shot;
    }
    // Chest-up cinematic close-up on speaking/key actor with rule-of-thirds lead room & subtitle headroom
    closeUp(actor, opts) {
      const o = opts || {};
      if (!actor) return this.wide(o);
      const sc = (actor.scale || 1.0) * ((actor.props && actor.props.heightScale) || 1.0);
      const facing = actor.facing === -1 ? -1 : 1;
      const sideOffset = isFiniteNum(o.sideOffset) ? o.sideOffset : (facing * 56);
      const yOffset = isFiniteNum(o.yOffset) ? o.yOffset : (-202 * sc);
      const shot = {
        x: clamp(actor.x + sideOffset, this.width * 0.16, this.width * 0.84),
        y: clamp(actor.y + yOffset, this.height * 0.18, this.height * 0.78),
        zoom: clamp(isFiniteNum(o.zoom) ? o.zoom : (1.92 / Math.max(0.75, Math.min(1.45, sc * 0.82))), 1.35, 2.65),
        roll: isFiniteNum(o.roll) ? o.roll : 0.0,
        shotType: 'closeUp'
      };
      if (o.apply !== false) this.setShot(shot);
      return shot;
    }
    // Balanced dialogue / confrontation two-shot framing both actors with clean margins
    twoShot(actorA, actorB, opts) {
      const o = opts || {};
      if (!actorA || !actorB) return actorA ? this.closeUp(actorA, o) : this.wide(o);
      const scA = (actorA.scale || 1.0) * ((actorA.props && actorA.props.heightScale) || 1.0);
      const scB = (actorB.scale || 1.0) * ((actorB.props && actorB.props.heightScale) || 1.0);
      const avgSc = (scA + scB) * 0.5;
      const midX = (actorA.x + actorB.x) * 0.5 + (isFiniteNum(o.xOffset) ? o.xOffset : 0);
      const midY = (actorA.y + actorB.y) * 0.5 + (isFiniteNum(o.yOffset) ? o.yOffset : (-176 * avgSc));
      const pad = isFiniteNum(o.padding) ? o.padding : 300;
      const spanX = Math.abs(actorA.x - actorB.x) + pad * 2;
      const autoZoom = this.width / Math.max(spanX, 640);
      const minZ = isFiniteNum(o.minZoom) ? o.minZoom : 1.04;
      const maxZ = isFiniteNum(o.maxZoom) ? o.maxZoom : 1.56;
      const shot = {
        x: clamp(midX, this.width * 0.18, this.width * 0.82),
        y: clamp(midY, this.height * 0.22, this.height * 0.78),
        zoom: clamp(isFiniteNum(o.zoom) ? o.zoom : autoZoom, minZ, maxZ),
        roll: isFiniteNum(o.roll) ? o.roll : 0.0,
        shotType: 'twoShot'
      };
      if (o.apply !== false) this.setShot(shot);
      return shot;
    }
    // Dynamic parabolic tracking shot for thrown grenades, FPV drones, or mortar shells
    trackProjectile(startPos, endPos, progress, opts) {
      const o = opts || {};
      const u = clamp(isFiniteNum(progress) ? progress : 0, 0, 1);
      const arcH = isFiniteNum(o.arcHeight) ? o.arcHeight : 145;
      const leadU = clamp(u + (isFiniteNum(o.lead) ? o.lead : 0.07), 0, 1);
      const evalArc = (s) => ({
        x: lerp(startPos.x, endPos.x, s),
        y: lerp(startPos.y, endPos.y, s) - Math.sin(s * Math.PI) * arcH
      });
      const proj = evalArc(u);
      const camPt = evalArc(leadU);
      const dirSign = (endPos.x >= startPos.x) ? 1 : -1;
      const roll = isFiniteNum(o.roll) ? o.roll : (dirSign * (0.014 * Math.sin(u * Math.PI)));
      const shot = {
        x: clamp(camPt.x, this.width * 0.14, this.width * 0.86),
        y: clamp(camPt.y + 32, this.height * 0.18, this.height * 0.80),
        zoom: clamp(isFiniteNum(o.zoom) ? o.zoom : (1.34 + 0.12 * Math.sin(u * Math.PI)), 1.05, 2.2),
        roll,
        shotType: 'trackProjectile',
        projectilePos: proj
      };
      if (o.apply !== false) this.setShot(shot);
      return shot;
    }
    setDirectorPlan(shots) {
      this._shotTimeline = Array.isArray(shots) ? shots.slice() : null;
      return this;
    }
    _evalPlanShot(seg, t) {
      if (!seg) return this.wide({ apply: false });
      const opts = Object.assign({}, seg, { apply: false });
      if (seg.type === 'closeUp') return this.closeUp(seg.actor, opts);
      if (seg.type === 'twoShot') return this.twoShot(seg.actor, seg.actorB, opts);
      if (seg.type === 'trackProjectile') {
        const dur = Math.max(0.05, (seg.end || (seg.start + 1)) - (seg.start || 0));
        const prog = clamp((t - (seg.start || 0)) / dur, 0, 1);
        return this.trackProjectile(seg.startPos, seg.endPos, prog, opts);
      }
      if (seg.type === 'wide') return this.wide(opts);
      return {
        x: isFiniteNum(seg.x) ? seg.x : this.width * 0.5,
        y: isFiniteNum(seg.y) ? seg.y : this.height * 0.52,
        zoom: isFiniteNum(seg.zoom) ? seg.zoom : 1.0,
        roll: isFiniteNum(seg.roll) ? seg.roll : 0.0,
        shotType: seg.type || 'custom'
      };
    }
    applyDirector(t) {
      if (!this._shotTimeline || this._shotTimeline.length === 0) return this;
      let idx = 0;
      for (let i = 0; i < this._shotTimeline.length; i++) {
        if (t >= (this._shotTimeline[i].start || 0)) idx = i;
      }
      const cur = this._shotTimeline[idx];
      const prev = idx > 0 ? this._shotTimeline[idx - 1] : null;
      const blendDur = isFiniteNum(cur.blendDur) ? Math.max(0, cur.blendDur) : 0.52;
      const curShot = this._evalPlanShot(cur, t);
      if (prev && blendDur > 0.005 && (t - (cur.start || 0)) < blendDur) {
        const prevShot = this._evalPlanShot(prev, cur.start || 0);
        const alpha = clamp((t - (cur.start || 0)) / blendDur, 0, 1);
        this.lerpShot(prevShot, curShot, alpha);
      } else {
        this.setShot(curShot);
      }
      return this;
    }
  }

  // ==================== Character Presets ====================
  const CHARACTER_PRESETS = {
    commander: {
      name: 'Commander',
      skin: '#D9AE90',
      hair: '#3A3531',
      hairStyle: 'short',
      headgear: 'ushanka',
      headgearColor: '#3C433C',
      headgearTrim: '#232624',
      coat: '#344138',
      pants: '#28302A',
      boots: '#191A1B',
      vest: '#262E28',
      hasVest: true,
      patchText: 'CMD',
      patchColor: '#B59648',
      stubble: true,
      browColor: '#2B2622',
      eyeColor: '#4A5F6D',
      handItem: 'radio',
      nvg: false,
      proportions: { shoulderW: 1.12, torsoH: 1.02, headScale: 1.0, heightScale: 1.05 }
    },
    recruit: {
      name: 'Recruit',
      skin: '#E3BFA5',
      hair: '#4A3B2C',
      hairStyle: 'cropped',
      headgear: 'helmet',
      headgearColor: '#3E483C',
      headgearTrim: '#262B25',
      coat: '#465445',
      pants: '#323B32',
      boots: '#1B1C1D',
      vest: '#2F382F',
      hasVest: true,
      patchText: '07',
      patchColor: '#7A8C78',
      stubble: false,
      browColor: '#3C3025',
      eyeColor: '#4E6B55',
      handItem: 'none',
      nvg: true,
      nvgGlow: '#52E082',
      proportions: { shoulderW: 0.96, torsoH: 0.98, headScale: 1.02, heightScale: 0.97 }
    },
    ranger: {
      name: 'Ranger',
      skin: '#CFA080',
      hair: '#221E1C',
      hairStyle: 'swept',
      headgear: 'beanie',
      headgearColor: '#272A2E',
      headgearTrim: '#1B1D20',
      coat: '#2C333B',
      pants: '#1F2429',
      boots: '#141517',
      vest: '#202429',
      hasVest: true,
      patchText: 'RGR',
      patchColor: '#9C5C48',
      stubble: true,
      browColor: '#1E1A18',
      eyeColor: '#5B6C78',
      handItem: 'axe',
      nvg: false,
      proportions: { shoulderW: 1.06, torsoH: 1.0, headScale: 0.98, heightScale: 1.03 }
    },
    engineer: {
      name: 'Engineer',
      skin: '#D6AA8A',
      hair: '#5A4332',
      hairStyle: 'messy',
      headgear: 'cap',
      headgearColor: '#30343A',
      headgearTrim: '#B8893D',
      coat: '#343A42',
      pants: '#24282E',
      boots: '#191B1E',
      vest: '#262B31',
      hasVest: true,
      patchText: 'ENG',
      patchColor: '#C4913B',
      stubble: false,
      browColor: '#4A3628',
      eyeColor: '#526A7E',
      handItem: 'flashlight',
      nvg: false,
      proportions: { shoulderW: 1.0, torsoH: 1.0, headScale: 1.0, heightScale: 1.0 }
    },
    host: {
      name: 'Host',
      skin: '#E0B89C',
      hair: '#1E1D20',
      hairStyle: 'swept',
      headgear: 'none',
      headgearColor: '#222226',
      headgearTrim: '#3A3A40',
      coat: '#1E2024',
      pants: '#16181C',
      boots: '#101114',
      vest: '#292C33',
      hasVest: false,
      patchText: '',
      patchColor: '#888888',
      stubble: false,
      browColor: '#1E1D20',
      eyeColor: '#4A5A6B',
      handItem: 'microphone',
      nvg: false,
      proportions: { shoulderW: 1.0, torsoH: 1.02, headScale: 1.0, heightScale: 1.02 }
    }
  };

  // ==================== CharacterRig v2 (Anatomical 3/4, Organic Limbs, 6-Pose Hands, Semantic Acting API) ====================
  class CharacterRig {
    constructor(config) {
      const cfg = Object.assign({}, CHARACTER_PRESETS.commander, config || {});
      this.id = cfg.id || 'actor';
      this.name = cfg.name || this.id;
      this.x = isFiniteNum(cfg.x) ? cfg.x : 960;
      this.y = isFiniteNum(cfg.y) ? cfg.y : 820;
      this.scale = isFiniteNum(cfg.scale) ? cfg.scale : 1.0;
      this.facing = cfg.facing === -1 ? -1 : 1;
      this.seed = cfg.seed || (this.id.split('').reduce((a, c) => a + c.charCodeAt(0) * 31, 17));
      this.style = cfg;
      this.props = Object.assign({ shoulderW: 1, torsoH: 1, headScale: 1, heightScale: 1 }, cfg.proportions || {});
      this.customLayers = Array.isArray(cfg.customLayers) ? cfg.customLayers : [];
      this.attachments = Array.isArray(cfg.attachments) ? cfg.attachments : [];

      // Bone lengths (v2 ~6.55-head athletic human proportions)
      this.L_THIGH = 61;
      this.L_SHIN = 59;
      this.L_UPPER_ARM = 46;
      this.L_FOREARM = 43;

      this.weapon = cfg.weapon ? this._normalizeWeapon(cfg.weapon) : null;
      this._fireSchedule = Array.isArray(cfg.fireTimes) ? cfg.fireTimes.slice() : [];
      this._dropWeaponSpec = cfg.dropWeaponSpec || null;
      this._weaponWorld = null;
      this._boneWorld = {};
      this._anatomy = {
        errors: [],
        shoulderAttachDriftPx: 0,
        handDetachDriftPx: 0,
        elbowBendValid: true,
        kneeBendValid: true,
        armCoversChestPatch: false
      };

      // Semantic Acting State
      this.sceneMood = cfg.sceneMood || null; // null => inherits studio/global sceneMood
      this.emotion = cfg.emotion || 'calm';
      this.emotionIntensity = isFiniteNum(cfg.emotionIntensity) ? cfg.emotionIntensity : 0.5;
      this.posture = cfg.posture || 'relaxed';
      this.action = 'idle';
      this.actionOpts = {};
      this.gaze = { x: 0.25, y: 0 };
      this.headYaw = 0.0;      // [-1..1] -> +-15 deg 2.5D face parallax
      this.lookPitch = 0.0;    // subtle head pitch from lookAt(worldPoint)
      this.torsoTwist = 0.0;   // subtle 3/4 shoulder shift toward look target
      this._lookTarget = null;
      this._pointTarget = null;
      this._pointOpts = { hand: 'far', intensity: 1.0 };
      this._heldProp = (cfg.handItem && cfg.handItem !== 'none')
        ? { id: cfg.handItem, mode: 'idle_side', hand: 'near' }
        : { id: 'none', mode: 'idle_side', hand: 'near' };

      this.lipSync = { open: 0, energy: 0, emphasis: 0, phoneme: 'idle' };
      this.pose = {};
      this._timeline = null;
      this._blendFromSpec = null;
      this._blendAlpha = 1.0;
    }

    _normalizeWeapon(weaponOrType, opts) {
      if (!weaponOrType) return null;
      const baseKey = typeof weaponOrType === 'string' ? weaponOrType : (weaponOrType.type || 'ak74');
      const base = WEAPON_MODELS[baseKey] || WEAPON_MODELS.ak74;
      const custom = typeof weaponOrType === 'object' ? weaponOrType : {};
      return Object.assign({}, base, custom, opts || {}, {
        stockAnchor: Object.assign({}, base.stockAnchor, custom.stockAnchor || {}),
        gripAnchor: Object.assign({}, base.gripAnchor, custom.gripAnchor || {}),
        handguardAnchor: Object.assign({}, base.handguardAnchor, custom.handguardAnchor || {}),
        ejectAnchor: Object.assign({}, base.ejectAnchor, custom.ejectAnchor || {}),
        muzzleAnchor: Object.assign({}, base.muzzleAnchor, custom.muzzleAnchor || {})
      });
    }

    // ==================== Semantic Acting API ====================
    setSceneMood(mood) {
      this.sceneMood = (mood && SCENE_MOODS.indexOf(mood) !== -1) ? mood : null;
      return this;
    }

    setEmotion(type, intensity) {
      this.emotion = type || 'calm';
      this.emotionIntensity = clamp(isFiniteNum(intensity) ? intensity : 0.7, 0, 1);
      return this;
    }

    setPosture(name, opts) {
      const p = name || 'relaxed';
      this.posture = p;
      this._pointTarget = null;
      if (p === 'crouch_aim') {
        this.action = 'kneel_aim';
      } else if (p === 'salute' || p === 'surrender' || p === 'parachute_hang' || p === 'parachute_fall') {
        this.action = p;
      } else if (p === 'talk_active') {
        this.action = 'talk_active';
      } else {
        this.action = p;
      }
      this.actionOpts = Object.assign({}, opts || {});
      return this;
    }

    playAction(action, opts) {
      this.action = action || 'idle';
      this.actionOpts = opts || {};
      if (POSTURE_LIST.indexOf(action) !== -1) {
        this.posture = action;
      } else if (action === 'idle') {
        this.posture = 'relaxed';
      } else if (action === 'talk_gesture') {
        this.posture = 'talk_active';
      } else if (action === 'kneel_aim') {
        this.posture = 'crouch_aim';
      }
      if (action !== 'point_at') {
        this._pointTarget = null;
      }
      return this;
    }

    // Semantic lookAt: accepts world point {x, y}, another CharacterRig, OR legacy normalized (dx, dy)
    lookAt(targetOrDx, dy) {
      if (targetOrDx && typeof targetOrDx === 'object') {
        this._lookTarget = targetOrDx;
        this._applyLookTargetWorld(targetOrDx);
        return this;
      }
      this._lookTarget = null;
      const gx = clamp(isFiniteNum(targetOrDx) ? targetOrDx : 0, -1, 1);
      const gy = clamp(isFiniteNum(dy) ? dy : 0, -1, 1);
      this.gaze.x = gx;
      this.gaze.y = gy;
      this.headYaw = clamp((gx - 0.35) * 0.65, -1, 1);
      this.lookPitch = clamp(gy * 0.22, -0.24, 0.24);
      this.torsoTwist = clamp(this.headYaw * 3.0, -3.0, 3.0);
      return this;
    }

    _resolveWorldPoint(target) {
      if (!target) return null;
      if (typeof target.getBoneWorldPos === 'function') {
        const hp = target.getBoneWorldPos('head');
        if (hp && isFiniteNum(hp.x) && isFiniteNum(hp.y)) return hp;
        return { x: target.x, y: target.y - 245 * (target.scale || 1) };
      }
      if (isFiniteNum(target.x) && isFiniteNum(target.y)) {
        return { x: target.x, y: target.y };
      }
      return null;
    }

    _applyLookTargetWorld(target) {
      const pt = this._resolveWorldPoint(target);
      if (!pt) return;
      const sc = this.scale * this.props.heightScale;
      const headWorldX = this.x + this.facing * 4 * sc;
      const headWorldY = this.y - 252 * sc;
      const dxLocal = (pt.x - headWorldX) * this.facing;
      const dyLocal = pt.y - headWorldY;
      const dist = Math.max(40, Math.hypot(dxLocal, dyLocal));
      const nx = clamp(dxLocal / dist, -1, 1);
      const ny = clamp(dyLocal / dist, -1, 1);
      this.gaze.x = clamp(nx * 0.95, -1, 1);
      this.gaze.y = clamp(ny * 0.95, -1, 1);
      // +-15 deg 2.5D head parallax + gentle shoulder turn
      this.headYaw = clamp((nx - 0.55) * 1.15, -1, 1);
      this.lookPitch = clamp(Math.atan2(dyLocal, Math.max(90, Math.abs(dxLocal))) * 0.42, -0.26, 0.30);
      this.torsoTwist = clamp(this.headYaw * 3.2, -3.2, 3.2);
    }

    // Semantic pointAt: IK-solves a crisp silhouette pointing gesture toward worldPoint with 'point' hand!
    pointAt(worldPoint, opts) {
      this._pointTarget = worldPoint || null;
      this._pointOpts = Object.assign({
        hand: 'far', // 'far' leaves chest patch 100% open; 'near' also auto-clears chest patch
        intensity: 1.0
      }, opts || {});
      if (this._pointTarget) {
        this._applyLookTargetWorld(this._pointTarget);
      }
      return this;
    }

    clearPointAt() {
      this._pointTarget = null;
      return this;
    }

    // Semantic holdProp: places prop in 'grip' hand with proper ergonomic elbow & 2-pass finger wrap!
    // mode: 'idle_side' | 'chest_talk' | 'near_ear' | 'present_forward'
    holdProp(propId, mode, opts) {
      const id = (!propId || propId === 'none') ? 'none' : String(propId);
      const m = mode || 'idle_side';
      const defaultHand = (m === 'present_forward') ? 'far' : 'near';
      this._heldProp = {
        id: id,
        mode: m,
        hand: (opts && opts.hand) ? opts.hand : defaultHand
      };
      this.style.handItem = id;
      return this;
    }

    equipWeapon(weaponOrType, opts) {
      this.weapon = this._normalizeWeapon(weaponOrType, opts);
      if (opts && Array.isArray(opts.fireTimes)) {
        this._fireSchedule = opts.fireTimes.slice();
      } else if (weaponOrType && typeof weaponOrType === 'object' && Array.isArray(weaponOrType.fireTimes)) {
        this._fireSchedule = weaponOrType.fireTimes.slice();
      }
      return this;
    }

    setFireSchedule(fireTimes) {
      this._fireSchedule = Array.isArray(fireTimes) ? fireTimes.filter(isFiniteNum).sort((a, b) => a - b) : [];
      return this;
    }

    dropWeapon(dropTime, opts) {
      this._dropWeaponSpec = Object.assign({
        time: isFiniteNum(dropTime) ? dropTime : 0,
        vx: 62,
        vy: -58,
        spin: 3.4,
        bounce: 0.28
      }, opts || {});
      return this;
    }

    fallToSit(startTime, duration, opts) {
      this.action = 'fall_to_sit';
      this.actionOpts = Object.assign({
        startTime: isFiniteNum(startTime) ? startTime : 0,
        duration: isFiniteNum(duration) ? duration : 0.45,
        injuredLeg: 'right'
      }, opts || {});
      return this;
    }

    kneelAid(targetRig, startTime, opts) {
      this.action = 'kneel_aid';
      this.actionOpts = Object.assign({
        target: targetRig || null,
        targetBone: 'right_calf',
        startTime: isFiniteNum(startTime) ? startTime : 0,
        duration: 0.42
      }, opts || {});
      return this;
    }

    fallBehindCover(startTime, duration, opts) {
      this.action = 'fall_behind_cover';
      this.actionOpts = Object.assign({
        startTime: isFiniteNum(startTime) ? startTime : 0,
        duration: isFiniteNum(duration) ? duration : 0.40,
        dir: -1,
        slideDist: 56,
        dropY: 118
      }, opts || {});
      return this;
    }

    getWeaponMuzzleWorldPos() {
      if (this._weaponWorld && this._weaponWorld.muzzle) {
        return Object.assign({}, this._weaponWorld.muzzle, { active: !!this._weaponWorld.active });
      }
      return { x: this.x + this.facing * 92 * this.scale, y: this.y - 185 * this.scale, angle: this.facing === 1 ? 0 : Math.PI, active: false };
    }

    getWeaponEjectWorldPos() {
      if (this._weaponWorld && this._weaponWorld.eject) {
        return Object.assign({}, this._weaponWorld.eject, { active: !!this._weaponWorld.active });
      }
      return { x: this.x + this.facing * 42 * this.scale, y: this.y - 190 * this.scale, angle: this.facing === 1 ? 0 : Math.PI, active: false };
    }

    getBoneWorldPos(boneName) {
      if (this._boneWorld && this._boneWorld[boneName]) {
        return Object.assign({}, this._boneWorld[boneName]);
      }
      return { x: this.x, y: this.y - 110 * this.scale, angle: 0 };
    }

    getAnatomyReport() {
      return Object.assign({}, this._anatomy);
    }

    // Declarative deterministic timeline supporting BOTH legacy actions and Semantic Acting API (posture, pointAt, holdProp, lookAt)!
    setTimeline(segments) {
      this._timeline = Array.isArray(segments) ? segments.slice().sort((a, b) => (a.start || 0) - (b.start || 0)) : null;
      return this;
    }

    _specFromSegment(seg, t) {
      const act = seg.posture || seg.action || 'relaxed';
      const intensity = typeof seg.intensity === 'function' ? seg.intensity(t) : (isFiniteNum(seg.intensity) ? seg.intensity : 0.7);
      const heldProp = seg.holdProp !== undefined
        ? (typeof seg.holdProp === 'object' && seg.holdProp !== null
            ? { id: seg.holdProp.id || 'none', mode: seg.holdProp.mode || 'idle_side', hand: seg.holdProp.hand || (seg.holdProp.mode === 'present_forward' ? 'far' : 'near') }
            : { id: seg.holdProp || 'none', mode: seg.propMode || 'idle_side', hand: seg.propHand || (seg.propMode === 'present_forward' ? 'far' : 'near') })
        : null;
      return {
        emotion: seg.emotion || 'calm',
        intensity: clamp(intensity, 0, 1),
        action: act,
        actionOpts: Object.assign({ startTime: seg.start || 0 }, seg.actionOpts || {}),
        pointAt: seg.pointAt || null,
        pointOpts: { hand: seg.pointHand || (seg.pointOpts && seg.pointOpts.hand) || 'far', intensity: (seg.pointOpts && isFiniteNum(seg.pointOpts.intensity)) ? seg.pointOpts.intensity : 1.0 },
        heldProp: heldProp
      };
    }

    applyTimeline(t) {
      if (!this._timeline || this._timeline.length === 0) {
        this._blendFromSpec = null;
        this._blendAlpha = 1.0;
        return this;
      }
      let idx = 0;
      for (let i = 0; i < this._timeline.length; i++) {
        if (t >= (this._timeline[i].start || 0)) idx = i;
        else break;
      }
      const cur = this._timeline[idx];
      const prev = idx > 0 ? this._timeline[idx - 1] : null;

      const curX = typeof cur.x === 'function' ? cur.x(t) : (isFiniteNum(cur.x) ? cur.x : this.x);
      const curY = typeof cur.y === 'function' ? cur.y(t) : (isFiniteNum(cur.y) ? cur.y : this.y);
      if (cur.facing === 1 || cur.facing === -1) this.facing = cur.facing;
      const blendDur = isFiniteNum(cur.blendDur) ? Math.max(0.05, cur.blendDur) : 0.36;

      const curSpec = this._specFromSegment(cur, t);
      this.emotion = curSpec.emotion;
      this.emotionIntensity = curSpec.intensity;
      this.action = curSpec.action;
      if (POSTURE_LIST.indexOf(curSpec.action) !== -1) this.posture = curSpec.action;
      this.actionOpts = curSpec.actionOpts;
      this._pointTarget = curSpec.pointAt;
      this._pointOpts = curSpec.pointOpts;
      if (curSpec.heldProp) {
        this._heldProp = curSpec.heldProp;
        this.style.handItem = curSpec.heldProp.id;
      }

      // Look target resolution (supports world point, CharacterRig, or [dx, dy] array)
      const applyLookFromSeg = (seg) => {
        if (seg.lookAt && !Array.isArray(seg.lookAt) && typeof seg.lookAt === 'object') {
          this.lookAt(seg.lookAt);
        } else if (Array.isArray(seg.lookAt)) {
          this.lookAt(seg.lookAt[0], seg.lookAt[1]);
        } else if (isFiniteNum(seg.lookX) || isFiniteNum(seg.lookY)) {
          this.lookAt(isFiniteNum(seg.lookX) ? seg.lookX : this.gaze.x, isFiniteNum(seg.lookY) ? seg.lookY : this.gaze.y);
        }
      };

      if (prev && (t - (cur.start || 0)) < blendDur) {
        const rawA = clamp((t - (cur.start || 0)) / blendDur, 0, 1);
        const alpha = smoothstep(0, 1, rawA);
        const prevX = typeof prev.x === 'function' ? prev.x(cur.start || 0) : (isFiniteNum(prev.x) ? prev.x : curX);
        const prevY = typeof prev.y === 'function' ? prev.y(cur.start || 0) : (isFiniteNum(prev.y) ? prev.y : curY);
        this.x = lerp(prevX, curX, alpha);
        this.y = lerp(prevY, curY, alpha);

        // Smoothly interpolate gaze & headYaw between prev and cur look targets
        applyLookFromSeg(prev);
        const pGx = this.gaze.x, pGy = this.gaze.y, pYaw = this.headYaw, pPitch = this.lookPitch, pTw = this.torsoTwist;
        applyLookFromSeg(cur);
        this.gaze.x = lerp(pGx, this.gaze.x, alpha);
        this.gaze.y = lerp(pGy, this.gaze.y, alpha);
        this.headYaw = lerp(pYaw, this.headYaw, alpha);
        this.lookPitch = lerp(pPitch, this.lookPitch, alpha);
        this.torsoTwist = lerp(pTw, this.torsoTwist, alpha);

        const selfEntryActions = ['pushups', 'fall_to_sit', 'kneel_aid', 'kneel_aim', 'crouch_aim', 'fall_behind_cover', 'parachute_hang', 'parachute_fall'];
        if (selfEntryActions.indexOf(this.action) !== -1 && prev.action !== this.action && prev.posture !== this.action) {
          this._blendFromSpec = null;
          this._blendAlpha = 1.0;
        } else {
          this._blendFromSpec = this._specFromSegment(prev, cur.start || 0);
          this._blendAlpha = alpha;
        }
      } else {
        this.x = curX;
        this.y = curY;
        applyLookFromSeg(cur);
        this._blendFromSpec = null;
        this._blendAlpha = 1.0;
      }
      return this;
    }

    addCustomLayer(bone, drawFn) {
      this.customLayers.push({ bodyPart: bone || 'root', bone: bone || 'root', draw: drawFn });
      return this;
    }

    addAttachment(attachmentOrPart, drawFn) {
      if (typeof attachmentOrPart === 'string') {
        this.attachments.push({ bodyPart: attachmentOrPart, bone: attachmentOrPart, draw: drawFn });
      } else if (attachmentOrPart && typeof attachmentOrPart === 'object') {
        const bp = attachmentOrPart.bodyPart || attachmentOrPart.bone || 'torso';
        this.attachments.push(Object.assign({ bodyPart: bp, bone: bp }, attachmentOrPart));
      }
      return this;
    }

    _drawBuiltInAttachment(ctx, att, boneName) {
      const kind = att.kind;
      if (!kind) return false;
      ctx.save();
      const yOff = isFiniteNum(att.y) ? att.y : (boneName.endsWith('_calf') ? 16 : (boneName.endsWith('_arm') ? 16 : 20));
      const h = isFiniteNum(att.height) ? att.height : (boneName.endsWith('_calf') ? 22 : 16);
      const halfW = isFiniteNum(att.halfWidth) ? att.halfWidth : (boneName.endsWith('_calf') ? 8.2 : (boneName.endsWith('_leg') ? 10.2 : 8.2));

      if (kind === 'bandage') {
        const col = att.color || '#E6E2D8';
        ctx.fillStyle = col;
        ctx.strokeStyle = 'rgba(20, 22, 24, 0.62)';
        ctx.lineWidth = 1.25;
        ctx.beginPath();
        ctx.roundRect(-halfW, yOff, halfW * 2, h, 3);
        ctx.fill();
        ctx.stroke();
        ctx.strokeStyle = 'rgba(110, 104, 96, 0.55)';
        ctx.lineWidth = 1.1;
        for (let gy = yOff + 4; gy < yOff + h - 2; gy += 5.5) {
          ctx.beginPath();
          ctx.moveTo(-halfW + 1, gy);
          ctx.lineTo(halfW - 1, gy + 2.5);
          ctx.stroke();
        }
        if (att.bloodSpot !== false) {
          ctx.fillStyle = 'rgba(138, 32, 30, 0.58)';
          ctx.beginPath();
          ctx.ellipse(1.2, yOff + h * 0.52, halfW * 0.48, h * 0.24, 0.15, 0, Math.PI * 2);
          ctx.fill();
        }
      } else if (kind === 'tourniquet') {
        ctx.fillStyle = att.color || '#1A1C1F';
        ctx.strokeStyle = '#090A0B';
        ctx.lineWidth = 1.2;
        ctx.beginPath();
        ctx.roundRect(-halfW - 0.8, yOff, (halfW + 0.8) * 2, Math.min(h, 11), 2);
        ctx.fill();
        ctx.stroke();
        ctx.fillStyle = '#50565E';
        ctx.fillRect(-halfW * 0.55, yOff + 2.5, halfW * 1.1, 3);
        ctx.fillStyle = '#B83432';
        ctx.fillRect(halfW - 3.5, yOff + 1.5, 4, 7);
      } else if (kind === 'armband' || kind === 'patch') {
        ctx.fillStyle = att.color || '#C8A84B';
        ctx.strokeStyle = 'rgba(10,12,14,0.6)';
        ctx.lineWidth = 1.1;
        ctx.beginPath();
        ctx.roundRect(-halfW, yOff, halfW * 2, Math.min(h, 10), 2);
        ctx.fill();
        ctx.stroke();
      } else {
        ctx.restore();
        return false;
      }
      ctx.restore();
      return true;
    }

    _drawCustomLayersForBone(ctx, boneName, t) {
      const all = this.customLayers.length && this.attachments.length
        ? this.customLayers.concat(this.attachments)
        : (this.attachments.length ? this.attachments : this.customLayers);
      for (const cl of all) {
        if (!cl) continue;
        const targetBone = cl.bodyPart || cl.bone;
        if (targetBone !== boneName) continue;
        if (isFiniteNum(cl.showAfter) && t < cl.showAfter) continue;
        if (isFiniteNum(cl.hideAfter) && t > cl.hideAfter) continue;
        if (cl.kind && this._drawBuiltInAttachment(ctx, cl, boneName)) continue;
        if (typeof cl.draw === 'function') {
          cl.draw(ctx, this, t);
          continue;
        }
        if (Array.isArray(cl.shapes)) {
          ctx.save();
          for (const sh of cl.shapes) {
            if (!sh || !sh.type) continue;
            let fillCol = sh.fill || null;
            if (sh.angryFill && (this.emotion === 'furious' || this.emotion === 'angry')) fillCol = sh.angryFill;
            if (sh.pulse && fillCol) {
              const rate = (this.emotion === 'furious' || this.emotion === 'angry') ? 6.0 : 2.8;
              ctx.globalAlpha = 0.55 + 0.45 * Math.sin(t * rate);
            } else {
              ctx.globalAlpha = isFiniteNum(sh.alpha) ? clamp(sh.alpha, 0, 1) : 1.0;
            }
            if (fillCol) ctx.fillStyle = fillCol;
            if (sh.stroke) {
              ctx.strokeStyle = sh.stroke;
              ctx.lineWidth = isFiniteNum(sh.lineWidth) ? sh.lineWidth : 1.4;
            }
            ctx.beginPath();
            if (sh.type === 'rect') ctx.rect(sh.x || 0, sh.y || 0, sh.w || 10, sh.h || 10);
            else if (sh.type === 'roundRect') ctx.roundRect(sh.x || 0, sh.y || 0, sh.w || 10, sh.h || 10, sh.r || 4);
            else if (sh.type === 'circle') ctx.arc(sh.x || 0, sh.y || 0, sh.r || 4, 0, Math.PI * 2);
            else if (sh.type === 'ellipse') ctx.ellipse(sh.x || 0, sh.y || 0, sh.rx || 6, sh.ry || 4, sh.rot || 0, 0, Math.PI * 2);
            else if (sh.type === 'line') { ctx.moveTo(sh.x1 || 0, sh.y1 || 0); ctx.lineTo(sh.x2 || 0, sh.y2 || 0); }
            else if (sh.type === 'path' && typeof sh.d === 'string' && typeof Path2D !== 'undefined') {
              const p2 = new Path2D(sh.d);
              if (fillCol) ctx.fill(p2);
              if (sh.stroke) ctx.stroke(p2);
              continue;
            }
            if (fillCol && sh.type !== 'line') ctx.fill();
            if (sh.stroke) ctx.stroke();
          }
          ctx.restore();
        }
      }
    }

    // ==================== Constrained Pose Kinematics ====================
    _computePoseForSpec(t, emo, ei, act, opts, ls, breathInfo, pointTarget, pointOpts, heldProp) {
      const smoothSpeech = isFiniteNum(ls.smoothSpeech)
        ? clamp(ls.smoothSpeech, 0, 1)
        : clamp((ls.energy || 0) * 0.65, 0, 1);

      // Contextual Scene Mood enforcement (ZERO stuck smiles in combat/tense scenes!)
      const effMood = this.sceneMood || _activeSceneMood || 'calm';
      let effEmo = emo || 'calm';
      let effEi = clamp(isFiniteNum(ei) ? ei : 0.55, 0, 1);
      if (act === 'surrender' || act === 'parachute_fall') {
        if (effEmo === 'calm' || effEmo === 'happy') { effEmo = 'scared'; effEi = Math.max(effEi, 0.85); }
      } else if (effMood === 'combat' || effMood === 'tense') {
        if (effEmo === 'calm' || (effEmo === 'happy' && !opts.allowSmile)) {
          effEmo = 'tense';
          effEi = Math.max(effEi, effMood === 'combat' ? 0.72 : 0.55);
        }
      } else if (effMood === 'victory' && effEmo === 'calm') {
        effEmo = 'happy';
        effEi = Math.max(effEi, 0.55);
      }

      let breathRate = 1.32, breathAmp = 2.2;
      let spineLean = 0.0, shoulderLift = 0.0, headTilt = this.lookPitch || 0.0;
      let browInner = 0.0, browOuter = 0.0, eyeSquint = 0.0, eyeWide = 0.0;
      let sweatLevel = 0.0, tensionLines = 0.0;

      if (effEmo === 'tense') {
        breathRate = 1.62; breathAmp = 2.8;
        spineLean = 0.04 * effEi; shoulderLift = -2.2 * effEi; headTilt += 0.02 * effEi;
        browInner = 0.56 * effEi; browOuter = -0.18 * effEi;
        eyeSquint = 0.20 * effEi; tensionLines = 0.36 * effEi;
      } else if (effEmo === 'angry') {
        breathRate = 1.80; breathAmp = 3.4;
        spineLean = 0.11 * effEi; shoulderLift = -4.2 * effEi; headTilt += 0.03 * effEi;
        browInner = 1.0 * effEi; browOuter = -0.35 * effEi;
        eyeSquint = 0.40 * effEi; tensionLines = 0.65 * effEi;
      } else if (effEmo === 'furious') {
        breathRate = 2.15; breathAmp = 4.4;
        spineLean = 0.17 * effEi; shoulderLift = -6.8 * effEi; headTilt += 0.05 * effEi;
        browInner = 1.30 * effEi; browOuter = -0.52 * effEi;
        eyeSquint = 0.48 * effEi; tensionLines = 1.0 * effEi; sweatLevel = 0.28 * effEi;
      } else if (effEmo === 'tired') {
        breathRate = 1.90; breathAmp = 5.2;
        spineLean = 0.13 * effEi; shoulderLift = 4.8 * effEi; headTilt += 0.12 * effEi;
        browInner = -0.45 * effEi; browOuter = 0.38 * effEi;
        eyeSquint = 0.48 * effEi; sweatLevel = 0.88 * effEi;
      } else if (effEmo === 'scared' || effEmo === 'panic') {
        breathRate = 2.15; breathAmp = 4.0;
        spineLean = -0.09 * effEi; shoulderLift = -6.2 * effEi; headTilt -= 0.05 * effEi;
        browInner = -0.84 * effEi; browOuter = 0.54 * effEi;
        eyeWide = 0.62 * effEi; sweatLevel = 0.76 * effEi;
      } else if (effEmo === 'happy') {
        breathRate = 1.48; breathAmp = 2.8;
        spineLean = -0.03 * effEi; shoulderLift = -1.8 * effEi; headTilt -= 0.03 * effEi;
        browInner = -0.28 * effEi; browOuter = -0.32 * effEi; eyeSquint = 0.14 * effEi;
      } else if (effEmo === 'sarcastic') {
        breathRate = 1.28; breathAmp = 2.0;
        spineLean = -0.04 * effEi; shoulderLift = 1.2 * effEi; headTilt -= 0.07 * effEi;
        browInner = 0.48 * effEi; browOuter = -0.60 * effEi; eyeSquint = 0.28 * effEi;
      }

      // Smooth speech head nod (<= 1.5 Hz, +-3 deg, ZERO body/head twitching)
      const nodRad = Math.sin(t * 2.0 * Math.PI * 1.40 + this.seed * 0.3) * 0.044 * smoothSpeech
                   + Math.sin(t * 2.0 * Math.PI * 0.82 + this.seed) * 0.015 * smoothSpeech;
      headTilt += clamp(nodRad, -0.055, 0.055);

      // Asynchronous deterministic blinking
      const blinkSlot = Math.floor((t + (this.seed % 19) * 0.23) / 3.4);
      const blinkLocal = ((t + (this.seed % 19) * 0.23) % 3.4);
      const blinkOffset = 0.6 + DeterministicRNG.hash01(blinkSlot * 13 + this.seed) * 1.9;
      let blink = 0.0;
      const bd = Math.abs(blinkLocal - blinkOffset);
      if (bd < 0.085) blink = 1.0 - (bd / 0.085);

      // Breathing synced to external breath track or natural smooth idle cycle
      let breath = Math.sin(t * breathRate * Math.PI + this.seed) * breathAmp;
      let breathExhaleLevel = 0.0, breathExhalePhase = 0.0, breathChestExpand = 0.0;
      if (breathInfo && breathInfo.active) {
        const bp = clamp(breathInfo.progress, 0, 1);
        const bi = clamp(breathInfo.intensity || 0.8, 0, 1.3);
        const arch = Math.sin(bp * Math.PI);
        if (breathInfo.phase === 'inhale') {
          breathChestExpand = arch * bi;
          breath = -arch * 6.0 * bi;
          shoulderLift -= arch * 3.2 * bi;
        } else {
          breathChestExpand = -arch * 0.55 * bi;
          breath = arch * 4.8 * bi;
          breathExhaleLevel = arch * bi;
          breathExhalePhase = bp;
        }
      }

      // Weapon recoil & deterministic fire events
      const startT = isFiniteNum(opts.startTime) ? opts.startTime : 0;
      const localT = Math.max(0, t - startT);
      const fireTimes = [];
      if (Array.isArray(this._fireSchedule)) for (const ft of this._fireSchedule) fireTimes.push(ft);
      if (Array.isArray(opts.fireTimes)) for (const ft of opts.fireTimes) fireTimes.push(ft);
      if (isFiniteNum(opts.fireRate) && opts.fireRate > 0) {
        const fs = isFiniteNum(opts.fireStart) ? opts.fireStart : startT;
        const fe = isFiniteNum(opts.fireEnd) ? opts.fireEnd : (fs + 2.0);
        const step = 1.0 / opts.fireRate;
        for (let st = fs; st <= fe + 1e-4; st += step) fireTimes.push(st);
      }
      let recoilKick = 0.0;
      const activeShots = [];
      for (let i = 0; i < fireTimes.length; i++) {
        const dt = t - fireTimes[i];
        if (dt >= 0 && dt < 0.60) {
          if (dt < 0.18) {
            const kick = Math.sin(clamp(dt / 0.036, 0, 1) * Math.PI * 0.5) * Math.exp(-dt * 19.0);
            recoilKick = Math.min(1.25, recoilKick + kick);
          }
          activeShots.push({ idx: i, dt, shotTime: fireTimes[i] });
        }
      }
      const dropSpec = (act === 'drop_weapon')
        ? Object.assign({ time: startT, vx: 62, vy: -58, spin: 3.4, bounce: 0.28 }, opts)
        : this._dropWeaponSpec;
      const isWeaponDropped = !!(this.weapon && dropSpec && t >= (dropSpec.time || 0));

      // Default ergonomic upper-torso-local wrist IK targets (zero chest-patch clipping!)
      // Recall: nearShoulder = (-20.5, -49), farShoulder = (+18.5, -48), chestPatch = x:[2..19], y:[-43..-32]
      const idleSwing = Math.sin(t * 1.15 + this.seed) * 2.0;
      let nearWristX = -17.5 + idleSwing * 0.4, nearWristY = 38.5;
      let farWristX = 21.5 - idleSwing * 0.4,   farWristY = 36.5;
      let nearHandPose = (effEmo === 'angry' || effEmo === 'furious') ? 'fist' : 'relaxed';
      let farHandPose = 'relaxed';
      let nearHandAngOffset = 0, farHandAngOffset = 0;
      let nearBendSign = 1, farBendSign = 1;
      let extraHeadYaw = 0.0;

      let bodyOffsetX = 0, bodyOffsetY = 0;
      let stanceHalf = 13.5, kneeDrop = 0.4;
      let walkPhase = 0, walkStride = 0;
      let isAirborneAction = false;
      let isPronePushup = false, pushupEntryU = 1.0, pushupDepth = 0.0, fatigueLevel = 0.0;
      let specialMode = 'stand';
      let modeU = 1.0;
      let aimAngle = isFiniteNum(opts.aimAngle) ? opts.aimAngle : 0.0;
      let weaponMode = (this.weapon && !isWeaponDropped) ? 'low_ready' : (isWeaponDropped ? 'dropped' : 'none');
      let checkChestClear = true;

      // Posture & Action Kinematics (Semantic + Backwards-Compatible Actions)
      if (act === 'walk' || act === 'run') {
        isAirborneAction = true;
        const isRun = act === 'run';
        const freq = (opts.speed || 1.0) * (isRun ? 2.55 : 1.48);
        walkPhase = t * freq * Math.PI * 2;
        walkStride = isRun ? 0.56 : 0.36;
        const sPh = Math.sin(walkPhase);
        const bounce = sPh * sPh; // C-infinity smooth stride bounce (zero 1-frame head jerk!)
        bodyOffsetY = -bounce * (isRun ? 11 : 5.5);
        spineLean += isRun ? 0.16 : 0.05;
        const swing = Math.sin(walkPhase) * (isRun ? 32 : 21);
        nearWristX = -9 + swing;
        nearWristY = 33 - Math.max(0, swing) * 0.34;
        farWristX = 13 - swing;
        farWristY = 32 - Math.max(0, -swing) * 0.34;
        nearHandPose = isRun ? 'fist' : 'relaxed';
        farHandPose = isRun ? 'fist' : 'relaxed';
        checkChestClear = false;
      } else if (act === 'attention') {
        spineLean = -0.02;
        stanceHalf = 10.0;
        kneeDrop = 0.0;
        nearWristX = -19.5; nearWristY = 38.5;
        farWristX = 20.0;   farWristY = 38.0;
        nearHandPose = 'relaxed';
        farHandPose = 'relaxed';
      } else if (act === 'talk_active' || act === 'talk_gesture') {
        const g1 = Math.sin(t * 2.15 + this.seed) * (0.45 + smoothSpeech * 0.55);
        const g2 = Math.cos(t * 1.65 + this.seed * 0.7) * (0.45 + smoothSpeech * 0.55);
        spineLean += 0.04;
        stanceHalf = 14.5;
        // Far arm gestures expressively forward; near arm stays cleanly on outer side/lower chest!
        farWristX = 48 + g1 * 12;
        farWristY = -12 + g2 * 11;
        farHandPose = 'open';
        nearWristX = -14 + g2 * 8;
        nearWristY = 4 + g1 * 9;
        nearHandPose = 'open';
        checkChestClear = true;
      } else if (act === 'hands_on_hips') {
        stanceHalf = 15.5;
        spineLean -= 0.03;
        nearWristX = -15.5; nearWristY = 3.5;
        farWristX = 15.5;   farWristY = 3.5;
        nearHandPose = 'grip';
        farHandPose = 'grip';
      } else if (act === 'cross_arms') {
        stanceHalf = 13.5;
        kneeDrop = 0.2;
        spineLean -= 0.02;
        farWristX = -14.0;  farWristY = -22.0;
        nearWristX = 18.0;  nearWristY = -26.0;
        nearHandPose = 'relaxed';
        farHandPose = 'relaxed';
        checkChestClear = false; // intentional arms-crossed pose
      } else if (act === 'salute') {
        const ramp = smoothstep(0, 0.30, localT);
        stanceHalf = 10.0;
        kneeDrop = 0.0;
        spineLean -= 0.02 * ramp;
        // Crisp military salute: upper arm abducted OUTWARD to side (nearBendSign=-1 -> elbow at (-49, -85), NEVER before face!),
        // rigid straight forearm angling cleanly up to outer visor/temple (-10, -103.5), blade-of-hand flat along forearm!
        nearWristX = lerp(-24.0, -10.0, ramp) - Math.sin(ramp * Math.PI) * 32.0;
        nearWristY = lerp(34.0, -103.5, ramp);
        nearBendSign = -1;
        nearHandPose = ramp > 0.45 ? 'salute' : 'relaxed';
        nearHandAngOffset = 0.08 * ramp;
        farWristX = 20.0; farWristY = 38.0;
        farHandPose = 'relaxed';
      } else if (act === 'lean_table') {
        const ramp = smoothstep(0, 0.36, localT);
        spineLean += 0.32 * ramp;
        stanceHalf = 16.5;
        nearWristX = lerp(-22.0, 22.0, ramp);
        nearWristY = lerp(30.0, 16.0, ramp);
        farWristX = lerp(24.0, 56.0, ramp);
        farWristY = lerp(27.0, 12.0, ramp);
        nearHandPose = 'open';
        farHandPose = 'open';
        nearHandAngOffset = 0.25 * ramp;
        farHandAngOffset = 0.25 * ramp;
      } else if (act === 'command_gesture') {
        const ramp = smoothstep(0, 0.36, localT);
        const wave = Math.sin(t * 2.0 * Math.PI * 1.15) * (3.5 + smoothSpeech * 5.0) * ramp;
        spineLean += 0.13 * ramp;
        stanceHalf = 16.5;
        // Far arm delivers authoritative command point forward (100% open chest & patch!)
        farWristX = lerp(24.0, 82.0, ramp);
        farWristY = lerp(26.0, -34.0 + wave, ramp);
        farHandPose = ramp > 0.35 ? 'point' : 'open';
        // Near arm clenched at waist/hip for decisive military silhouette
        nearWristX = lerp(-22.0, -17.0, ramp);
        nearWristY = lerp(30.0, 8.0, ramp);
        nearHandPose = 'fist';
      } else if (act === 'aim' || act === 'aim_fire') {
        weaponMode = isWeaponDropped ? 'dropped' : 'aim';
        spineLean += 0.08 - recoilKick * 0.010;
        shoulderLift -= 3.0 + recoilKick * 1.8;
        // Keep head level and sighted straight down the barrel (counter-rotate torso lean!)
        headTilt = (this.lookPitch || 0.0) * 0.35 - spineLean * 0.85 - recoilKick * 0.008;
        stanceHalf = 18.0; kneeDrop = 3.5;
        farWristX = 76; farWristY = -36;
        nearWristX = 32; nearWristY = -28;
        nearHandPose = 'grip'; farHandPose = 'grip';
        checkChestClear = false;
      } else if (act === 'kneel_aim' || act === 'crouch_aim') {
        specialMode = 'kneel_aim';
        weaponMode = this.weapon ? (isWeaponDropped ? 'dropped' : 'aim') : 'none';
        const dur = isFiniteNum(opts.duration) ? Math.max(0.14, opts.duration) : 0.38;
        modeU = smoothstep(0, 1, clamp(localT / dur, 0, 1));
        spineLean += 0.09 * modeU - recoilKick * 0.009;
        shoulderLift -= 2.4 + recoilKick * 1.6;
        // Keep head strictly level & sighted forward down the rifle sights (ZERO slumped/tilted head!)
        headTilt = clamp((this.lookPitch || 0.0) * 0.25, -0.06, 0.06) - spineLean * 0.92 - recoilKick * 0.008;
        farWristX = 68; farWristY = -24;
        nearWristX = 24; nearWristY = -14;
        nearHandPose = this.weapon ? 'grip' : 'fist';
        farHandPose = this.weapon ? 'grip' : 'open';
        checkChestClear = false;
      } else if (act === 'surrender') {
        // BOTH hands raised overhead with bent elbows, scared expression & deterministic group desync (NO synchronized clones!)
        const hDelay = isFiniteNum(opts.delay) ? opts.delay : (0.08 + DeterministicRNG.hash01(this.seed * 17 + 3) * 0.27);
        const hHeightVar = (DeterministicRNG.hash01(this.seed * 31 + 7) - 0.5) * 14.0;
        const hAsym = (DeterministicRNG.hash01(this.seed * 43 + 11) - 0.5) * 8.0;
        const hYawBase = (DeterministicRNG.hash01(this.seed * 59 + 13) - 0.5) * 0.55;
        const raiseU = smoothstep(hDelay, hDelay + 0.38, localT);
        const subtleSway = Math.sin(t * (1.25 + DeterministicRNG.hash01(this.seed * 23) * 0.45) + this.seed) * 2.2 * raiseU;

        // Smooth C-infinity outward arc from waist -> side -> overhead bent-elbow surrender (0 sign flip!)
        const arcOut = Math.sin(raiseU * Math.PI) * 32.0;
        nearWristX = lerp(-24.0, -37.0 + hAsym, raiseU) - arcOut + subtleSway * 0.6;
        nearWristY = lerp(34.0, -109.0 + hHeightVar, raiseU) + subtleSway;
        farWristX  = lerp(24.0,  42.0 - hAsym, raiseU) + arcOut - subtleSway * 0.6;
        farWristY  = lerp(32.0, -111.0 - hHeightVar * 0.6, raiseU) - subtleSway;

        nearBendSign = -1; // outward bent left/near surrender elbow!
        farBendSign = 1;   // outward bent right/far surrender elbow!
        nearHandPose = raiseU > 0.25 ? 'open' : 'relaxed';
        farHandPose = raiseU > 0.25 ? 'open' : 'relaxed';
        spineLean -= 0.07 * raiseU;
        shoulderLift -= 3.8 * raiseU;
        stanceHalf = 14.5 + (DeterministicRNG.hash01(this.seed * 71) - 0.5) * 4.0;
        extraHeadYaw = hYawBase * raiseU + Math.sin(t * 1.1 + this.seed) * 0.14 * raiseU;
        headTilt -= 0.04 * raiseU;
        browInner = Math.min(browInner, -0.82);
        browOuter = Math.max(browOuter, 0.52);
        eyeWide = Math.max(eyeWide, 0.58);
        sweatLevel = Math.max(sweatLevel, 0.72);
        weaponMode = isWeaponDropped ? 'dropped' : 'none';
        checkChestClear = false;
      } else if (act === 'parachute_hang') {
        specialMode = 'parachute_hang';
        isAirborneAction = true;
        weaponMode = (this.weapon && opts.weaponReady) ? 'low_ready' : 'none';
        checkChestClear = false;
      } else if (act === 'parachute_fall') {
        specialMode = 'parachute_fall';
        isAirborneAction = true;
        weaponMode = 'none';
        checkChestClear = false;
        browInner = -0.88; browOuter = 0.58; eyeWide = 0.72; sweatLevel = 0.85;
      } else if (act === 'drop_weapon') {
        weaponMode = isWeaponDropped ? 'dropped' : 'low_ready';
        const raiseU = smoothstep(0.06, 0.42, localT);
        nearWristX = lerp(-18, -32, raiseU);
        nearWristY = lerp(20, -82, raiseU);
        farWristX = lerp(24, 52, raiseU);
        farWristY = lerp(20, -84, raiseU);
        nearHandPose = 'open';
        farHandPose = 'open';
        spineLean -= 0.04 * raiseU;
      } else if (act === 'recoil' || act === 'step_back') {
        const ramp = smoothstep(0, 0.34, localT);
        bodyOffsetX = -24 * ramp;
        spineLean -= 0.15 * ramp;
        stanceHalf = 17.0; kneeDrop = 3.5;
        farWristX = lerp(24, 56, ramp);
        farWristY = lerp(26, -34, ramp);
        nearWristX = lerp(-22, -4, ramp);
        nearWristY = lerp(30, -20, ramp);
        nearHandPose = 'open';
        farHandPose = 'open';
        checkChestClear = false;
      } else if (act === 'pushups') {
        isPronePushup = true;
        specialMode = 'pushups';
        weaponMode = 'none';
        checkChestClear = false;
        const entryDur = isFiniteNum(opts.entryDuration) ? Math.max(0.0, opts.entryDuration) : 0.95;
        const fatigueDur = Math.max(opts.fatigueDuration || 7.0, 2.0);
        if (entryDur > 0.02 && localT < entryDur) {
          pushupEntryU = clamp(localT / entryDur, 0, 1);
          pushupDepth = 0.0;
          fatigueLevel = 0.0;
        } else {
          pushupEntryU = 1.0;
          const repT = Math.max(0, localT - entryDur);
          fatigueLevel = clamp(repT / fatigueDur, 0, 1);
          const baseFreq = isFiniteNum(opts.repHz) ? opts.repHz : 0.56;
          const slowFactor = isFiniteNum(opts.fatigueSlowdown) ? opts.fatigueSlowdown : 0.28;
          const integratedReps = baseFreq * (repT - slowFactor * (repT * repT) / (2.0 * Math.max(fatigueDur, repT + 0.01)));
          const cycle = ((integratedReps % 1.0) + 1.0) % 1.0;
          if (cycle < 0.44) pushupDepth = smoothstep(0.0, 0.44, cycle);
          else {
            const upU = (cycle - 0.44) / 0.56;
            pushupDepth = 1.0 - upU * upU * (3.0 - 2.0 * upU);
          }
          headTilt += 0.14 * fatigueLevel + 0.08 * pushupDepth;
          sweatLevel = Math.max(sweatLevel, 0.40 + 0.55 * fatigueLevel);
        }
      } else if (act === 'fall_to_sit') {
        specialMode = 'fall_to_sit';
        weaponMode = 'none';
        checkChestClear = false;
        const dur = isFiniteNum(opts.duration) ? Math.max(0.15, opts.duration) : 0.45;
        modeU = smoothstep(0, 1, clamp(localT / dur, 0, 1));
        sweatLevel = Math.max(sweatLevel, 0.55 * modeU);
        headTilt += 0.14 * modeU;
      } else if (act === 'kneel_aid') {
        specialMode = 'kneel_aid';
        weaponMode = 'none';
        checkChestClear = false;
        const dur = isFiniteNum(opts.duration) ? Math.max(0.15, opts.duration) : 0.42;
        modeU = smoothstep(0, 1, clamp(localT / dur, 0, 1));
        spineLean += 0.24 * modeU;
        headTilt += 0.20 * modeU;
      } else if (act === 'fall_behind_cover') {
        specialMode = 'fall_behind_cover';
        weaponMode = 'none';
        checkChestClear = false;
        const dur = isFiniteNum(opts.duration) ? Math.max(0.15, opts.duration) : 0.40;
        modeU = clamp(localT / dur, 0, 1);
      } else {
        // 'relaxed' / 'idle' natural living stance
        spineLean += Math.sin(t * 0.72 + this.seed) * 0.016;
      }

      // Apply Semantic holdProp overrides cleanly (unless performing weapon aim / special prone/sit/aid action!)
      const activeProp = heldProp || this._heldProp;
      let propId = (activeProp && activeProp.id && activeProp.id !== 'none') ? activeProp.id : 'none';
      let propMode = (activeProp && activeProp.mode) ? activeProp.mode : 'idle_side';
      let propHand = (activeProp && activeProp.hand) ? activeProp.hand : 'near';
      const propAllowed = (specialMode === 'stand' && weaponMode !== 'aim' && act !== 'salute' && act !== 'drop_weapon' && act !== 'walk' && act !== 'run');
      if (propId !== 'none' && propAllowed) {
        if (propMode === 'idle_side') {
          if (propHand === 'near') {
            nearWristX = -22.0; nearWristY = 29.0; nearHandPose = 'grip';
          } else {
            farWristX = 24.0; farWristY = 27.0; farHandPose = 'grip';
          }
        } else if (propMode === 'chest_talk') {
          // Held cleanly forward of chest at speaking distance (ZERO chest-patch intersection!)
          const talkBob = smoothSpeech * 2.5;
          if (propHand === 'near') {
            nearWristX = 26.0; nearWristY = -18.0 - talkBob; nearHandPose = 'grip';
            checkChestClear = false;
          } else {
            farWristX = 44.0; farWristY = -28.0 - talkBob; farHandPose = 'grip';
          }
        } else if (propMode === 'near_ear') {
          // Natural walkie-talkie ear/cheek hold: upper arm slopes DOWN-FORWARD beside chest (elbow ~ (+22, -31)),
          // rigid straight forearm rises vertically to cheek/jaw (+23.5, -74) — radio clear beside jaw, ZERO mouth/eye overlap!
          nearWristX = 23.5; nearWristY = -74.0; nearHandPose = 'grip';
          nearBendSign = 1;
          nearHandAngOffset = -0.10;
          propHand = 'near';
          checkChestClear = false;
          headTilt -= 0.02;
        } else if (propMode === 'present_forward') {
          // Extended forward presenting folder / flashlight / radio cleanly
          if (propHand === 'far') {
            farWristX = 68.0; farWristY = -22.0; farHandPose = 'grip';
          } else {
            nearWristX = 52.0; nearWristY = -12.0; nearHandPose = 'grip';
            checkChestClear = false;
          }
        }
      } else if (propId !== 'none' && (act === 'walk' || act === 'run')) {
        propMode = 'idle_side';
        propHand = 'near';
        nearHandPose = 'grip';
      } else {
        propId = 'none';
      }

      // Semantic pointAt flag (world target resolved cleanly inside render using exact upperMat!)
      const activePointTarget = pointTarget || this._pointTarget;
      const activePointOpts = pointOpts || this._pointOpts || { hand: 'far', intensity: 1.0 };
      if (activePointTarget && specialMode === 'stand') {
        const pInt = clamp(isFiniteNum(activePointOpts.intensity) ? activePointOpts.intensity : 1.0, 0, 1);
        spineLean += 0.08 * pInt;
      }

      return {
        t,
        sceneMood: effMood,
        effEmotion: effEmo,
        breath, breathChestExpand, breathExhaleLevel, breathExhalePhase,
        hasExternalBreath: !!(breathInfo && breathInfo.hasTrack),
        smoothSpeech,
        spineLean, shoulderLift, headTilt,
        headYaw: clamp(this.headYaw + extraHeadYaw, -1.0, 1.0),
        torsoTwist: this.torsoTwist,
        browInner, browOuter, eyeSquint, eyeWide, blink, sweatLevel, tensionLines,
        bodyOffsetX, bodyOffsetY,
        stanceHalf, kneeDrop,
        walkPhase, walkStride,
        nearWristX, nearWristY, farWristX, farWristY,
        nearBendSign, farBendSign,
        nearHandPose, farHandPose, nearHandAngOffset, farHandAngOffset,
        propId, propMode, propHand,
        pointTarget: activePointTarget,
        pointOpts: activePointOpts,
        checkChestClear,
        isPronePushup, pushupEntryU, pushupDepth, fatigueLevel,
        isAirborneAction, specialMode, modeU,
        aimAngle, weaponMode, recoilKick, activeShots, dropSpec, isWeaponDropped,
        actionOpts: opts || {}
      };
    }

    _lerpPoses(a, b, alpha) {
      const k = clamp(alpha, 0, 1);
      const out = Object.assign({}, b);
      const numKeys = [
        'breath', 'breathChestExpand', 'spineLean', 'shoulderLift', 'headTilt',
        'headYaw', 'torsoTwist',
        'browInner', 'browOuter', 'eyeSquint', 'eyeWide', 'sweatLevel', 'tensionLines',
        'bodyOffsetX', 'bodyOffsetY', 'stanceHalf', 'kneeDrop',
        'nearWristX', 'nearWristY', 'farWristX', 'farWristY',
        'nearHandAngOffset', 'farHandAngOffset'
      ];
      for (const key of numKeys) {
        if (isFiniteNum(a[key]) && isFiniteNum(b[key])) {
          out[key] = lerp(a[key], b[key], k);
        }
      }
      // Natural outward 2.5D shoulder arc when raising/lowering near arm vertically past chest height (0 chest-patch clip!)
      if (isFiniteNum(a.nearWristY) && isFiniteNum(b.nearWristY) && Math.abs(a.nearWristY - b.nearWristY) > 45 && a.checkChestClear && b.checkChestClear) {
        out.nearWristX -= Math.sin(k * Math.PI) * 18.0;
      }
      if (k < 0.5) {
        out.nearHandPose = a.nearHandPose;
        out.farHandPose = a.farHandPose;
      }
      if (a.nearBendSign !== b.nearBendSign) {
        out.nearBendSign = (k < 0.38) ? a.nearBendSign : b.nearBendSign;
        out.nearWristX -= Math.sin(k * Math.PI) * 28.0;
      }
      out.checkChestClear = !!(a.checkChestClear && b.checkChestClear);
      out.pointBlendAlpha = b.pointTarget ? (a.pointTarget ? 1.0 : k) : 0.0;
      return out;
    }

    update(t, lipFrame, beatIntensity, breathState) {
      if (this._timeline) {
        this.applyTimeline(t);
      } else if (this._lookTarget) {
        this._applyLookTargetWorld(this._lookTarget);
      }
      const ls = lipFrame || { open: 0, energy: 0, emphasis: 0, phoneme: 'idle', smoothSpeech: 0 };
      this.lipSync = ls;
      const curPose = this._computePoseForSpec(
        t, this.emotion, this.emotionIntensity, this.action, this.actionOpts || {}, ls, breathState || null,
        this._pointTarget, this._pointOpts, this._heldProp
      );
      curPose.pointBlendAlpha = curPose.pointTarget ? 1.0 : 0.0;
      if (this._blendFromSpec && this._blendAlpha < 0.999) {
        const bf = this._blendFromSpec;
        const prevPose = this._computePoseForSpec(
          t, bf.emotion, bf.intensity, bf.action, bf.actionOpts || {}, ls, breathState || null,
          bf.pointAt, bf.pointOpts, bf.heldProp
        );
        this.pose = this._lerpPoses(prevPose, curPose, this._blendAlpha);
      } else {
        this.pose = curPose;
      }
    }

    // ==================== Held Props Renderer ====================
    _drawHeldProp(ctx, propId, mode, t) {
      if (!propId || propId === 'none') return;
      ctx.save();
      if (propId === 'radio') {
        // Upright walkie-talkie held naturally in palm (LED + grille + antenna pointing cleanly up!)
        ctx.fillStyle = '#191C20';
        ctx.strokeStyle = '#3A4048';
        ctx.lineWidth = 1.3;
        ctx.beginPath();
        ctx.roundRect(-7, -19, 15, 28, 3);
        ctx.fill();
        ctx.stroke();
        // Antenna
        ctx.strokeStyle = '#111316';
        ctx.lineWidth = 2.4;
        ctx.lineCap = 'round';
        ctx.beginPath();
        ctx.moveTo(4, -19);
        ctx.lineTo(6, -45);
        ctx.stroke();
        // Speaker grille
        ctx.strokeStyle = '#383E46';
        ctx.lineWidth = 1.1;
        for (let i = 0; i < 3; i++) {
          ctx.beginPath();
          ctx.moveTo(-4, -9 + i * 3.5);
          ctx.lineTo(5, -9 + i * 3.5);
          ctx.stroke();
        }
        // Subtle status LED
        const led = 0.55 + 0.45 * Math.sin(t * 6.0);
        ctx.fillStyle = `rgba(79, 210, 118, ${led.toFixed(2)})`;
        ctx.beginPath();
        ctx.arc(-3, -14, 2.0, 0, Math.PI * 2);
        ctx.fill();
      } else if (propId === 'folder' || propId === 'clipboard') {
        ctx.fillStyle = propId === 'clipboard' ? '#584432' : '#3C464E';
        ctx.strokeStyle = '#161A1E';
        ctx.lineWidth = 1.3;
        ctx.beginPath();
        ctx.roundRect(-4, -22, 22, 30, 2);
        ctx.fill();
        ctx.stroke();
        // Paper sheet + clip
        ctx.fillStyle = '#E4E2DA';
        ctx.fillRect(-1, -18, 16, 22);
        ctx.fillStyle = '#707780';
        ctx.fillRect(3, -23, 8, 4);
        ctx.strokeStyle = '#9AA0A8';
        ctx.lineWidth = 1.0;
        for (let ly = -12; ly <= -2; ly += 4) {
          ctx.beginPath();
          ctx.moveTo(2, ly); ctx.lineTo(13, ly);
          ctx.stroke();
        }
      } else if (propId === 'microphone') {
        ctx.fillStyle = '#1B1C20';
        ctx.fillRect(-3, -22, 6, 26);
        ctx.fillStyle = '#6E737D';
        ctx.beginPath();
        ctx.arc(0, -27, 7.5, 0, Math.PI * 2);
        ctx.fill();
        ctx.strokeStyle = '#25282E';
        ctx.lineWidth = 1.3;
        ctx.stroke();
      } else if (propId === 'flashlight') {
        ctx.fillStyle = '#23262B';
        ctx.strokeStyle = '#111316';
        ctx.lineWidth = 1.2;
        ctx.beginPath();
        ctx.roundRect(-4, -5, 26, 10, 2);
        ctx.fill();
        ctx.stroke();
        ctx.fillStyle = '#3B4048';
        ctx.fillRect(19, -7, 7, 14);
        const grad = ctx.createLinearGradient(26, 0, 230, 0);
        grad.addColorStop(0, 'rgba(255, 245, 210, 0.32)');
        grad.addColorStop(1, 'rgba(255, 245, 210, 0.0)');
        ctx.fillStyle = grad;
        ctx.beginPath();
        ctx.moveTo(26, -6); ctx.lineTo(230, -58); ctx.lineTo(230, 58); ctx.lineTo(26, 6);
        ctx.closePath();
        ctx.fill();
      } else if (propId === 'axe' || propId === 'tool') {
        ctx.fillStyle = '#6B4A31';
        ctx.fillRect(-2.5, -42, 5.5, 56);
        ctx.fillStyle = '#9AA3AD';
        ctx.beginPath();
        ctx.moveTo(3, -40);
        ctx.lineTo(20, -44);
        ctx.quadraticCurveTo(24, -31, 16, -22);
        ctx.lineTo(3, -27);
        ctx.closePath();
        ctx.fill();
        ctx.strokeStyle = '#22262A';
        ctx.lineWidth = 1.3;
        ctx.stroke();
      }
      ctx.restore();
    }

    // ==================== Sculpted v2 Head, Face Parallax & Mouth ====================
    _drawMouth(ctx, x, y, phoneme, open, p) {
      ctx.save();
      ctx.translate(x, y);
      const o = clamp(open, 0, 1);
      const effEmo = (p && p.effEmotion) ? p.effEmotion : this.emotion;
      const effMood = (p && p.sceneMood) ? p.sceneMood : (this.sceneMood || _activeSceneMood || 'calm');
      const isCombatMood = (effMood === 'combat' || effMood === 'tense');

      // Strictly closed mouth outside active speech (ZERO stuck open mouth / ZERO stuck smile in combat!)
      if (phoneme === 'idle' || (o < 0.075 && phoneme !== 'grit')) {
        ctx.strokeStyle = '#4B2A22';
        ctx.lineWidth = 2.0;
        ctx.lineCap = 'round';
        ctx.beginPath();
        if (effEmo === 'angry' || effEmo === 'furious') {
          ctx.moveTo(-7.5, 2.2); ctx.quadraticCurveTo(0, -2.6, 7.5, 2.5);
        } else if (effEmo === 'tense' || (isCombatMood && effEmo !== 'happy')) {
          // Focused, grim, firmly closed combat mouth line (never smiling!)
          ctx.moveTo(-6.8, 1.3); ctx.quadraticCurveTo(0, 0.3, 6.8, 1.4);
        } else if (effEmo === 'happy' && !isCombatMood) {
          ctx.moveTo(-7.5, -0.8); ctx.quadraticCurveTo(0, 4.5, 8.2, -1.2);
        } else if (effEmo === 'scared' || effEmo === 'panic' || effEmo === 'tired') {
          ctx.moveTo(-6.5, 1.7); ctx.quadraticCurveTo(0, -1.3, 6.5, 2.0);
        } else if (effEmo === 'sarcastic') {
          ctx.moveTo(-7.0, 0.8); ctx.quadraticCurveTo(2, 1.4, 8.2, -2.4);
        } else {
          // Neutral calm resting line (composed, not grinning)
          ctx.moveTo(-6.6, 0.9); ctx.quadraticCurveTo(0, 1.1, 6.6, 0.8);
        }
        ctx.stroke();
        ctx.restore();
        return;
      }

      if (phoneme === 'M') {
        ctx.strokeStyle = '#4B2A22';
        ctx.lineWidth = 2.6;
        ctx.lineCap = 'round';
        ctx.beginPath();
        ctx.moveTo(-7.5, 0.8); ctx.lineTo(7.5, 0.8);
        ctx.stroke();
        ctx.restore();
        return;
      }

      let w = 6.8, h = 4.2, roundness = 3.0, showTeeth = true, showTongue = false;
      if (phoneme === 'A')      { w = 7.0 + o * 3.0; h = 3.6 + o * 8.2; roundness = 3.8; showTongue = o > 0.38; }
      else if (phoneme === 'E') { w = 8.2 + o * 2.8; h = 3.0 + o * 4.4;  roundness = 2.4; }
      else if (phoneme === 'O') { w = 4.8 + o * 2.6; h = 4.8 + o * 6.4;  roundness = 6.0; }
      else if (phoneme === 'U') { w = 3.8 + o * 2.0; h = 3.8 + o * 4.0;  roundness = 4.8; showTeeth = false; }
      else if (phoneme === 'grit')  { w = 8.4 + o * 2.4; h = 4.0 + o * 2.8; roundness = 2; showTeeth = true; }
      else if (phoneme === 'shout') { w = 7.8 + o * 3.2; h = 5.6 + o * 7.8; roundness = 3.5; showTeeth = true; showTongue = true; }

      ctx.fillStyle = '#2B0F11';
      ctx.beginPath();
      ctx.roundRect(-w, -h * 0.35, w * 2, h, roundness);
      ctx.fill();
      ctx.save();
      ctx.clip();
      if (showTongue) {
        ctx.fillStyle = '#9D4648';
        ctx.beginPath();
        ctx.ellipse(0, h * 0.58, w * 0.72, h * 0.38, 0, 0, Math.PI * 2);
        ctx.fill();
      }
      if (showTeeth) {
        ctx.fillStyle = '#ECEAE4';
        ctx.fillRect(-w * 0.86, -h * 0.35, w * 1.72, Math.min(3.5, h * 0.36));
        if (phoneme === 'grit' || phoneme === 'shout') {
          ctx.fillRect(-w * 0.82, h * 0.65 - 2.6, w * 1.64, 2.8);
        }
      }
      ctx.restore();
      ctx.strokeStyle = '#4B2A22';
      ctx.lineWidth = 1.4;
      ctx.beginPath();
      ctx.roundRect(-w, -h * 0.35, w * 2, h, roundness);
      ctx.stroke();
      ctx.restore();
    }

    _drawHead(ctx, p, opts) {
      const s = this.style;
      const hs = this.props.headScale;
      // 2.5D head yaw parallax (+-15 deg face shift)
      const yawPx = clamp((p.headYaw || 0) * 3.8, -4.2, 4.2);

      ctx.save();
      ctx.scale(hs, hs);

      // Sculpted neck rising cleanly from collar with chin cast-shadow
      ctx.fillStyle = shadeHex(s.skin, 0.86);
      ctx.strokeStyle = 'rgba(30, 18, 12, 0.45)';
      ctx.lineWidth = 1.3;
      ctx.beginPath();
      ctx.roundRect(-7.5, -5, 15, 19, 5);
      ctx.fill();
      ctx.stroke();
      // Subtle jaw cast shadow on upper neck
      ctx.fillStyle = 'rgba(26, 14, 10, 0.22)';
      ctx.beginPath();
      ctx.ellipse(1, 0, 7.2, 4.0, 0, 0, Math.PI * 2);
      ctx.fill();

      // Back ear counter-shifts slightly with 2.5D yaw
      ctx.fillStyle = shadeHex(s.skin, 0.88);
      ctx.beginPath();
      ctx.ellipse(-18 - yawPx * 0.45, -19, 4.6, 6.8, -0.08, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = 'rgba(40, 24, 18, 0.48)';
      ctx.lineWidth = 1.25;
      ctx.stroke();

      // Sculpted human cranium + cheekbone + defined jawline (43 px tall -> 6.55-head proportions!)
      const skinGrad = ctx.createLinearGradient(-19, -43, 21, 3);
      skinGrad.addColorStop(0.0, shadeHex(s.skin, 1.08));
      skinGrad.addColorStop(0.58, s.skin);
      skinGrad.addColorStop(1.0, shadeHex(s.skin, 0.78));
      ctx.fillStyle = skinGrad;
      ctx.beginPath();
      ctx.moveTo(-18, -26);
      ctx.bezierCurveTo(-19, -44, -6, -46, 2, -45.5);
      ctx.bezierCurveTo(16, -45, 20, -35, 19.5, -22);
      ctx.bezierCurveTo(19.5, -11, 14.5, -3.5, 7.5, 0.5);
      ctx.bezierCurveTo(1.5, 3.0, -7.5, 1.5, -13.0, -4.5);
      ctx.bezierCurveTo(-17.5, -10.5, -18, -18, -18, -26);
      ctx.closePath();
      ctx.fill();
      ctx.strokeStyle = 'rgba(30, 18, 12, 0.55)';
      ctx.lineWidth = 1.5;
      ctx.stroke();

      // Subtle jaw stubble
      if (s.stubble) {
        ctx.fillStyle = 'rgba(38, 30, 26, 0.14)';
        ctx.beginPath();
        ctx.ellipse(4 + yawPx * 0.5, -5.5, 12.5, 6.5, 0, 0, Math.PI);
        ctx.fill();
      }

      // Nose bridge with 2.5D parallax
      ctx.strokeStyle = shadeHex(s.skin, 0.62);
      ctx.lineWidth = 1.75;
      ctx.lineCap = 'round';
      ctx.beginPath();
      ctx.moveTo(7.5 + yawPx, -26);
      ctx.lineTo(11.0 + yawPx * 1.15, -17);
      ctx.lineTo(7.5 + yawPx, -15.5);
      ctx.stroke();

      // Expressive Eyes with eyelids, iris, pupil gaze tracking & specular catchlight
      const eyePositions = [
        { x: -1.5 + yawPx * 0.85, y: -25.0, r: 4.1 },
        { x: 12.2 + yawPx * 1.05, y: -25.0, r: 4.3 }
      ];
      for (const ep of eyePositions) {
        ctx.save();
        ctx.translate(ep.x, ep.y);
        const hScale = clamp((1.0 - p.blink) * (1.0 - p.eyeSquint * 0.44 + p.eyeWide * 0.24), 0.06, 1.28);
        ctx.fillStyle = '#F2F0EB';
        ctx.beginPath();
        ctx.ellipse(0, 0, ep.r, ep.r * 0.80 * hScale, 0, 0, Math.PI * 2);
        ctx.fill();

        if (hScale > 0.16) {
          ctx.save();
          ctx.clip();
          const gx = this.gaze.x * 1.6 + 0.7;
          const gy = this.gaze.y * 1.1;
          ctx.fillStyle = s.eyeColor || '#4B5F6B';
          ctx.beginPath();
          ctx.arc(gx, gy, ep.r * 0.56, 0, Math.PI * 2);
          ctx.fill();
          ctx.fillStyle = '#0D0E10';
          ctx.beginPath();
          ctx.arc(gx, gy, ep.r * 0.30, 0, Math.PI * 2);
          ctx.fill();
          ctx.fillStyle = '#FFFFFF';
          ctx.beginPath();
          ctx.arc(gx - 0.9, gy - 1.0, 0.95, 0, Math.PI * 2);
          ctx.fill();
          ctx.restore();
        }
        // Upper eyelid crease
        ctx.strokeStyle = '#241914';
        ctx.lineWidth = 1.6;
        ctx.beginPath();
        ctx.ellipse(0, 0, ep.r, ep.r * 0.80 * hScale, 0, Math.PI, Math.PI * 2);
        ctx.stroke();
        ctx.restore();
      }

      // Eyebrows
      const beatBrow = (p.smoothSpeech || 0) * ((this.emotion === 'angry' || this.emotion === 'furious') ? 1.4 : -1.3);
      ctx.strokeStyle = s.browColor || '#26201C';
      ctx.lineWidth = 2.5;
      ctx.lineCap = 'round';
      ctx.beginPath();
      ctx.moveTo(-6.8 + yawPx * 0.85, -31.8 + p.browOuter * 3.4 + beatBrow);
      ctx.lineTo(3.2 + yawPx * 0.95,  -31.8 + p.browInner * 4.0 + beatBrow);
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(7.8 + yawPx,         -31.8 + p.browInner * 4.0 + beatBrow);
      ctx.lineTo(17.5 + yawPx * 1.08, -31.8 + p.browOuter * 3.4 + beatBrow);
      ctx.stroke();

      // Tension lines & sweat
      if (p.tensionLines > 0.25) {
        ctx.strokeStyle = `rgba(60, 32, 24, ${(p.tensionLines * 0.62).toFixed(2)})`;
        ctx.lineWidth = 1.25;
        ctx.beginPath();
        ctx.moveTo(4.8 + yawPx, -34); ctx.lineTo(4.8 + yawPx, -29.5);
        ctx.moveTo(7.2 + yawPx, -34); ctx.lineTo(7.2 + yawPx, -29.5);
        ctx.stroke();
      }
      if (p.sweatLevel > 0.25) {
        const dropCycle = ((p.t * 1.15 + this.seed) % 1.0);
        const dy = dropCycle * 12;
        const alpha = (1.0 - dropCycle) * p.sweatLevel * 0.82;
        ctx.fillStyle = `rgba(185, 224, 248, ${alpha.toFixed(2)})`;
        ctx.beginPath();
        ctx.moveTo(-11, -33 + dy);
        ctx.quadraticCurveTo(-14, -27.5 + dy, -11, -26 + dy);
        ctx.quadraticCurveTo(-8, -27.5 + dy, -11, -33 + dy);
        ctx.fill();
      }

      // Articulated Phoneme Mouth (strict anti-stuck-smile & closed-mouth guard outside speech)
      let mouthPh = this.lipSync.phoneme;
      let mouthOp = this.lipSync.open;
      if (mouthPh === 'idle' && p.breathExhaleLevel > 0.22) {
        mouthPh = 'O';
        mouthOp = clamp(p.breathExhaleLevel * 0.45, 0.14, 0.48);
      }
      this._drawMouth(ctx, 6.2 + yawPx * 0.9, -8.5, mouthPh, mouthOp, p);

      // Cold-weather breath steam puff synced 1:1 with audio exhales
      if (opts && opts.coldWeather) {
        let steamStrength = 0, puffPhase = 0;
        if (p.breathExhaleLevel > 0.08) {
          steamStrength = clamp(p.breathExhaleLevel * 1.25, 0, 1.3);
          puffPhase = clamp(p.breathExhalePhase, 0, 1);
        } else if (!p.hasExternalBreath) {
          const fb = Math.max(0, Math.sin(p.t * 1.8 + this.seed)) * 0.50 + (p.smoothSpeech || 0) * 0.60;
          if (fb > 0.30) { steamStrength = fb; puffPhase = (p.t * 0.85 + this.seed * 0.3) % 1.0; }
        } else if (p.smoothSpeech > 0.32) {
          steamStrength = p.smoothSpeech * 0.55;
          puffPhase = (p.t * 1.1 + this.seed * 0.2) % 1.0;
        }
        if (steamStrength > 0.12) {
          for (let k = 0; k < 2; k++) {
            const ph = clamp(puffPhase - k * 0.16, 0, 1);
            if (ph <= 0.01) continue;
            const px = 15 + yawPx + ph * (32 + k * 10);
            const py = -8.5 - ph * (16 + k * 5) - Math.sin(ph * Math.PI) * 2.5;
            const pr = 5.5 + ph * (14 + k * 4);
            const alpha = Math.sin(ph * Math.PI) * Math.min(steamStrength, 1.15) * (k === 0 ? 0.34 : 0.20);
            const sg = ctx.createRadialGradient(px, py, 1.2, px, py, pr);
            sg.addColorStop(0, `rgba(228, 239, 250, ${alpha.toFixed(3)})`);
            sg.addColorStop(0.55, `rgba(218, 232, 246, ${(alpha * 0.45).toFixed(3)})`);
            sg.addColorStop(1, 'rgba(215, 230, 245, 0)');
            ctx.fillStyle = sg;
            ctx.beginPath();
            ctx.arc(px, py, pr, 0, Math.PI * 2);
            ctx.fill();
          }
        }
      }

      // Hair / Headgear fitted cleanly to v2 cranium
      this._drawHeadgear(ctx, s);
      this._drawCustomLayersForBone(ctx, 'head', p.t);
      ctx.restore();
    }

    _drawHeadgear(ctx, s) {
      const hg = s.headgear || 'none';
      if (hg === 'none') {
        ctx.fillStyle = s.hair || '#252220';
        ctx.beginPath();
        ctx.moveTo(-19, -25);
        ctx.quadraticCurveTo(-21, -49, 2, -49);
        ctx.quadraticCurveTo(22, -48, 20, -31);
        ctx.quadraticCurveTo(8, -37, -10, -32);
        ctx.quadraticCurveTo(-16, -29, -19, -25);
        ctx.closePath();
        ctx.fill();
        return;
      }

      if (hg === 'ushanka') {
        ctx.fillStyle = s.headgearColor || '#3C433C';
        ctx.beginPath();
        ctx.roundRect(-22, -52, 43, 23, 8);
        ctx.fill();
        ctx.strokeStyle = '#141715';
        ctx.lineWidth = 1.4;
        ctx.stroke();
        const furGrad = ctx.createLinearGradient(-16, -49, 18, -32);
        furGrad.addColorStop(0, '#444846');
        furGrad.addColorStop(1, s.headgearTrim || '#222624');
        ctx.fillStyle = furGrad;
        ctx.beginPath();
        ctx.roundRect(-14, -47, 36, 16, 4);
        ctx.fill();
        ctx.stroke();
        // Back ear flap
        ctx.beginPath();
        ctx.roundRect(-23.5, -36, 11, 22, 4);
        ctx.fill();
        ctx.stroke();
        // Brass emblem
        ctx.fillStyle = '#C8B064';
        ctx.beginPath();
        ctx.arc(7.5, -39.5, 2.8, 0, Math.PI * 2);
        ctx.fill();
      } else if (hg === 'helmet') {
        const helmGrad = ctx.createLinearGradient(-22, -53, 22, -26);
        helmGrad.addColorStop(0, shadeHex(s.headgearColor || '#3E483C', 1.18));
        helmGrad.addColorStop(0.6, s.headgearColor || '#3E483C');
        helmGrad.addColorStop(1, shadeHex(s.headgearColor || '#3E483C', 0.65));
        ctx.fillStyle = helmGrad;
        ctx.beginPath();
        ctx.moveTo(-23, -26);
        ctx.quadraticCurveTo(-24, -54, 1, -54);
        ctx.quadraticCurveTo(24, -52, 23, -30);
        ctx.lineTo(-10, -30);
        ctx.lineTo(-18, -22);
        ctx.closePath();
        ctx.fill();
        ctx.strokeStyle = '#141715';
        ctx.lineWidth = 1.5;
        ctx.stroke();
        // Chin strap
        ctx.strokeStyle = '#1E211E';
        ctx.lineWidth = 1.6;
        ctx.beginPath();
        ctx.moveTo(-12, -25);
        ctx.quadraticCurveTo(-6, -8, 3, -1);
        ctx.stroke();
        if (s.nvg) {
          ctx.fillStyle = '#1B1E20';
          ctx.strokeStyle = '#383E42';
          ctx.lineWidth = 1.15;
          ctx.beginPath();
          ctx.roundRect(10, -48, 14, 9, 2.5);
          ctx.fill();
          ctx.stroke();
          ctx.fillStyle = '#121517';
          ctx.beginPath();
          ctx.roundRect(18, -46.5, 11, 7, 2);
          ctx.fill();
          const glowCol = s.nvgGlow || '#52E082';
          ctx.fillStyle = glowCol;
          ctx.beginPath();
          ctx.arc(28, -43, 2.2, 0, Math.PI * 2);
          ctx.fill();
          const halo = ctx.createRadialGradient(28, -43, 0.8, 28, -43, 15);
          halo.addColorStop(0, 'rgba(82, 224, 130, 0.36)');
          halo.addColorStop(1, 'rgba(82, 224, 130, 0)');
          ctx.fillStyle = halo;
          ctx.beginPath();
          ctx.arc(28, -43, 15, 0, Math.PI * 2);
          ctx.fill();
        }
      } else if (hg === 'beanie') {
        ctx.fillStyle = s.headgearColor || '#272A2E';
        ctx.beginPath();
        ctx.arc(0, -33, 21.5, Math.PI, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = s.headgearTrim || '#1C1E22';
        ctx.beginPath();
        ctx.roundRect(-22, -36, 44, 8.5, 3);
        ctx.fill();
      } else if (hg === 'cap') {
        ctx.fillStyle = s.headgearColor || '#30343A';
        ctx.beginPath();
        ctx.arc(0, -34, 21, Math.PI, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = s.headgearTrim || '#202328';
        ctx.beginPath();
        ctx.roundRect(-20, -35.5, 50, 5.5, 2.5);
        ctx.fill();
      }
    }

    // ==================== Sculpted 3/4 Pelvis & Tapered Upper Torso ====================
    _drawPelvisWaist(ctx) {
      const s = this.style;
      const sw = this.props.shoulderW;
      const waistY = -30 * this.props.torsoH;
      const backX = -17.5 * sw;
      const frontX = 16.5 * sw;

      const hipGrad = ctx.createLinearGradient(backX, waistY, frontX, 8);
      hipGrad.addColorStop(0, shadeHex(s.coat, 1.08));
      hipGrad.addColorStop(0.58, s.coat);
      hipGrad.addColorStop(1, shadeHex(s.coat, 0.66));
      ctx.fillStyle = hipGrad;
      ctx.beginPath();
      ctx.moveTo(backX, waistY - 2);
      ctx.lineTo(frontX, waistY - 2);
      ctx.quadraticCurveTo(frontX + 2.5, -8, frontX + 1.5, 6);
      ctx.quadraticCurveTo(0, 10, backX - 1.5, 6);
      ctx.quadraticCurveTo(backX - 2.5, -8, backX, waistY - 2);
      ctx.closePath();
      ctx.fill();
      ctx.strokeStyle = 'rgba(8, 10, 14, 0.60)';
      ctx.lineWidth = 1.55;
      ctx.stroke();

      // Tactical belt & offset 3/4 buckle
      ctx.fillStyle = '#16181B';
      ctx.beginPath();
      ctx.roundRect(backX - 1.5, -5.5, (frontX - backX) + 3.0, 8.5, 2);
      ctx.fill();
      ctx.fillStyle = '#565C64';
      ctx.fillRect(5.5, -4.5, 8.5, 6.5);
    }

    _getChestPatchRect(upperH) {
      return { x: 2.0, y: -upperH + 17.0, w: 17.0, h: 10.5 };
    }

    _drawUpperTorso(ctx, p) {
      const s = this.style;
      const sw = this.props.shoulderW;
      const waistY = -30 * this.props.torsoH;
      const upperH = 60 * this.props.torsoH;
      const shLift = (p.shoulderLift || 0) * 0.38;
      const backShX = -22.5 * sw;
      const frontShX = 20.5 * sw;
      const backWstX = -17.0 * sw;
      const frontWstX = 15.8 * sw;

      // Anatomical tapered 3/4 torso with sculpted trapezius slope into collar (NO rectangular brick!)
      const coatGrad = ctx.createLinearGradient(backShX, -upperH, frontShX, 8);
      coatGrad.addColorStop(0.0, shadeHex(s.coat, 1.15));
      coatGrad.addColorStop(0.55, s.coat);
      coatGrad.addColorStop(1.0, shadeHex(s.coat, 0.66));
      ctx.fillStyle = coatGrad;
      ctx.beginPath();
      // Start at collar left -> trapezius -> outer near shoulder -> tapered waist -> forward chest -> trapezius -> collar right
      ctx.moveTo(-9.0, -upperH - 3.5 + shLift * 0.5);
      ctx.quadraticCurveTo(-18.0 * sw, -upperH + 1.0 + shLift, backShX, -upperH + 10.0 + shLift);
      ctx.bezierCurveTo(backShX - 1.5, -upperH + 26, backWstX - 1.5, -12, backWstX, 4);
      ctx.quadraticCurveTo(0, 8.5, frontWstX, 4);
      ctx.bezierCurveTo(frontWstX + 2.5, -14, frontShX + 2.0, -upperH + 28, frontShX, -upperH + 11.0 + shLift);
      ctx.quadraticCurveTo(16.0 * sw, -upperH + 1.5 + shLift, 9.5, -upperH - 3.0 + shLift * 0.5);
      ctx.closePath();
      ctx.fill();
      ctx.strokeStyle = 'rgba(8, 10, 14, 0.62)';
      ctx.lineWidth = 1.65;
      ctx.stroke();

      // Subtle 3/4 center placket / zipper line shifted forward (+4 px)
      ctx.strokeStyle = 'rgba(8, 10, 14, 0.25)';
      ctx.lineWidth = 1.2;
      ctx.beginPath();
      ctx.moveTo(4.5, -upperH + 6);
      ctx.lineTo(4.0, 5);
      ctx.stroke();

      // Sculpted collar around neck
      ctx.fillStyle = shadeHex(s.coat, 0.72);
      ctx.beginPath();
      ctx.moveTo(-10.5, -upperH - 3.5 + shLift * 0.4);
      ctx.lineTo(10.5, -upperH - 3.0 + shLift * 0.4);
      ctx.lineTo(8.5, -upperH + 7.5 + shLift * 0.4);
      ctx.lineTo(-8.5, -upperH + 7.5 + shLift * 0.4);
      ctx.closePath();
      ctx.fill();

      // Tailored 3/4 tactical plate carrier / vest + pouches + unobstructed chest patch!
      if (s.hasVest) {
        const vL = -16.5 * sw;
        const vR = 19.5 * sw;
        const vestGrad = ctx.createLinearGradient(vL, -upperH + 8, vR, 0);
        vestGrad.addColorStop(0.0, shadeHex(s.vest || '#252B26', 1.10));
        vestGrad.addColorStop(0.62, s.vest || '#252B26');
        vestGrad.addColorStop(1.0, shadeHex(s.vest || '#252B26', 0.70));
        ctx.fillStyle = vestGrad;
        ctx.beginPath();
        ctx.roundRect(vL, -upperH + 10 + shLift * 0.4, vR - vL, upperH - 12, 5);
        ctx.fill();
        ctx.strokeStyle = 'rgba(10, 12, 14, 0.65)';
        ctx.lineWidth = 1.4;
        ctx.stroke();

        // Shoulder vest straps
        ctx.fillStyle = shadeHex(s.vest || '#252B26', 0.86);
        ctx.fillRect(-13.5 * sw, -upperH + 1 + shLift * 0.5, 6.5, 11);
        ctx.fillRect(9.5 * sw, -upperH + 2 + shLift * 0.5, 6.5, 10);

        // MOLLE pouches along lower chest
        ctx.fillStyle = shadeHex(s.vest || '#252B26', 0.80);
        for (const px of [-9.5, 1.5, 11.5]) {
          ctx.beginPath();
          ctx.roundRect(px - 4.5, -upperH + 34, 9.5, 14, 2);
          ctx.fill();
          ctx.stroke();
        }

        // Chest Patch positioned cleanly on the forward 3/4 chest plate (NEVER covered by nearArm!)
        if (s.patchText) {
          const pr = this._getChestPatchRect(upperH);
          ctx.fillStyle = '#131614';
          ctx.fillRect(pr.x, pr.y, pr.w, pr.h);
          ctx.strokeStyle = s.patchColor || '#A89050';
          ctx.lineWidth = 1.0;
          ctx.strokeRect(pr.x, pr.y, pr.w, pr.h);
          ctx.fillStyle = s.patchColor || '#D4BA6A';
          ctx.font = 'bold 7.5px "JetBrains Mono", monospace';
          ctx.textAlign = 'center';
          ctx.fillText(s.patchText, pr.x + pr.w * 0.5, pr.y + 8.0);
        }
      }

      // Preserve exact pelvis-relative coordinate system for saved .model.json torso customLayers!
      ctx.save();
      ctx.translate(0, -waistY);
      this._drawCustomLayersForBone(ctx, 'torso', p.t);
      ctx.restore();
    }

    // ==================== Organic Limb + Hand + WeaponMount Renderers ====================
    _drawOrganicArmWithHand(ctx, shoulder, target, isNear, handPose, p, opts) {
      const o = opts || {};
      const s = this.style;
      const col = isNear ? s.coat : shadeHex(s.coat, 0.78);
      const dark = isNear ? 0.74 : 0.56;
      const armBone = isNear ? 'right_arm' : 'left_arm';
      const bendSign = isFiniteNum(o.bendSign) ? o.bendSign : 1; // +1 = anatomically valid human elbow!
      const ik = solveTwoBoneIK(shoulder, target, this.L_UPPER_ARM, this.L_FOREARM, bendSign);

      const geom = drawOrganicLimb(ctx, ik.p0, ik.elbow, ik.end, {
        color: col,
        darkFactor: dark,
        r0: isNear ? 9.4 : 8.6,
        r1: isNear ? 7.2 : 6.6,
        r2: isNear ? 5.2 : 4.8,
        deltoidCap: isNear,
        isLeg: false
      });

      // Strict bone-anchored arm attachments (armbands / patches) in exact upper-arm matrix!
      ctx.save();
      ctx.translate(ik.p0.x, ik.p0.y);
      ctx.rotate(geom.upperAngle);
      this._drawCustomLayersForBone(ctx, armBone, p.t);
      ctx.restore();

      const handAngle = isFiniteNum(o.handAngle) ? o.handAngle : (ik.lowerAngle + (o.handAngleOffset || 0));
      const skinCol = isNear ? s.skin : shadeHex(s.skin, 0.84);
      const propId = o.propId || 'none';

      if (!o.skipHand) {
        if (propId !== 'none') {
          // Two-pass grip: back palm -> held prop -> front fingers wrapped OVER prop handle!
          drawHand(ctx, ik.end, handAngle, 'grip', { skin: skinCol, pass: 'back' });
          ctx.save();
          ctx.translate(ik.end.x + Math.cos(handAngle) * 7.0, ik.end.y + Math.sin(handAngle) * 7.0);
          // Keep radio / folder / mic upright relative to torso while flashlight aligns with wrist
          const propRot = (propId === 'flashlight') ? handAngle : (o.propMode === 'near_ear' ? -0.18 : 0.06);
          ctx.rotate(propRot);
          this._drawHeldProp(ctx, propId, o.propMode, p.t);
          ctx.restore();
          drawHand(ctx, ik.end, handAngle, 'grip', { skin: skinCol, pass: 'front' });
        } else {
          drawHand(ctx, ik.end, handAngle, handPose || 'relaxed', { skin: skinCol, pass: o.handPass || 'both' });
        }
        if (isNear) {
          ctx.save();
          ctx.translate(ik.end.x, ik.end.y);
          ctx.rotate(handAngle);
          this._drawCustomLayersForBone(ctx, 'hand', p.t);
          ctx.restore();
        }
      }

      return {
        ik,
        handAngle,
        shoulderDrift: Math.hypot(ik.p0.x - shoulder.x, ik.p0.y - shoulder.y),
        handDrift: 0.0,
        elbowValid: (bendSign >= 0) ? (ik.cross <= 0.5) : (ik.cross >= -0.5)
      };
    }

    _drawOrganicLegWithBoot(ctx, hip, knee, ankle, isNear, rootMat, t, bootAngle) {
      const s = this.style;
      const col = isNear ? s.pants : shadeHex(s.pants, 0.76);
      const dark = isNear ? 0.74 : 0.54;
      const legBone = isNear ? 'right_leg' : 'left_leg';
      const calfBone = isNear ? 'right_calf' : 'left_calf';
      const curT = isFiniteNum(t) ? t : (this.pose ? this.pose.t : 0);

      const geom = drawOrganicLimb(ctx, hip, knee, ankle, {
        color: col,
        darkFactor: dark,
        r0: isNear ? 11.4 : 10.6,
        r1: isNear ? 8.2 : 7.6,
        r2: isNear ? 6.0 : 5.6,
        isLeg: true
      });

      // Strict bone-anchored thigh & calf attachments (right_calf bandage / tourniquet locked to shin matrix!)
      ctx.save();
      ctx.translate(hip.x, hip.y);
      ctx.rotate(geom.upperAngle);
      this._drawCustomLayersForBone(ctx, legBone, curT);
      ctx.restore();

      ctx.save();
      ctx.translate(knee.x, knee.y);
      ctx.rotate(geom.lowerAngle);
      this._drawCustomLayersForBone(ctx, calfBone, curT);
      ctx.restore();

      // Sculpted tactical boot (sole bottom strictly at ankle.y + 12 === 0 when grounded!)
      ctx.save();
      ctx.translate(ankle.x, ankle.y);
      if (isFiniteNum(bootAngle)) ctx.rotate(bootAngle);
      const bGrad = ctx.createLinearGradient(-8, -3, 18, 12);
      bGrad.addColorStop(0, shadeHex(s.boots || '#191A1B', 1.25));
      bGrad.addColorStop(0.65, s.boots || '#191A1B');
      bGrad.addColorStop(1, '#0C0D0E');
      ctx.fillStyle = bGrad;
      ctx.strokeStyle = '#090A0B';
      ctx.lineWidth = 1.4;
      ctx.beginPath();
      ctx.moveTo(-7.5, -3);
      ctx.lineTo(7.5, -3);
      ctx.quadraticCurveTo(13, 1, 18.5, 4.5);
      ctx.quadraticCurveTo(21, 7.5, 19.5, 12);
      ctx.lineTo(-8.5, 12);
      ctx.quadraticCurveTo(-9.5, 4, -7.5, -3);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      // Boot sole ridge
      ctx.fillStyle = '#0A0B0D';
      ctx.fillRect(-8.5, 9.2, 28, 2.8);
      ctx.restore();

      if (rootMat) {
        const legM = Mat2D.rotate(Mat2D.translate(rootMat, hip.x, hip.y), geom.upperAngle);
        const calfM = Mat2D.rotate(Mat2D.translate(rootMat, knee.x, knee.y), geom.lowerAngle);
        const legMid = Mat2D.apply(legM, 0, geom.L1 * 0.5);
        const calfMid = Mat2D.apply(calfM, 0, geom.L2 * 0.5);
        this._boneWorld[legBone] = { x: legMid.x, y: legMid.y, angle: Mat2D.angle(legM) };
        this._boneWorld[calfBone] = { x: calfMid.x, y: calfMid.y, angle: Mat2D.angle(calfM) };
      }

      const cross = (knee.x - hip.x) * (ankle.y - knee.y) - (knee.y - hip.y) * (ankle.x - knee.x);
      return { cross, kneeValid: cross >= -0.5 };
    }

    _drawGroundedLegIK(ctx, hipX, pelvisY, ankleX, ankleY, isNear, rootMat, t) {
      const hip = { x: hipX, y: pelvisY };
      const ankle = { x: ankleX, y: ankleY };
      const ik = solveTwoBoneIK(hip, ankle, this.L_THIGH, this.L_SHIN, -1); // -1 = knee bends forward!
      return this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, isNear, rootMat, t, 0);
    }

    _computeWeaponMountLocal(wp, nearShoulder, p) {
      const isAiming = (p.weaponMode === 'aim');
      const baseAngle = isAiming ? (p.aimAngle || 0.0) : 0.44;
      const recoilPitch = -(p.recoilKick || 0) * 0.11;
      const recoilBack = (p.recoilKick || 0) * 7.8;
      const wAng = baseAngle + recoilPitch;

      // Buttstock rests firmly into the near/forward shoulder pocket!
      const pocketX = nearShoulder.x + (isAiming ? 22 : 26);
      const pocketY = nearShoulder.y + (isAiming ? 7 : 22);
      const cosA = Math.cos(wAng), sinA = Math.sin(wAng);

      const ox = pocketX - (wp.stockAnchor.x * cosA - wp.stockAnchor.y * sinA) - cosA * recoilBack;
      const oy = pocketY - (wp.stockAnchor.x * sinA + wp.stockAnchor.y * cosA) - sinA * recoilBack;

      const toTorso = (pt) => ({
        x: ox + pt.x * cosA - pt.y * sinA,
        y: oy + pt.x * sinA + pt.y * cosA
      });

      return {
        ox, oy, angle: wAng,
        stock: toTorso(wp.stockAnchor),
        grip: toTorso(wp.gripAnchor),
        handguard: toTorso(wp.handguardAnchor),
        eject: toTorso(wp.ejectAnchor),
        muzzle: toTorso(wp.muzzleAnchor)
      };
    }

    _drawWeaponModel(ctx, wp, mount, p) {
      ctx.save();
      ctx.translate(mount.ox, mount.oy);
      ctx.rotate(mount.angle);

      const furn = wp.furnitureColor || '#5E3C25';
      const rec = wp.receiverColor || '#24272B';
      const bar = wp.barrelColor || '#1B1D20';
      const mag = wp.magColor || '#382C26';

      if (wp.type === 'pistol') {
        ctx.fillStyle = rec;
        ctx.strokeStyle = '#0D0E10';
        ctx.lineWidth = 1.2;
        ctx.beginPath(); ctx.roundRect(-6, -7, 30, 8, 2); ctx.fill(); ctx.stroke();
        ctx.fillStyle = furn;
        ctx.beginPath(); ctx.roundRect(-5, 0, 10, 14, 2); ctx.fill(); ctx.stroke();
      } else {
        ctx.fillStyle = furn;
        ctx.strokeStyle = '#111214';
        ctx.lineWidth = 1.35;
        ctx.beginPath();
        ctx.moveTo(wp.stockAnchor.x - 2, -5);
        ctx.lineTo(-10, -4);
        ctx.lineTo(-10, 5);
        ctx.lineTo(wp.stockAnchor.x - 2, 11);
        ctx.closePath();
        ctx.fill(); ctx.stroke();

        ctx.fillStyle = mag;
        ctx.beginPath();
        if (wp.type === 'm4') {
          ctx.roundRect(10, 4, 10, 24, 2);
        } else {
          ctx.moveTo(10, 4); ctx.lineTo(20, 4);
          ctx.quadraticCurveTo(26, 17, 29, 28);
          ctx.lineTo(19, 30);
          ctx.quadraticCurveTo(15, 19, 10, 4);
          ctx.closePath();
        }
        ctx.fill(); ctx.stroke();

        ctx.fillStyle = furn;
        ctx.beginPath();
        ctx.moveTo(-7, 4); ctx.lineTo(1, 4); ctx.lineTo(-2, 19); ctx.lineTo(-10, 18);
        ctx.closePath();
        ctx.fill(); ctx.stroke();

        ctx.fillStyle = rec;
        ctx.beginPath(); ctx.roundRect(-12, -7, 32, 12, 2); ctx.fill(); ctx.stroke();
        ctx.fillStyle = '#3C424A';
        ctx.fillRect(wp.ejectAnchor.x - 4, wp.ejectAnchor.y - 1, 9, 3);

        ctx.fillStyle = furn;
        ctx.beginPath(); ctx.roundRect(18, -5, 24, 10, 2); ctx.fill(); ctx.stroke();

        ctx.fillStyle = bar;
        ctx.fillRect(42, -5, Math.max(10, wp.muzzleAnchor.x - 45), 4.2);
        ctx.fillRect(36, -8, 15, 3);
        ctx.fillRect(wp.muzzleAnchor.x - 10, -11, 2.8, 7);
        ctx.fillStyle = '#141619';
        ctx.fillRect(wp.muzzleAnchor.x - 5, -6, 6, 6);
      }

      const shots = Array.isArray(p.activeShots) ? p.activeShots : [];
      for (const sh of shots) {
        const dt = sh.dt;
        if (dt >= 0 && dt < 0.055) {
          const fl = 1.0 - (dt / 0.055);
          ctx.save();
          ctx.translate(wp.muzzleAnchor.x, wp.muzzleAnchor.y);
          const glow = ctx.createRadialGradient(4, 0, 2, 8, 0, 34 * fl + 8);
          glow.addColorStop(0, `rgba(255, 252, 220, ${(0.95 * fl).toFixed(2)})`);
          glow.addColorStop(0.35, `rgba(255, 192, 74, ${(0.72 * fl).toFixed(2)})`);
          glow.addColorStop(1, 'rgba(255, 120, 20, 0)');
          ctx.fillStyle = glow;
          ctx.beginPath(); ctx.arc(8, 0, 34 * fl + 8, 0, Math.PI * 2); ctx.fill();
          ctx.fillStyle = `rgba(255, 245, 195, ${(0.95 * fl).toFixed(2)})`;
          ctx.beginPath();
          ctx.moveTo(0, -3); ctx.lineTo(28 * fl + 10, 0); ctx.lineTo(0, 3);
          ctx.lineTo(10 * fl + 4, 11 * fl + 2); ctx.lineTo(-1, 2); ctx.lineTo(10 * fl + 4, -(11 * fl + 2));
          ctx.closePath(); ctx.fill();
          ctx.restore();
        }
        if (dt >= 0 && dt < 0.085) {
          const u = dt / 0.085;
          const x0 = wp.muzzleAnchor.x + 12 + u * 540;
          const len = 72 * (1.0 - 0.35 * u);
          ctx.save();
          const trGrad = ctx.createLinearGradient(x0, wp.muzzleAnchor.y, x0 + len, wp.muzzleAnchor.y);
          trGrad.addColorStop(0, 'rgba(255, 210, 120, 0)');
          trGrad.addColorStop(0.7, 'rgba(255, 232, 160, 0.85)');
          trGrad.addColorStop(1, 'rgba(255, 255, 230, 0.98)');
          ctx.strokeStyle = trGrad;
          ctx.lineWidth = 2.6; ctx.lineCap = 'round';
          ctx.beginPath(); ctx.moveTo(x0, wp.muzzleAnchor.y); ctx.lineTo(x0 + len, wp.muzzleAnchor.y); ctx.stroke();
          ctx.restore();
        }
        if (dt >= 0 && dt < 0.55) {
          const h = DeterministicRNG.hash01(sh.idx * 79 + this.seed);
          const cx = wp.ejectAnchor.x + (-22 - h * 26) * dt;
          const cy = wp.ejectAnchor.y + (-110 - h * 45) * dt + 260 * dt * dt;
          const alpha = clamp(1.0 - (dt / 0.55), 0, 1);
          ctx.save();
          ctx.translate(cx, cy); ctx.rotate(dt * (14 + h * 10));
          ctx.fillStyle = `rgba(224, 186, 86, ${alpha.toFixed(2)})`;
          ctx.strokeStyle = `rgba(92, 68, 22, ${alpha.toFixed(2)})`;
          ctx.lineWidth = 0.8;
          ctx.fillRect(-3.2, -1.3, 6.4, 2.6); ctx.strokeRect(-3.2, -1.3, 6.4, 2.6);
          ctx.restore();
        }
      }
      ctx.restore();
    }

    _renderDroppedWeapon(ctx, wp, dropSpec, t) {
      const dt = Math.max(0, t - (dropSpec.time || 0));
      const g = 1150;
      const vx0 = isFiniteNum(dropSpec.vx) ? dropSpec.vx : 62;
      const vy0 = isFiniteNum(dropSpec.vy) ? dropSpec.vy : -58;
      const e = clamp(isFiniteNum(dropSpec.bounce) ? dropSpec.bounce : 0.28, 0.05, 0.6);
      const startX = 34, startY = -156, groundY = -6;
      const disc = vy0 * vy0 + 2 * g * Math.max(1, groundY - startY);
      const tHit = (-vy0 + Math.sqrt(disc)) / g;
      const vyHit = vy0 + g * tHit;
      const vyBounce = -vyHit * e;
      const tBounceDur = Math.max(0.06, -2 * vyBounce / g);
      const tRest = tHit + tBounceDur;

      let lx, ly, rot;
      if (dt < tHit) {
        lx = startX + vx0 * dt;
        ly = startY + vy0 * dt + 0.5 * g * dt * dt;
        rot = 0.42 + (dt / Math.max(tHit, 0.01)) * 0.95;
      } else if (dt < tRest) {
        const bDt = dt - tHit;
        lx = startX + vx0 * tHit + vx0 * 0.42 * bDt;
        ly = Math.min(groundY, groundY + vyBounce * bDt + 0.5 * g * bDt * bDt);
        rot = lerp(1.37, 0.04, smoothstep(0, tBounceDur, bDt));
      } else {
        lx = startX + vx0 * tHit + vx0 * 0.42 * tBounceDur;
        ly = groundY;
        rot = 0.04;
      }
      const heightRatio = clamp(1.0 - Math.abs(groundY - ly) / 160, 0.25, 1.0);
      ctx.save();
      ctx.fillStyle = `rgba(0, 0, 0, ${(0.42 * heightRatio).toFixed(2)})`;
      ctx.beginPath(); ctx.ellipse(lx + 16, 1, 44 * heightRatio, 6.5 * heightRatio, 0, 0, Math.PI * 2); ctx.fill();
      ctx.restore();
      this._drawWeaponModel(ctx, wp, { ox: lx, oy: ly, angle: rot }, { activeShots: [] });
      return { ox: lx, oy: ly, angle: rot };
    }

    // ==================== Unified Strict Z-Order Full-Body Composer ====================
    // Exact Z-order at BOTH facing = +1 and facing = -1:
    //   farArm -> farLeg -> pelvis -> upperTorso + vest + chestPatch -> nearLeg -> neck + head + headgear -> (weapon) -> nearArm -> heldItem
    _renderRigCore(ctx, p, opts, rootMat, pelvisX, pelvisY, legDrawFn, customArmIK) {
      const sw = this.props.shoulderW;
      const waistY = -30 * this.props.torsoH;
      const upperH = 60 * this.props.torsoH;
      const hipLean = p.spineLean * 0.16;
      const waistBend = p.spineLean * 0.88;
      const breathShiftY = p.breath * 0.38;
      const shLift = (p.shoulderLift || 0) * 0.40;
      const twist = p.torsoTwist || 0;

      // Exact 3/4 shoulder sockets anchored to the REAL outer shoulder edges of the torso (0 px gap!)
      const nearShoulder = { x: -20.5 * sw + twist * 0.4, y: -upperH + 11.0 + breathShiftY + shLift };
      const farShoulder  = { x: +18.5 * sw - twist * 0.4, y: -upperH + 12.0 + breathShiftY + shLift };
      const headLocalX = 3.5 + twist * 0.25;
      const headLocalY = -upperH - 12.0 + p.breath * 0.48 + shLift * 0.65;

      const pelMat = Mat2D.translate(rootMat, pelvisX, pelvisY);
      const hipMat = Mat2D.rotate(pelMat, hipLean);
      const upperMat = Mat2D.rotate(Mat2D.translate(hipMat, 0, waistY), waistBend);

      const holdWeapon = !!(this.weapon && !p.isWeaponDropped && p.weaponMode !== 'none' && !customArmIK);
      const wpMount = holdWeapon ? this._computeWeaponMountLocal(this.weapon, nearShoulder, p) : null;

      // Resolve arm wrist targets in upper-torso local space
      let nearTarget = { x: p.nearWristX, y: p.nearWristY };
      let farTarget  = { x: p.farWristX,  y: p.farWristY };
      let nearPose = p.nearHandPose || 'relaxed';
      let farPose  = p.farHandPose || 'relaxed';
      let nearHandAngle = null, farHandAngle = null;
      let nearBendSign = isFiniteNum(p.nearBendSign) ? p.nearBendSign : 1;
      let farBendSign = isFiniteNum(p.farBendSign) ? p.farBendSign : 1;

      if (customArmIK) {
        if (customArmIK.near) {
          nearTarget = { x: customArmIK.near.x, y: customArmIK.near.y };
          if (customArmIK.near.pose) nearPose = customArmIK.near.pose;
          if (isFiniteNum(customArmIK.near.bendSign)) nearBendSign = customArmIK.near.bendSign;
        }
        if (customArmIK.far) {
          farTarget = { x: customArmIK.far.x, y: customArmIK.far.y };
          if (customArmIK.far.pose) farPose = customArmIK.far.pose;
          if (isFiniteNum(customArmIK.far.bendSign)) farBendSign = customArmIK.far.bendSign;
        }
      } else if (holdWeapon && wpMount) {
        nearTarget = wpMount.grip;
        farTarget = wpMount.handguard;
        nearPose = 'grip';
        farPose = 'grip';
      } else if (p.pointTarget) {
        // Resolve world pointAt target cleanly via Mat2D.invert(upperMat) with anti-chest-patch clearance!
        const wPt = this._resolveWorldPoint(p.pointTarget);
        if (wPt) {
          const invUpper = Mat2D.invert(upperMat);
          const localPt = Mat2D.apply(invUpper, wPt.x, wPt.y);
          const pHand = (p.pointOpts && p.pointOpts.hand === 'near') ? 'near' : 'far';
          const pAlpha = isFiniteNum(p.pointBlendAlpha) ? p.pointBlendAlpha : 1.0;
          const sock = pHand === 'near' ? nearShoulder : farShoulder;
          const dx = localPt.x - sock.x, dy = localPt.y - sock.y;
          const dist = Math.max(1, Math.hypot(dx, dy));
          // Straight authoritative rigid arm pointing (~158-170 deg open elbow, ZERO boomerang curve!)
          const maxPtReach = (this.L_UPPER_ARM + this.L_FOREARM) * 0.985;
          const r = clamp(dist * 0.95, (this.L_UPPER_ARM + this.L_FOREARM) * 0.94, maxPtReach);
          let ptTarget = { x: sock.x + (dx / dist) * r, y: sock.y + (dy / dist) * r };
          // Auto anti-clipping: if pointing forward with 'near' arm across the chest patch, cleanly route wrist below patch clearance line!
          if (pHand === 'near') {
            const pr = this._getChestPatchRect(upperH);
            const testIK = solveTwoBoneIK(nearShoulder, ptTarget, this.L_UPPER_ARM, this.L_FOREARM, 1);
            if (segIntersectsRect(nearShoulder.x, nearShoulder.y, testIK.elbow.x, testIK.elbow.y, pr.x, pr.y, pr.w, pr.h) ||
                segIntersectsRect(testIK.elbow.x, testIK.elbow.y, testIK.end.x, testIK.end.y, pr.x, pr.y, pr.w, pr.h)) {
              // Ensure upper-arm & forearm pass cleanly below the chest patch bottom corner (pr.x, pr.y + pr.h)
              const minSlope = ((pr.y + pr.h + 4) - nearShoulder.y) / Math.max(4, pr.x - nearShoulder.x);
              const clearY = nearShoulder.y + minSlope * Math.max(0, ptTarget.x - nearShoulder.x);
              ptTarget.y = Math.max(ptTarget.y, clearY, pr.y + pr.h + 14);
            }
            nearTarget = { x: lerp(nearTarget.x, ptTarget.x, pAlpha), y: lerp(nearTarget.y, ptTarget.y, pAlpha) };
            nearPose = pAlpha > 0.35 ? 'point' : nearPose;
            nearHandAngle = Math.atan2(localPt.y - nearTarget.y, localPt.x - nearTarget.x);
            // Keep non-pointing far arm relaxed down-side so pointing arm silhouette reads crisply!
            farTarget = { x: lerp(farTarget.x, 22.0, pAlpha * 0.75), y: lerp(farTarget.y, 26.0, pAlpha * 0.75) };
            if (pAlpha > 0.35) farPose = 'relaxed';
          } else {
            farTarget = { x: lerp(farTarget.x, ptTarget.x, pAlpha), y: lerp(farTarget.y, ptTarget.y, pAlpha) };
            farPose = pAlpha > 0.35 ? 'point' : farPose;
            farHandAngle = Math.atan2(localPt.y - farTarget.y, localPt.x - farTarget.x);
            nearTarget = { x: lerp(nearTarget.x, -17.5, pAlpha * 0.75), y: lerp(nearTarget.y, 30.0, pAlpha * 0.75) };
            if (pAlpha > 0.35) nearPose = 'relaxed';
          }
        }
      }

      const farPropId  = (!holdWeapon && !customArmIK && p.propHand === 'far')  ? p.propId : 'none';
      const nearPropId = (!holdWeapon && !customArmIK && p.propHand === 'near') ? p.propId : 'none';

      // ---------- LAYER 1: farArm (strictly BEHIND farLeg & torso!) ----------
      let farArmRes;
      ctx.save();
      ctx.translate(pelvisX, pelvisY);
      ctx.rotate(hipLean);
      ctx.translate(0, waistY);
      ctx.rotate(waistBend);
      farArmRes = this._drawOrganicArmWithHand(ctx, farShoulder, farTarget, false, farPose, p, {
        bendSign: farBendSign,
        skipHand: holdWeapon, // when holding weapon, draw far grip fingers OVER handguard in Layer 7!
        handAngle: farHandAngle,
        handAngleOffset: p.farHandAngOffset || 0,
        propId: farPropId,
        propMode: p.propMode
      });
      ctx.restore();

      // ---------- LAYER 2: farLeg ----------
      const farLegRes = legDrawFn('far');

      // ---------- LAYER 3 & 4: pelvis -> upperTorso + vest + chestPatch ----------
      ctx.save();
      ctx.translate(pelvisX, pelvisY);
      ctx.rotate(hipLean);
      this._drawPelvisWaist(ctx);
      ctx.translate(0, waistY);
      ctx.rotate(waistBend);
      ctx.save();
      ctx.translate(0, p.breath * 0.32);
      ctx.scale(1.0 + (p.breathChestExpand || 0) * 0.04, 1.0);
      this._drawUpperTorso(ctx, p);
      ctx.restore();
      ctx.restore();

      // ---------- LAYER 5: nearLeg ----------
      const nearLegRes = legDrawFn('near');

      // ---------- LAYER 6: neck + head + headgear ----------
      ctx.save();
      ctx.translate(pelvisX, pelvisY);
      ctx.rotate(hipLean);
      ctx.translate(0, waistY);
      ctx.rotate(waistBend);

      ctx.save();
      ctx.translate(headLocalX, headLocalY);
      ctx.rotate(p.headTilt);
      this._drawHead(ctx, p, opts);
      ctx.restore();

      // ---------- LAYER 7 (WeaponMount if active): weapon + far grip fingers OVER handguard ----------
      if (holdWeapon && wpMount) {
        this._drawWeaponModel(ctx, this.weapon, wpMount, p);
        drawHand(ctx, wpMount.handguard, wpMount.angle, 'grip', {
          skin: shadeHex(this.style.skin, 0.84),
          pass: 'front'
        });
        const wpMat = Mat2D.rotate(Mat2D.translate(upperMat, wpMount.ox, wpMount.oy), wpMount.angle);
        const muzW = Mat2D.apply(wpMat, this.weapon.muzzleAnchor.x, this.weapon.muzzleAnchor.y);
        const ejW = Mat2D.apply(wpMat, this.weapon.ejectAnchor.x, this.weapon.ejectAnchor.y);
        const dirPt = Mat2D.apply(wpMat, this.weapon.muzzleAnchor.x + 20, this.weapon.muzzleAnchor.y);
        const worldBarrelAng = Math.atan2(dirPt.y - muzW.y, dirPt.x - muzW.x);
        this._weaponWorld = {
          active: true, dropped: false,
          muzzle: { x: muzW.x, y: muzW.y, angle: worldBarrelAng },
          eject: { x: ejW.x, y: ejW.y, angle: worldBarrelAng }
        };
      }

      // ---------- LAYER 8 & 9: nearArm -> heldItem (2-pass grip over prop!) ----------
      const nearArmRes = this._drawOrganicArmWithHand(ctx, nearShoulder, nearTarget, true, nearPose, p, {
        bendSign: nearBendSign,
        handAngle: holdWeapon ? wpMount.angle : nearHandAngle,
        handAngleOffset: p.nearHandAngOffset || 0,
        propId: nearPropId,
        propMode: p.propMode,
        handPass: holdWeapon ? 'both' : 'both'
      });

      ctx.restore();

      // ---------- World Bone Telemetry & Mathematical Anatomy QA Linter ----------
      const headW = Mat2D.apply(upperMat, headLocalX, headLocalY);
      const torsoW = Mat2D.apply(upperMat, 0, -upperH * 0.5);
      const farArmMidW = Mat2D.apply(upperMat, farArmRes.ik.elbow.x, farArmRes.ik.elbow.y);
      const nearArmMidW = Mat2D.apply(upperMat, nearArmRes.ik.elbow.x, nearArmRes.ik.elbow.y);
      this._boneWorld.head = { x: headW.x, y: headW.y, angle: Mat2D.angle(upperMat) + p.headTilt };
      this._boneWorld.torso = { x: torsoW.x, y: torsoW.y, angle: Mat2D.angle(upperMat) };
      this._boneWorld.left_arm = { x: farArmMidW.x, y: farArmMidW.y, angle: Mat2D.angle(upperMat) };
      this._boneWorld.right_arm = { x: nearArmMidW.x, y: nearArmMidW.y, angle: Mat2D.angle(upperMat) };

      // Anatomy checks
      const shDrift = Math.max(nearArmRes.shoulderDrift, farArmRes.shoulderDrift);
      const handDrift = Math.max(nearArmRes.handDrift, farArmRes.handDrift);
      const elbowValid = !!(nearArmRes.elbowValid && farArmRes.elbowValid);
      const kneeValid = !!(farLegRes.kneeValid && nearLegRes.kneeValid);
      let patchClip = false;
      if (p.checkChestClear && this.style.hasVest && this.style.patchText) {
        const pr = this._getChestPatchRect(upperH);
        const nik = nearArmRes.ik;
        patchClip = segIntersectsRect(nik.p0.x, nik.p0.y, nik.elbow.x, nik.elbow.y, pr.x, pr.y, pr.w, pr.h) ||
                    segIntersectsRect(nik.elbow.x, nik.elbow.y, nik.end.x, nik.end.y, pr.x, pr.y, pr.w, pr.h);
      }
      const smilingInCombat = !!((p.sceneMood === 'combat' || p.sceneMood === 'tense') && p.effEmotion === 'happy' && !(p.actionOpts && p.actionOpts.allowSmile));
      const errs = [];
      if (shDrift > 0.5) errs.push(`shoulderAttachDrift=${shDrift.toFixed(2)}px`);
      if (handDrift > 0.5) errs.push(`handDetachDrift=${handDrift.toFixed(2)}px`);
      if (!elbowValid) errs.push('elbowBendSignInvalid');
      if (!kneeValid) errs.push('kneeBendSignInvalid');
      if (patchClip) errs.push('armCoversChestPatch');
      if (smilingInCombat) errs.push('stuckSmileInCombat');
      this._anatomy = {
        errors: errs,
        shoulderAttachDriftPx: Number(shDrift.toFixed(3)),
        handDetachDriftPx: Number(handDrift.toFixed(3)),
        elbowBendValid: elbowValid,
        kneeBendValid: kneeValid,
        armCoversChestPatch: patchClip,
        smilingInCombat
      };

      return { headW, upperMat, totalTorsoAng: hipLean + waistBend };
    }

    // ==================== Special Multi-Stage Physical Actions (Upgraded to Organic v2 Limbs!) ====================
    _renderPushupEntry(ctx, p, opts) {
      const s = this.style;
      const u = clamp(p.pushupEntryU, 0, 1);
      let pelX, pelY, shX, shY, handX, handY, footX;
      if (u < 0.38) {
        const k = smoothstep(0.0, 0.38, u);
        footX = 0; pelX = lerp(0, -26, k); pelY = lerp(-132, -62, k);
        shX = lerp(0, 22, k); shY = lerp(-218, -122, k);
        handX = lerp(8, 54, k); handY = lerp(-108, -22, k);
      } else if (u < 0.70) {
        const k = smoothstep(0.38, 0.70, u);
        footX = lerp(0, -52, k); pelX = lerp(-26, -34, k); pelY = lerp(-62, -48, k);
        shX = lerp(22, 34, k); shY = lerp(-122, -82, k);
        handX = lerp(54, 58, k); handY = lerp(-22, -4, k);
      } else {
        const k = smoothstep(0.70, 1.0, u);
        footX = lerp(-52, -114, k); pelX = lerp(-34, -36, k); pelY = lerp(-48, -46, k);
        shX = lerp(34, 36, k); shY = lerp(-82, -78, k);
        handX = 58; handY = -4;
      }

      const shRx = lerp(58, 128, u), shCx = lerp(0, -10, u);
      const shGrad = ctx.createRadialGradient(shCx, 2, 12, shCx, 2, shRx);
      shGrad.addColorStop(0, 'rgba(0,0,0,0.55)'); shGrad.addColorStop(1, 'rgba(0,0,0,0)');
      ctx.fillStyle = shGrad;
      ctx.beginPath(); ctx.ellipse(shCx, 2, shRx, 14, 0, 0, Math.PI * 2); ctx.fill();

      const drawEntryArm = (isNear) => {
        const sh = { x: shX + (isNear ? -2 : 4), y: shY + (isNear ? 2 : -2) };
        const hd = { x: handX + (isNear ? 2 : -6), y: handY };
        const ik = solveTwoBoneIK(sh, hd, this.L_UPPER_ARM, this.L_FOREARM, 1);
        drawOrganicLimb(ctx, ik.p0, ik.elbow, ik.end, { color: isNear ? s.coat : shadeHex(s.coat, 0.76), r0: 8.8, r1: 6.8, r2: 5.0 });
        drawHand(ctx, ik.end, 0.0, 'open', { skin: isNear ? s.skin : shadeHex(s.skin, 0.82) });
      };
      const drawEntryLeg = (isNear) => {
        const half = lerp(12, 5, u);
        const hip = { x: pelX, y: pelY };
        const ank = { x: footX + (isNear ? -half : half), y: -12 };
        const ik = solveTwoBoneIK(hip, ank, this.L_THIGH, this.L_SHIN, -1);
        this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, isNear, null, p.t, 0);
      };

      drawEntryArm(false);
      drawEntryLeg(false);

      const torsoAng = Math.atan2(shY - pelY, shX - pelX);
      const torsoLen = Math.hypot(shX - pelX, shY - pelY);
      const torsoThick = lerp(42, 34, u);
      ctx.save();
      ctx.translate(pelX, pelY);
      ctx.rotate(torsoAng);
      ctx.fillStyle = s.coat;
      ctx.beginPath(); ctx.roundRect(-8, -torsoThick * 0.5, torsoLen + 14, torsoThick, 10); ctx.fill();
      ctx.strokeStyle = 'rgba(8,10,12,0.6)'; ctx.lineWidth = 1.6; ctx.stroke();
      if (s.hasVest) {
        ctx.fillStyle = s.vest || '#252B26';
        ctx.beginPath(); ctx.roundRect(torsoLen * 0.16, -(torsoThick * 0.5 + 1.5), torsoLen * 0.66, torsoThick + 3, 6);
        ctx.fill(); ctx.stroke();
      }
      ctx.restore();

      const headAhead = lerp(16, 20, u), headPerp = -7 * u;
      const headX = shX + Math.cos(torsoAng) * headAhead - Math.sin(torsoAng) * headPerp;
      const headY = shY + Math.sin(torsoAng) * headAhead + Math.cos(torsoAng) * headPerp;
      ctx.save();
      ctx.translate(headX, headY);
      ctx.rotate(lerp(0.02, 0.52, u) + p.headTilt);
      this._drawHead(ctx, p, opts);
      ctx.restore();

      drawEntryLeg(true);
      drawEntryArm(true);

      const sc = this.scale * this.props.heightScale;
      this._telemetry = {
        rootX: this.x, rootY: this.y,
        headX: this.x + this.facing * headX * sc, headY: this.y + headY * sc,
        headAngleDeg: (p.headTilt || 0) * 57.2958,
        footLY: this.y, footRY: this.y,
        handAnchorX: u >= 0.70 ? (this.x + this.facing * handX * sc) : null,
        handAnchorY: u >= 0.70 ? this.y : null,
        isGrounded: false
      };
      this._anatomy = { errors: [], shoulderAttachDriftPx: 0, handDetachDriftPx: 0, elbowBendValid: true, kneeBendValid: true, armCoversChestPatch: false };
    }

    _renderPushupPose(ctx, p, opts) {
      if (p.pushupEntryU < 0.999) {
        this._renderPushupEntry(ctx, p, opts);
        return;
      }
      const s = this.style;
      const depth = p.pushupDepth, fat = p.fatigueLevel;
      const shGrad = ctx.createRadialGradient(-10, 2, 15, -10, 2, 138);
      shGrad.addColorStop(0, 'rgba(0,0,0,0.58)'); shGrad.addColorStop(1, 'rgba(0,0,0,0)');
      ctx.fillStyle = shGrad;
      ctx.beginPath(); ctx.ellipse(-10, 2, 130, 15, 0, 0, Math.PI * 2); ctx.fill();

      const plankAngle = -lerp(0.45, 0.14, depth);
      const hipSag = fat * 5.0 * (0.35 + 0.65 * depth);
      const chestExpand = (p.breathChestExpand || 0) * 3.2;

      ctx.save();
      ctx.translate(-114, 0);
      const shoulderLocalX = Math.cos(plankAngle) * 166;
      const shoulderLocalY = Math.sin(plankAngle) * 166 - 6;
      const handGroundX = 172, handGroundY = -4;

      const drawPlankArm = (isNear) => {
        const sh = { x: shoulderLocalX + (isNear ? 2 : -4), y: shoulderLocalY + (isNear ? 2 : -2) };
        const hd = { x: handGroundX + (isNear ? 2 : -6), y: handGroundY };
        const ik = solveTwoBoneIK(sh, hd, this.L_UPPER_ARM, this.L_FOREARM, 1);
        drawOrganicLimb(ctx, ik.p0, ik.elbow, ik.end, { color: isNear ? s.coat : shadeHex(s.coat, 0.74), r0: 8.6, r1: 6.6, r2: 4.8 });
        drawHand(ctx, ik.end, 0.0, 'open', { skin: isNear ? s.skin : shadeHex(s.skin, 0.80) });
      };

      drawPlankArm(false);
      // Boot toes planted rigidly at (0, 0)
      ctx.fillStyle = s.boots || '#191A1B';
      ctx.beginPath(); ctx.roundRect(-10, -24, 17, 25, 4); ctx.fill();
      ctx.strokeStyle = '#090A0B'; ctx.lineWidth = 1.3; ctx.stroke();

      ctx.save();
      ctx.translate(0, -8);
      ctx.rotate(plankAngle);
      ctx.fillStyle = s.pants;
      ctx.beginPath(); ctx.roundRect(0, -13 + hipSag * 0.35, 92, 22, 8); ctx.fill();
      ctx.strokeStyle = 'rgba(8,10,12,0.55)'; ctx.lineWidth = 1.6; ctx.stroke();
      ctx.fillStyle = s.coat;
      ctx.beginPath(); ctx.roundRect(84, -19 + hipSag * 0.4 - chestExpand * 0.5, 92, 34 + chestExpand, 10); ctx.fill(); ctx.stroke();
      if (s.hasVest) {
        ctx.fillStyle = s.vest || '#252B26';
        ctx.beginPath(); ctx.roundRect(100, -21 + hipSag * 0.4 - chestExpand * 0.35, 58, 36 + chestExpand * 0.7, 6); ctx.fill(); ctx.stroke();
      }
      ctx.save();
      ctx.translate(186, -8);
      ctx.rotate(-plankAngle * 0.55 + 0.30 + p.headTilt);
      this._drawHead(ctx, p, opts);
      ctx.restore();
      ctx.restore();

      drawPlankArm(true);
      ctx.restore();

      const sc = this.scale * this.props.heightScale;
      const headLocalX = -114 + Math.cos(plankAngle) * 186;
      const headLocalY = -8 + Math.sin(plankAngle) * 186;
      this._telemetry = {
        rootX: this.x, rootY: this.y,
        headX: this.x + this.facing * headLocalX * sc, headY: this.y + headLocalY * sc,
        headAngleDeg: (p.headTilt || 0) * 57.2958,
        footLY: this.y, footRY: this.y,
        handAnchorX: this.x + this.facing * (-114 + handGroundX) * sc,
        handAnchorY: this.y,
        isGrounded: true
      };
      this._anatomy = { errors: [], shoulderAttachDriftPx: 0, handDetachDriftPx: 0, elbowBendValid: true, kneeBendValid: true, armCoversChestPatch: false };
    }

    _renderSitWoundedPose(ctx, p, opts, rootMat, worldRootX, worldRootY, sc) {
      const u = clamp(p.modeU, 0, 1);
      const shRx = lerp(58, 88, u);
      const shGrad = ctx.createRadialGradient(14 * u, 3, 10, 14 * u, 3, shRx);
      shGrad.addColorStop(0, 'rgba(0,0,0,0.56)'); shGrad.addColorStop(1, 'rgba(0,0,0,0)');
      ctx.fillStyle = shGrad;
      ctx.beginPath(); ctx.ellipse(14 * u, 3, shRx, 14, 0, 0, Math.PI * 2); ctx.fill();

      const pelvisX = lerp(0, -10, u);
      const pelvisY = lerp(-132, -20, u);
      const sitPose = Object.assign({}, p, { spineLean: lerp(0, -0.16, u), checkChestClear: false });

      const legDrawFn = (side) => {
        if (side === 'far') {
          const hip = { x: pelvisX + 8, y: pelvisY };
          const ank = { x: lerp(12, 26, u), y: -12 };
          const ik = solveTwoBoneIK(hip, ank, this.L_THIGH, this.L_SHIN, -1);
          return this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, false, rootMat, p.t, 0);
        }
        // Injured near leg (right_calf) extends forward with bandage clearly visible!
        const hip = { x: pelvisX - 6, y: pelvisY };
        const knee = { x: lerp(-4, 46, u), y: lerp(-72, -34, u) };
        const ank = { x: lerp(-12, 94, u), y: -12 };
        return this._drawOrganicLegWithBoot(ctx, hip, knee, ank, true, rootMat, p.t, lerp(0, -0.45, u));
      };

      const waistY = -30 * this.props.torsoH;
      const hipLean = sitPose.spineLean * 0.16, waistBend = sitPose.spineLean * 0.88;
      const totalAng = hipLean + waistBend;
      const wx = pelvisX - waistY * Math.sin(hipLean);
      const wy = pelvisY + waistY * Math.cos(hipLean);
      const toUpper = (gx, gy) => {
        const dx = gx - wx, dy = gy - wy;
        const c = Math.cos(-totalAng), s = Math.sin(-totalAng);
        return { x: dx * c - dy * s, y: dx * s + dy * c };
      };
      const supportGround = toUpper(lerp(-22, -46, u), lerp(-102, -4, u));
      const clutchLeg = toUpper(lerp(24, 56 + Math.sin(p.t * 2.2) * 2.0 * u, u), lerp(-102, -28, u));

      const { headW } = this._renderRigCore(ctx, sitPose, opts, rootMat, pelvisX, pelvisY, legDrawFn, {
        near: { x: supportGround.x, y: supportGround.y, pose: 'open', bendSign: 1 },
        far:  { x: clutchLeg.x, y: clutchLeg.y, pose: 'grip', bendSign: 1 }
      });

      this._telemetry = {
        rootX: worldRootX, rootY: worldRootY,
        headX: headW.x, headY: headW.y,
        headAngleDeg: (totalAng + p.headTilt) * 57.2958,
        footLY: worldRootY, footRY: worldRootY,
        handAnchorX: null, handAnchorY: null, isGrounded: false
      };
    }

    _renderKneelPose(ctx, p, opts, rootMat, worldRootX, worldRootY, sc) {
      const u = clamp(p.modeU, 0, 1);
      const isAid = (p.specialMode === 'kneel_aid');
      const shGrad = ctx.createRadialGradient(0, 3, 10, 0, 3, 76);
      shGrad.addColorStop(0, 'rgba(0,0,0,0.56)'); shGrad.addColorStop(1, 'rgba(0,0,0,0)');
      ctx.fillStyle = shGrad;
      ctx.beginPath(); ctx.ellipse(0, 3, lerp(58, 76, u), 14, 0, 0, Math.PI * 2); ctx.fill();

      // Exact bone-length-preserving kneel: pelvisY = -70 -> rear hip(-14, -70) to ground knee(-14, -9) === 61.0px (L_THIGH!)
      const pelvisX = lerp(0, -6.0, u);
      const pelvisY = lerp(-132.5, -70.0, u);

      const legDrawFn = (side) => {
        if (side === 'far') {
          // Front planted leg: strict 2-bone IK at ~90 deg knee angle, flat boot locked to ground y = 0!
          const hip = { x: pelvisX + 9.0, y: pelvisY };
          const ank = { x: lerp(13.5, 52.0, u), y: -12.0 };
          const ik = solveTwoBoneIK(hip, ank, this.L_THIGH, this.L_SHIN, -1);
          return this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, false, rootMat, p.t, 0);
        }
        // Rear kneeling leg: STRICT L_THIGH & L_SHIN preservation at every transition frame u in [0..1]!
        const hip = { x: pelvisX - 8.0, y: pelvisY };
        // Standing start reference solved via IK so u=0 joins seamlessly with zero stretch
        const standIK = solveTwoBoneIK({ x: -8.0, y: -132.5 }, { x: -13.5, y: -12.0 }, this.L_THIGH, this.L_SHIN, -1);
        const standThighAng = Math.atan2(standIK.elbow.y - standIK.p0.y, standIK.elbow.x - standIK.p0.x);
        const standShinAng  = Math.atan2(standIK.end.y - standIK.elbow.y, standIK.end.x - standIK.elbow.x);
        const thighAng = lerp(standThighAng, Math.PI * 0.502, u); // straight vertical thigh down to knee on ground!
        const shinAng  = lerp(standShinAng, Math.PI - 0.03, u);   // rigid shin flat along ground behind knee!
        const knee = { x: hip.x + Math.cos(thighAng) * this.L_THIGH, y: hip.y + Math.sin(thighAng) * this.L_THIGH };
        const ank  = { x: knee.x + Math.cos(shinAng) * this.L_SHIN,  y: knee.y + Math.sin(shinAng) * this.L_SHIN };
        return this._drawOrganicLegWithBoot(ctx, hip, knee, ank, true, rootMat, p.t, lerp(0, 1.05, u));
      };

      let customArmIK = null;
      if (isAid) {
        let targetLocalX = 64, targetLocalY = -20;
        const aOpts = p.actionOpts || {};
        if (aOpts.target && typeof aOpts.target.getBoneWorldPos === 'function') {
          const wb = aOpts.target.getBoneWorldPos(aOpts.targetBone || 'right_calf');
          targetLocalX = clamp((wb.x - worldRootX) / (this.facing * sc), 24, 98);
          targetLocalY = clamp((wb.y - worldRootY) / sc, -64, -6);
        }
        const wrapPhase = p.t * 3.6;
        const wrapR = 5.0 * smoothstep(0.65, 1.0, u);
        const waistY = -30 * this.props.torsoH;
        const hipLean = p.spineLean * 0.16, waistBend = p.spineLean * 0.88;
        const totalAng = hipLean + waistBend;
        const wx = pelvisX - waistY * Math.sin(hipLean);
        const wy = pelvisY + waistY * Math.cos(hipLean);
        const toUpper = (gx, gy) => {
          const dx = gx - wx, dy = gy - wy;
          const c = Math.cos(-totalAng), s = Math.sin(-totalAng);
          return { x: dx * c - dy * s, y: dx * s + dy * c };
        };
        const tFar  = toUpper(lerp(24, targetLocalX + Math.cos(wrapPhase) * wrapR, u), lerp(-104, targetLocalY + Math.sin(wrapPhase) * wrapR * 0.7, u));
        const tNear = toUpper(lerp(-18, targetLocalX - 6 - Math.cos(wrapPhase) * wrapR * 0.6, u), lerp(-104, targetLocalY + 3 - Math.sin(wrapPhase) * wrapR * 0.5, u));
        customArmIK = {
          far:  { x: tFar.x, y: tFar.y, pose: 'grip', bendSign: 1 },
          near: { x: tNear.x, y: tNear.y, pose: 'grip', bendSign: 1 }
        };
      }

      const { headW, totalTorsoAng } = this._renderRigCore(ctx, p, opts, rootMat, pelvisX, pelvisY, legDrawFn, customArmIK);
      this._telemetry = {
        rootX: worldRootX, rootY: worldRootY,
        headX: headW.x, headY: headW.y,
        headAngleDeg: (totalTorsoAng + p.headTilt) * 57.2958,
        footLY: worldRootY, footRY: worldRootY,
        handAnchorX: null, handAnchorY: null, isGrounded: false
      };
    }

    _renderFallBehindCover(ctx, p, opts, rootMat, worldRootX, worldRootY, sc) {
      const u = clamp(p.modeU, 0, 1);
      const aOpts = p.actionOpts || {};
      const dir = isFiniteNum(aOpts.dir) ? aOpts.dir : -1;
      const slideDist = isFiniteNum(aOpts.slideDist) ? aOpts.slideDist : 56;
      const dropY = isFiniteNum(aOpts.dropY) ? aOpts.dropY : 118;
      const gU = u * u, sU = smoothstep(0, 1, u);
      const fallAng = dir * 1.48 * smoothstep(0.12, 1.0, u);
      const offX = dir * slideDist * sU, offY = dropY * gU;

      ctx.save();
      if (isFiniteNum(aOpts.coverTopY)) {
        const localCoverY = (aOpts.coverTopY - worldRootY) / sc;
        ctx.beginPath(); ctx.rect(-360, -440, 720, localCoverY + 440); ctx.clip();
      }
      if (aOpts.fadeOut) ctx.globalAlpha = clamp(1.0 - smoothstep(0.65, 1.0, u), 0, 1);
      ctx.translate(offX, offY);
      ctx.rotate(fallAng);

      const fallMat = Mat2D.rotate(Mat2D.translate(rootMat, offX, offY), fallAng);
      const pelvisY = -126;
      const fallPose = Object.assign({}, p, {
        spineLean: -0.20 * sU,
        nearWristX: -48 * sU, nearWristY: -55 * sU,
        farWristX: 54 * sU,   farWristY: -50 * sU,
        nearHandPose: 'open', farHandPose: 'open',
        weaponMode: 'none', checkChestClear: false
      });
      const legDrawFn = (side) => {
        if (side === 'far') return this._drawGroundedLegIK(ctx, 9, pelvisY, 14, -12, false, fallMat, p.t);
        return this._drawGroundedLegIK(ctx, -9, pelvisY, -14, -12, true, fallMat, p.t);
      };
      const { headW } = this._renderRigCore(ctx, fallPose, opts, fallMat, 0, pelvisY, legDrawFn, null);
      ctx.restore();

      this._telemetry = {
        rootX: worldRootX + this.facing * offX * sc, rootY: worldRootY + offY * sc,
        headX: headW.x, headY: headW.y,
        headAngleDeg: (fallAng + p.headTilt) * 57.2958,
        footLY: worldRootY, footRY: worldRootY,
        handAnchorX: null, handAnchorY: null, isGrounded: false
      };
    }

    _renderParachutePose(ctx, p, opts, rootMat, worldRootX, worldRootY, sc) {
      const aOpts = p.actionOpts || {};
      const isFall = (p.specialMode === 'parachute_fall');
      const startT = isFiniteNum(aOpts.startTime) ? aOpts.startTime : 0;
      const dt = Math.max(0, p.t - startT);

      let offX = 0, offY = 0, bodyRoll = 0;
      if (!isFall) {
        // Gentle pendulum swing in wind under parachute canopy
        const swayRate = isFiniteNum(aOpts.swayRate) ? aOpts.swayRate : 1.38;
        const swayAmp = isFiniteNum(aOpts.swayAmp) ? aOpts.swayAmp : 0.095;
        bodyRoll = Math.sin(p.t * swayRate + this.seed) * swayAmp
                 + Math.sin(p.t * 0.65 + this.seed * 1.7) * (swayAmp * 0.35);
        offX = Math.sin(p.t * swayRate + this.seed) * 14.0;
        offY = Math.cos(p.t * swayRate * 0.5 + this.seed) * 6.0;
      } else {
        // Real vertical downward acceleration & body tilt when canopy is damaged!
        const grav = isFiniteNum(aOpts.gravity) ? aOpts.gravity : 460;
        const driftX = isFiniteNum(aOpts.driftX) ? aOpts.driftX : 34;
        const tumbleDir = aOpts.tumbleDir === -1 ? -1 : 1;
        offX = driftX * dt;
        offY = 0.5 * grav * dt * dt;
        bodyRoll = tumbleDir * clamp(dt * 1.15, 0, 1.38);
      }

      ctx.save();
      ctx.translate(offX, offY);

      // Draw parachute canopy & suspension shroud lines attached to shoulder harness
      if (aOpts.drawCanopy !== false) {
        ctx.save();
        if (!isFall) {
          ctx.rotate(bodyRoll * 0.55);
          ctx.strokeStyle = 'rgba(210, 215, 212, 0.58)';
          ctx.lineWidth = 1.25;
          const rimXs = [-118, -74, -26, 26, 74, 118];
          for (let i = 0; i < rimXs.length; i++) {
            const rx = rimXs[i];
            const shX = i < 3 ? -16 : 14;
            ctx.beginPath();
            ctx.moveTo(shX, -214);
            ctx.lineTo(rx, -356);
            ctx.stroke();
          }
          const domeG = ctx.createLinearGradient(-126, -428, 126, -348);
          domeG.addColorStop(0, '#4E5B45');
          domeG.addColorStop(0.5, '#3D4936');
          domeG.addColorStop(1, '#262F22');
          ctx.fillStyle = domeG;
          ctx.strokeStyle = '#141912';
          ctx.lineWidth = 1.8;
          ctx.beginPath();
          ctx.moveTo(-126, -356);
          ctx.bezierCurveTo(-122, -438, 122, -438, 126, -356);
          ctx.quadraticCurveTo(84, -346, 42, -356);
          ctx.quadraticCurveTo(0, -346, -42, -356);
          ctx.quadraticCurveTo(-84, -346, -126, -356);
          ctx.closePath();
          ctx.fill();
          ctx.stroke();
          ctx.strokeStyle = 'rgba(20, 26, 18, 0.38)';
          ctx.lineWidth = 1.1;
          for (const gx of [-62, 0, 62]) {
            ctx.beginPath();
            ctx.moveTo(gx * 0.25, -424);
            ctx.quadraticCurveTo(gx * 0.85, -392, gx, -354);
            ctx.stroke();
          }
        } else {
          // Collapsing / torn trailing shroud lines whipping upward behind falling paratrooper!
          ctx.strokeStyle = 'rgba(205, 210, 206, 0.50)';
          ctx.lineWidth = 1.3;
          for (let i = 0; i < 4; i++) {
            const whip = Math.sin(p.t * 14.0 + i * 1.7 + this.seed) * 18;
            ctx.beginPath();
            ctx.moveTo(-10 + i * 7, -210);
            ctx.quadraticCurveTo(-18 + i * 10 + whip, -280, -30 + i * 14 - whip, -345);
            ctx.stroke();
          }
          ctx.fillStyle = 'rgba(66, 78, 58, 0.78)';
          ctx.beginPath();
          ctx.moveTo(-34, -335);
          ctx.quadraticCurveTo(-12, -395, 22, -340);
          ctx.lineTo(6, -326);
          ctx.closePath();
          ctx.fill();
        }
        ctx.restore();
      }

      ctx.rotate(bodyRoll);
      const paraMat = Mat2D.rotate(Mat2D.translate(rootMat, offX, offY), bodyRoll);
      const pelvisY = -132;
      const legSway = Math.sin(p.t * 1.65 + this.seed) * (isFall ? 14 : 6);

      const legDrawFn = (side) => {
        if (side === 'far') {
          const hip = { x: 10, y: pelvisY };
          const ank = isFall
            ? { x: 34 + legSway, y: -32 }
            : { x: 24 + legSway * 0.6, y: -18 };
          const ik = solveTwoBoneIK(hip, ank, this.L_THIGH, this.L_SHIN, -1);
          return this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, false, paraMat, p.t, isFall ? 0.45 : 0.28);
        }
        const hip = { x: -10, y: pelvisY };
        const ank = isFall
          ? { x: -24 - legSway, y: -40 }
          : { x: -16 + legSway * 0.5, y: -12 };
        const ik = solveTwoBoneIK(hip, ank, this.L_THIGH, this.L_SHIN, -1);
        return this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, true, paraMat, p.t, isFall ? 0.55 : 0.34);
      };

      const paraPose = Object.assign({}, p, {
        spineLean: isFall ? -0.18 : 0.04,
        checkChestClear: false
      });

      const customArmIK = (!isFall && this.weapon && aOpts.weaponReady) ? null : (
        isFall
          ? {
              near: { x: -46, y: -96 + Math.sin(p.t * 12) * 8, pose: 'open', bendSign: -1 },
              far:  { x: 48,  y: -92 - Math.sin(p.t * 12) * 8, pose: 'open', bendSign: 1 }
            }
          : {
              // Both hands gripping overhead parachute risers cleanly!
              near: { x: -24, y: -106, pose: 'grip', bendSign: -1 },
              far:  { x: 24,  y: -108, pose: 'grip', bendSign: 1 }
            }
      );

      const { headW } = this._renderRigCore(ctx, paraPose, opts, paraMat, 0, pelvisY, legDrawFn, customArmIK);
      ctx.restore();

      this._telemetry = {
        rootX: worldRootX + this.facing * offX * sc,
        rootY: worldRootY + offY * sc,
        headX: headW.x,
        headY: headW.y,
        headAngleDeg: (bodyRoll + p.headTilt) * 57.2958,
        footLY: worldRootY + offY * sc,
        footRY: worldRootY + offY * sc,
        handAnchorX: null,
        handAnchorY: null,
        isGrounded: false
      };
    }

    render(ctx, camera, opts) {
      const p = this.pose;
      if (!p || !isFiniteNum(p.t)) this.update(0);

      this._weaponWorld = null;
      this._boneWorld = {};

      ctx.save();
      if (camera) camera.applyStageTransform(ctx, 1.0);
      const worldRootX = this.x + (p.bodyOffsetX || 0) * this.facing;
      const worldRootY = this.y;
      ctx.translate(worldRootX, worldRootY);
      const sc = this.scale * this.props.heightScale;
      ctx.scale(this.facing * sc, sc);

      const rootMat = Mat2D.scale(Mat2D.translate(Mat2D.identity(), worldRootX, worldRootY), this.facing * sc, sc);

      // Render dropped weapon physically lying/bouncing on the ground
      if (this.weapon && p.isWeaponDropped && p.dropSpec) {
        const dropRes = this._renderDroppedWeapon(ctx, this.weapon, p.dropSpec, p.t);
        const wpMat = Mat2D.rotate(Mat2D.translate(rootMat, dropRes.ox, dropRes.oy), dropRes.angle);
        const muzW = Mat2D.apply(wpMat, this.weapon.muzzleAnchor.x, this.weapon.muzzleAnchor.y);
        const ejW = Mat2D.apply(wpMat, this.weapon.ejectAnchor.x, this.weapon.ejectAnchor.y);
        this._weaponWorld = {
          active: false, dropped: true,
          muzzle: { x: muzW.x, y: muzW.y, angle: Mat2D.angle(wpMat) },
          eject: { x: ejW.x, y: ejW.y, angle: Mat2D.angle(wpMat) }
        };
      }

      if (p.isPronePushup) {
        this._renderPushupPose(ctx, p, opts);
        ctx.restore();
        return;
      }
      if (p.specialMode === 'fall_to_sit') {
        this._renderSitWoundedPose(ctx, p, opts, rootMat, worldRootX, worldRootY, sc);
        this._drawCustomLayersForBone(ctx, 'root', p.t);
        ctx.restore();
        return;
      }
      if (p.specialMode === 'kneel_aid' || p.specialMode === 'kneel_aim') {
        this._renderKneelPose(ctx, p, opts, rootMat, worldRootX, worldRootY, sc);
        this._drawCustomLayersForBone(ctx, 'root', p.t);
        ctx.restore();
        return;
      }
      if (p.specialMode === 'fall_behind_cover') {
        this._renderFallBehindCover(ctx, p, opts, rootMat, worldRootX, worldRootY, sc);
        ctx.restore();
        return;
      }
      if (p.specialMode === 'parachute_hang' || p.specialMode === 'parachute_fall') {
        this._renderParachutePose(ctx, p, opts, rootMat, worldRootX, worldRootY, sc);
        ctx.restore();
        return;
      }

      // Ground contact shadow (rock-solid at y = 0)
      const shGrad = ctx.createRadialGradient(0, 3, 8, 0, 3, 58);
      shGrad.addColorStop(0, 'rgba(0,0,0,0.54)');
      shGrad.addColorStop(0.65, 'rgba(0,0,0,0.20)');
      shGrad.addColorStop(1, 'rgba(0,0,0,0)');
      ctx.fillStyle = shGrad;
      ctx.beginPath(); ctx.ellipse(0, 3, 56, 13, 0, 0, Math.PI * 2); ctx.fill();

      let pelvisY = -132.5 + (p.kneeDrop || 0);
      let footLYWorld = worldRootY, footRYWorld = worldRootY;
      let legDrawFn;

      if (!p.isAirborneAction) {
        // Strictly grounded 2-bone IK: BOTH boot soles locked to y = 0.00 px with subtle athletic forward knee curve!
        const sh = p.stanceHalf || 13.5;
        legDrawFn = (side) => {
          if (side === 'far') return this._drawGroundedLegIK(ctx, 9.5, pelvisY, sh, -12, false, rootMat, p.t);
          return this._drawGroundedLegIK(ctx, -9.5, pelvisY, -sh, -12, true, rootMat, p.t);
        };
      } else {
        // Crisp mechanical walk/run stride with rigid straight thigh/shin & natural heel-to-toe foot roll!
        pelvisY = -131.5 + (p.bodyOffsetY || 0);
        const ph = p.walkPhase || 0;
        const st = p.walkStride || 0.36;
        const stepLen = st * 86;
        const stepLift = st * 38;
        const evalFoot = (phaseOffset) => {
          const a = ph + phaseOffset;
          const fx = Math.sin(a) * stepLen;
          const lift = Math.max(0, Math.cos(a));
          const fy = -12 - lift * stepLift;
          // Natural heel-strike (-0.24 rad front) -> flat stance (0) -> toe push-off (+0.32 rad rear)
          const bootRoll = lift > 0.05
            ? lerp(0.32, -0.24, smoothstep(-1, 1, Math.sin(a))) * Math.min(1, lift * 2.2)
            : (Math.sin(a) < -0.55 ? 0.16 * (-Math.sin(a) - 0.55) / 0.45 : 0.0);
          return { x: fx, y: fy, roll: bootRoll };
        };
        const fFar = evalFoot(Math.PI);
        const fNear = evalFoot(0);
        footLYWorld = worldRootY + (fFar.y + 12) * sc;
        footRYWorld = worldRootY + (fNear.y + 12) * sc;
        legDrawFn = (side) => {
          if (side === 'far') {
            const hip = { x: 9.5, y: pelvisY };
            const ik = solveTwoBoneIK(hip, fFar, this.L_THIGH, this.L_SHIN, -1);
            return this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, false, rootMat, p.t, fFar.roll);
          }
          const hip = { x: -9.5, y: pelvisY };
          const ik = solveTwoBoneIK(hip, fNear, this.L_THIGH, this.L_SHIN, -1);
          return this._drawOrganicLegWithBoot(ctx, ik.p0, ik.elbow, ik.end, true, rootMat, p.t, fNear.roll);
        };
      }

      const { headW, totalTorsoAng } = this._renderRigCore(ctx, p, opts, rootMat, 0, pelvisY, legDrawFn, null);
      this._drawCustomLayersForBone(ctx, 'root', p.t);
      ctx.restore();

      this._telemetry = {
        rootX: worldRootX, rootY: worldRootY,
        headX: headW.x, headY: headW.y,
        headAngleDeg: (totalTorsoAng + p.headTilt) * 57.2958,
        footLY: footLYWorld, footRY: footRYWorld,
        handAnchorX: null, handAnchorY: null,
        isGrounded: !p.isAirborneAction
      };
    }
  }

  // ==================== Stage Props & Vehicles ====================
  function drawStageProp(ctx, type, x, y, scale, t) {
    ctx.save();
    ctx.translate(x, y);
    ctx.scale(scale || 1, scale || 1);

    if (type === 'armored_truck') {
      // Ground shadow
      ctx.fillStyle = 'rgba(0,0,0,0.52)';
      ctx.beginPath();
      ctx.ellipse(0, 6, 175, 22, 0, 0, Math.PI * 2);
      ctx.fill();
      // Cargo box
      const bodyGrad = ctx.createLinearGradient(-150, -130, 120, -20);
      bodyGrad.addColorStop(0, '#3D473C');
      bodyGrad.addColorStop(1, '#232A23');
      ctx.fillStyle = bodyGrad;
      ctx.beginPath();
      ctx.roundRect(-155, -135, 195, 102, 5);
      ctx.fill();
      ctx.strokeStyle = '#121512';
      ctx.lineWidth = 2;
      ctx.stroke();
      // Cabin
      ctx.fillStyle = '#333C33';
      ctx.beginPath();
      ctx.moveTo(40, -118);
      ctx.lineTo(118, -118);
      ctx.lineTo(148, -74);
      ctx.lineTo(156, -33);
      ctx.lineTo(40, -33);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      // Windshield
      ctx.fillStyle = '#1A2630';
      ctx.beginPath();
      ctx.moveTo(86, -110);
      ctx.lineTo(114, -110);
      ctx.lineTo(136, -76);
      ctx.lineTo(86, -76);
      ctx.closePath();
      ctx.fill();
      // Headlight beam
      const beam = ctx.createLinearGradient(154, -55, 420, -25);
      beam.addColorStop(0, 'rgba(255, 232, 172, 0.34)');
      beam.addColorStop(1, 'rgba(255, 232, 172, 0.0)');
      ctx.fillStyle = beam;
      ctx.beginPath();
      ctx.moveTo(154, -62);
      ctx.lineTo(420, -110);
      ctx.lineTo(420, 32);
      ctx.lineTo(154, -46);
      ctx.closePath();
      ctx.fill();
      ctx.fillStyle = '#FFF0C2';
      ctx.fillRect(151, -60, 6, 12);
      // Wheels
      for (const wx of [-106, -32, 106]) {
        ctx.fillStyle = '#121315';
        ctx.beginPath();
        ctx.arc(wx, -26, 29, 0, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = '#343A35';
        ctx.beginPath();
        ctx.arc(wx, -26, 14, 0, Math.PI * 2);
        ctx.fill();
      }
    } else if (type === 'crate_stack') {
      const drawCrate = (cx, cy, w, h) => {
        ctx.fillStyle = '#393B32';
        ctx.fillRect(cx, cy, w, h);
        ctx.strokeStyle = '#191B17';
        ctx.lineWidth = 2;
        ctx.strokeRect(cx, cy, w, h);
        ctx.beginPath();
        ctx.moveTo(cx, cy); ctx.lineTo(cx + w, cy + h);
        ctx.moveTo(cx + w, cy); ctx.lineTo(cx, cy + h);
        ctx.stroke();
      };
      drawCrate(-48, -46, 52, 46);
      drawCrate(6, -42, 46, 42);
      drawCrate(-28, -86, 48, 40);
    } else if (type === 'watchtower') {
      ctx.strokeStyle = '#1C2228';
      ctx.lineWidth = 5;
      ctx.beginPath();
      ctx.moveTo(-36, 0); ctx.lineTo(-22, -210);
      ctx.moveTo(36, 0); ctx.lineTo(22, -210);
      ctx.moveTo(-32, -70); ctx.lineTo(28, -140);
      ctx.moveTo(32, -70); ctx.lineTo(-28, -140);
      ctx.stroke();
      ctx.fillStyle = '#20272E';
      ctx.fillRect(-34, -252, 68, 44);
      ctx.fillStyle = '#E8C57B';
      ctx.fillRect(-24, -242, 48, 14);
      // Sweeping spotlight
      const sweep = Math.sin(t * 0.45) * 0.25;
      ctx.save();
      ctx.translate(28, -234);
      ctx.rotate(0.45 + sweep);
      const sg = ctx.createLinearGradient(0, 0, 480, 0);
      sg.addColorStop(0, 'rgba(255, 240, 195, 0.22)');
      sg.addColorStop(1, 'rgba(255, 240, 195, 0)');
      ctx.fillStyle = sg;
      ctx.beginPath();
      ctx.moveTo(0, -6);
      ctx.lineTo(480, -90);
      ctx.lineTo(480, 90);
      ctx.lineTo(0, 6);
      ctx.closePath();
      ctx.fill();
      ctx.restore();
    } else if (type === 'campfire') {
      const flicker = 0.85 + 0.15 * Math.sin(t * 17.0);
      const glow = ctx.createRadialGradient(0, -18, 4, 0, -18, 120 * flicker);
      glow.addColorStop(0, 'rgba(255, 162, 68, 0.50)');
      glow.addColorStop(1, 'rgba(255, 110, 30, 0)');
      ctx.fillStyle = glow;
      ctx.beginPath();
      ctx.arc(0, -18, 120 * flicker, 0, Math.PI * 2);
      ctx.fill();
      ctx.fillStyle = '#3B281E';
      ctx.fillRect(-26, -6, 52, 8);
      ctx.fillStyle = '#F28B30';
      ctx.beginPath();
      ctx.moveTo(-14, -4);
      ctx.quadraticCurveTo(0, -48 * flicker, 14, -4);
      ctx.fill();
      ctx.fillStyle = '#FFE08A';
      ctx.beginPath();
      ctx.moveTo(-7, -4);
      ctx.quadraticCurveTo(0, -28 * flicker, 7, -4);
      ctx.fill();
    } else if (type === 'table') {
      // Tactical briefing / field table (top surface strictly at y = -108 in local coords!)
      ctx.fillStyle = 'rgba(0,0,0,0.44)';
      ctx.beginPath();
      ctx.ellipse(0, 4, 150, 16, 0, 0, Math.PI * 2);
      ctx.fill();
      // Steel legs & cross brace
      ctx.fillStyle = '#23262B';
      ctx.strokeStyle = '#111316';
      ctx.lineWidth = 1.6;
      for (const lx of [-118, 108]) {
        ctx.fillRect(lx, -104, 10, 104);
        ctx.strokeRect(lx, -104, 10, 104);
      }
      ctx.fillStyle = '#1C1F24';
      ctx.fillRect(-108, -38, 216, 6);
      // Tabletop with subtle 2.5D bevel
      const topGrad = ctx.createLinearGradient(0, -116, 0, -96);
      topGrad.addColorStop(0, '#5B4938');
      topGrad.addColorStop(0.55, '#463729');
      topGrad.addColorStop(1, '#2E241B');
      ctx.fillStyle = topGrad;
      ctx.beginPath();
      ctx.roundRect(-142, -112, 284, 14, 3);
      ctx.fill();
      ctx.stroke();
      ctx.fillStyle = 'rgba(255,240,220,0.10)';
      ctx.fillRect(-138, -110, 276, 3);
    } else if (type === 'supply_box') {
      // Detailed tactical supply box (origin at bottom center, height ~52 px)
      ctx.fillStyle = 'rgba(0,0,0,0.40)';
      ctx.beginPath();
      ctx.ellipse(0, 2, 46, 8, 0, 0, Math.PI * 2);
      ctx.fill();
      const bg = ctx.createLinearGradient(-42, -52, 42, 0);
      bg.addColorStop(0, '#4E5847');
      bg.addColorStop(0.6, '#3B4436');
      bg.addColorStop(1, '#262D23');
      ctx.fillStyle = bg;
      ctx.strokeStyle = '#151814';
      ctx.lineWidth = 1.8;
      ctx.beginPath();
      ctx.roundRect(-42, -50, 84, 50, 4);
      ctx.fill();
      ctx.stroke();
      // Lid & metal latches
      ctx.fillStyle = '#475040';
      ctx.beginPath();
      ctx.roundRect(-44, -54, 88, 13, 3);
      ctx.fill();
      ctx.stroke();
      ctx.fillStyle = '#1B1E20';
      ctx.fillRect(-26, -44, 8, 10);
      ctx.fillRect(18, -44, 8, 10);
      // Stencil band
      ctx.fillStyle = '#C8A64E';
      ctx.fillRect(-16, -26, 32, 6);
    } else if (type === 'sandbags') {
      ctx.fillStyle = 'rgba(0,0,0,0.45)';
      ctx.beginPath(); ctx.ellipse(0, 4, 96, 14, 0, 0, Math.PI * 2); ctx.fill();
      const rows = [
        { y: -14, xs: [-66, -22, 22, 66] },
        { y: -34, xs: [-52, -8, 36] },
        { y: -52, xs: [-30, 14] }
      ];
      for (const row of rows) {
        for (const bx of row.xs) {
          const sg = ctx.createLinearGradient(bx - 22, row.y - 12, bx + 22, row.y + 12);
          sg.addColorStop(0, '#7B7058');
          sg.addColorStop(0.6, '#5E5442');
          sg.addColorStop(1, '#3E372B');
          ctx.fillStyle = sg;
          ctx.strokeStyle = '#1E1A14';
          ctx.lineWidth = 1.6;
          ctx.beginPath();
          ctx.roundRect(bx - 24, row.y - 11, 48, 22, 9);
          ctx.fill(); ctx.stroke();
        }
      }
    } else if (type === 'tank') {
      // Main Battle Tank calibrated STRICTLY to WORLD_SCALE (tankHeight = 1.55 * 268 = 415px, tankLength = 3.80 * 268 = 1018px at scale=1.0)
      // Hull occupies [-509 .. +509] horizontally (1018 px), tracks at y=0, cupola/MG top at y=-415!
      ctx.fillStyle = 'rgba(0,0,0,0.52)';
      ctx.beginPath(); ctx.ellipse(0, 10, 535, 36, 0, 0, Math.PI * 2); ctx.fill();

      // Track assembly & armored suspension
      ctx.fillStyle = '#141716';
      ctx.strokeStyle = '#090B0A';
      ctx.lineWidth = 3.0;
      ctx.beginPath();
      ctx.moveTo(-475, -135); ctx.lineTo(485, -135);
      ctx.lineTo(508, -72); ctx.lineTo(458, 0);
      ctx.lineTo(-455, 0); ctx.lineTo(-506, -68);
      ctx.closePath();
      ctx.fill(); ctx.stroke();

      // 6 Heavy road wheels + drive sprocket & idler
      const wheelXs = [-385, -238, -92, 54, 200, 346];
      for (const wx of wheelXs) {
        ctx.fillStyle = '#2B332A';
        ctx.strokeStyle = '#0C0F0C';
        ctx.lineWidth = 3.2;
        ctx.beginPath(); ctx.arc(wx, -52, 46, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
        ctx.fillStyle = '#3B4539';
        ctx.beginPath(); ctx.arc(wx, -52, 26, 0, Math.PI * 2); ctx.fill();
        ctx.fillStyle = '#1A201A';
        ctx.beginPath(); ctx.arc(wx, -52, 11, 0, Math.PI * 2); ctx.fill();
      }
      for (const ex of [-462, 456]) {
        ctx.fillStyle = '#222822';
        ctx.beginPath(); ctx.arc(ex, -84, 34, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
      }

      // Armored hull + sloped glacis plate
      const hullG = ctx.createLinearGradient(0, -255, 0, -90);
      hullG.addColorStop(0, '#495642');
      hullG.addColorStop(0.55, '#374232');
      hullG.addColorStop(1, '#222A20');
      ctx.fillStyle = hullG;
      ctx.strokeStyle = '#111610';
      ctx.lineWidth = 3.2;
      ctx.beginPath();
      ctx.moveTo(-509, -152);
      ctx.lineTo(-480, -225);
      ctx.lineTo(315, -232);
      ctx.lineTo(509, -162);
      ctx.lineTo(498, -108);
      ctx.lineTo(-495, -108);
      ctx.closePath();
      ctx.fill(); ctx.stroke();

      // Reactive armor side skirts (ERA blocks)
      for (let i = 0; i < 9; i++) {
        const bx = -442 + i * 98;
        ctx.fillStyle = (i % 2 === 0) ? '#3E4A38' : '#384333';
        ctx.strokeStyle = '#141A13';
        ctx.lineWidth = 2.2;
        ctx.beginPath();
        ctx.roundRect(bx, -162, 88, 66, 4);
        ctx.fill(); ctx.stroke();
      }
      // Mudguard & rear fuel drums
      ctx.fillStyle = '#2E372A';
      ctx.beginPath(); ctx.roundRect(-495, -256, 86, 42, 10); ctx.fill(); ctx.stroke();

      // Main 125mm cannon barrel + thermal sleeve + fume extractor (extends cleanly forward!)
      const barrelG = ctx.createLinearGradient(0, -328, 0, -296);
      barrelG.addColorStop(0, '#4E5B48');
      barrelG.addColorStop(0.55, '#353F31');
      barrelG.addColorStop(1, '#1E251C');
      ctx.fillStyle = barrelG;
      ctx.strokeStyle = '#10140F';
      ctx.lineWidth = 2.6;
      ctx.beginPath(); ctx.roundRect(145, -324, 510, 24, 4); ctx.fill(); ctx.stroke();
      // Fume extractor cylinder
      ctx.fillStyle = '#3E4939';
      ctx.beginPath(); ctx.roundRect(350, -332, 92, 40, 8); ctx.fill(); ctx.stroke();
      // Muzzle tip
      ctx.fillStyle = '#181C17';
      ctx.fillRect(646, -327, 16, 30);

      // Low-profile sloped composite turret (height up to -368)
      const turG = ctx.createLinearGradient(-220, -372, 220, -225);
      turG.addColorStop(0, '#505E49');
      turG.addColorStop(0.55, '#3B4636');
      turG.addColorStop(1, '#242C21');
      ctx.fillStyle = turG;
      ctx.strokeStyle = '#111610';
      ctx.lineWidth = 3.4;
      ctx.beginPath();
      ctx.moveTo(-242, -230);
      ctx.lineTo(-195, -356);
      ctx.quadraticCurveTo(-20, -376, 138, -354);
      ctx.lineTo(222, -278);
      ctx.lineTo(188, -228);
      ctx.closePath();
      ctx.fill(); ctx.stroke();

      // Turret ERA cheek wedge & smoke grenade launchers
      ctx.fillStyle = '#2B3327';
      ctx.beginPath();
      ctx.moveTo(118, -342); ctx.lineTo(206, -288); ctx.lineTo(186, -246); ctx.lineTo(106, -264);
      ctx.closePath(); ctx.fill(); ctx.stroke();
      for (let k = 0; k < 3; k++) {
        ctx.fillStyle = '#1E231D';
        ctx.save();
        ctx.translate(45 + k * 20, -310);
        ctx.rotate(-0.45);
        ctx.fillRect(0, -18, 8, 22);
        ctx.restore();
      }

      // Commander cupola & roof MG mount (top reaches y = -415 == 1.55 * 268!)
      ctx.fillStyle = '#364131';
      ctx.beginPath(); ctx.roundRect(-118, -392, 92, 32, 6); ctx.fill(); ctx.stroke();
      ctx.fillStyle = '#232922';
      ctx.beginPath(); ctx.roundRect(-84, -415, 42, 24, 4); ctx.fill(); ctx.stroke();
      // Whip radio antenna
      ctx.strokeStyle = 'rgba(28, 34, 28, 0.85)';
      ctx.lineWidth = 2.2;
      ctx.beginPath(); ctx.moveTo(-170, -355); ctx.lineTo(-192, -475); ctx.stroke();
    } else if (type === 'house_facade') {
      // Single-story + pitched roof Eastern European masonry house calibrated to WORLD_SCALE (houseHeight = 2.60 * 268 = 696px at scale=1.0)
      ctx.fillStyle = 'rgba(0,0,0,0.45)';
      ctx.beginPath(); ctx.ellipse(0, 12, 410, 26, 0, 0, Math.PI * 2); ctx.fill();
      const wallG = ctx.createLinearGradient(-360, -490, 360, 0);
      wallG.addColorStop(0, '#5A554E');
      wallG.addColorStop(0.6, '#48443E');
      wallG.addColorStop(1, '#312E2A');
      ctx.fillStyle = wallG;
      ctx.strokeStyle = '#181614';
      ctx.lineWidth = 3.2;
      ctx.fillRect(-360, -485, 720, 485);
      ctx.strokeRect(-360, -485, 720, 485);
      // Pitched slate roof up to y = -696 (2.60 * 268)
      const roofG = ctx.createLinearGradient(0, -696, 0, -475);
      roofG.addColorStop(0, '#3C2F2B');
      roofG.addColorStop(1, '#251E1C');
      ctx.fillStyle = roofG;
      ctx.beginPath();
      ctx.moveTo(-396, -478); ctx.lineTo(0, -696); ctx.lineTo(396, -478);
      ctx.closePath(); ctx.fill(); ctx.stroke();
      // Doorway & two shattered dark windows
      ctx.fillStyle = '#141619';
      ctx.fillRect(-52, -268, 104, 268);
      ctx.strokeRect(-52, -268, 104, 268);
      for (const wx of [-250, 150]) {
        ctx.fillStyle = '#151920';
        ctx.fillRect(wx, -340, 104, 132);
        ctx.strokeStyle = '#2B2824';
        ctx.lineWidth = 4;
        ctx.strokeRect(wx, -340, 104, 132);
      }
      // Shell scorch / brickwork damage patch
      ctx.fillStyle = 'rgba(22, 18, 16, 0.42)';
      ctx.beginPath(); ctx.arc(210, -290, 62, 0, Math.PI * 2); ctx.fill();
    }
    ctx.restore();
  }

  // ==================== Layered Deterministic VFX Engine ====================
  const VFX = {
    // 5-stage cinematic explosion:
    //   1) 2-frame blinding white flash -> 2) expanding shockwave ring + dust collar ->
    //   3) parabolic dirt clods, splinters & glowing sparks -> 4) billowing fireball + slowly dissipating volumetric smoke ->
    //   5) automatic damped camera.punch({ explosion: true })!
    explosion(ctx, pos, size, elapsedSec, opts) {
      const o = opts || {};
      const dt = elapsedSec;
      const maxLife = isFiniteNum(o.duration) ? o.duration : 3.4;
      if (!pos || !isFiniteNum(dt) || dt < 0 || dt > maxLife) return;

      const s = clamp(isFiniteNum(size) ? size : 1.0, 0.25, 3.5);
      const seed = isFiniteNum(o.seed) ? o.seed : Math.round(pos.x * 13 + pos.y * 31);

      // Automatic explosion camera impact if camera supplied
      if (o.camera && typeof o.camera.punch === 'function') {
        const punchStr = isFiniteNum(o.punchStrength) ? o.punchStrength : clamp(12.5 * s, 8, 22);
        o.camera.punch(punchStr, dt, o.punchDir || 1, { explosion: true });
      }

      ctx.save();
      ctx.translate(pos.x, pos.y);

      // Stage 1: 2-frame blinding white-hot detonation flash (0.00s .. 0.045s)
      if (dt < 0.055) {
        const fu = 1.0 - (dt / 0.055);
        const flashR = (135 + dt * 1600) * s;
        const fg = ctx.createRadialGradient(0, -18 * s, 4 * s, 0, -18 * s, flashR);
        fg.addColorStop(0.0, `rgba(255, 255, 255, ${(0.98 * fu).toFixed(2)})`);
        fg.addColorStop(0.28, `rgba(255, 246, 210, ${(0.88 * fu).toFixed(2)})`);
        fg.addColorStop(0.62, `rgba(255, 175, 72, ${(0.45 * fu).toFixed(2)})`);
        fg.addColorStop(1.0, 'rgba(255, 110, 20, 0)');
        ctx.fillStyle = fg;
        ctx.beginPath(); ctx.arc(0, -18 * s, flashR, 0, Math.PI * 2); ctx.fill();
      }

      // Stage 2: Expanding shockwave ring + ground blast dust collar (0.01s .. 0.36s)
      if (dt >= 0.01 && dt < 0.38) {
        const su = (dt - 0.01) / 0.37;
        const easeOut = 1.0 - Math.pow(1.0 - su, 2.6);
        const ringR = (28 + easeOut * 265) * s;
        const alpha = (1.0 - su) * 0.62;
        ctx.strokeStyle = `rgba(240, 232, 214, ${alpha.toFixed(2)})`;
        ctx.lineWidth = Math.max(1.5, (12.0 * (1.0 - su) + 1.5) * s);
        ctx.beginPath();
        ctx.ellipse(0, -16 * s, ringR, ringR * 0.78, 0, 0, Math.PI * 2);
        ctx.stroke();

        // Low ground dust wave
        const dustW = (65 + easeOut * 210) * s;
        const dg = ctx.createRadialGradient(0, 4 * s, dustW * 0.25, 0, 4 * s, dustW);
        dg.addColorStop(0, `rgba(110, 98, 84, ${(0.42 * (1.0 - su)).toFixed(2)})`);
        dg.addColorStop(1, 'rgba(90, 82, 72, 0)');
        ctx.fillStyle = dg;
        ctx.beginPath();
        ctx.ellipse(0, 4 * s, dustW, 24 * s, 0, 0, Math.PI * 2);
        ctx.fill();
      }

      // Stage 4a: Layered rising, slowly dissipating dark volumetric smoke (drawn behind fireball core)
      if (dt >= 0.04) {
        const smokeCount = 13;
        const smRng = new DeterministicRNG(seed + 107);
        for (let i = 0; i < smokeCount; i++) {
          const delay = smRng.range(0.03, 0.26);
          const sdt = dt - delay;
          if (sdt <= 0) continue;
          const life = smRng.range(2.2, maxLife);
          if (sdt > life) continue;
          const u = sdt / life;
          const spreadX = smRng.range(-105, 105) * s;
          const riseSpeed = smRng.range(58, 128) * s;
          const windX = (isFiniteNum(o.windX) ? o.windX : 22) * sdt;
          const sx = spreadX * Math.pow(u, 0.52) + windX;
          const sy = -14 * s - riseSpeed * Math.pow(sdt, 0.82);
          const rad = (26 + smRng.range(22, 54) * Math.pow(u, 0.58)) * s;
          const fadeIn = smoothstep(0.0, 0.14, sdt);
          const fadeOut = 1.0 - smoothstep(0.38, 1.0, u);
          const a = fadeIn * fadeOut * smRng.range(0.46, 0.72);
          const shade = Math.round(lerp(24, 68, u) + smRng.range(-8, 10));
          const sg = ctx.createRadialGradient(sx - rad * 0.2, sy - rad * 0.2, rad * 0.1, sx, sy, rad);
          sg.addColorStop(0, `rgba(${shade + 12}, ${shade + 10}, ${shade + 8}, ${a.toFixed(2)})`);
          sg.addColorStop(0.65, `rgba(${shade}, ${shade}, ${shade + 2}, ${(a * 0.65).toFixed(2)})`);
          sg.addColorStop(1, `rgba(${shade}, ${shade}, ${shade}, 0)`);
          ctx.fillStyle = sg;
          ctx.beginPath(); ctx.arc(sx, sy, rad, 0, Math.PI * 2); ctx.fill();
        }
      }

      // Stage 4b: Incandescent fireball core turning orange -> crimson -> soot (0.02s .. 0.62s)
      if (dt >= 0.015 && dt < 0.65) {
        const fu = (dt - 0.015) / 0.635;
        const fbRng = new DeterministicRNG(seed + 41);
        for (let i = 0; i < 7; i++) {
          const ox = fbRng.range(-48, 48) * s * Math.pow(fu, 0.5);
          const oy = (-18 - fbRng.range(18, 86) * Math.pow(fu, 0.65)) * s;
          const fr = (34 + fbRng.range(18, 44) * Math.sin(clamp(fu * 1.4, 0, 1) * Math.PI * 0.65)) * s * (1.0 - fu * 0.35);
          const alpha = (1.0 - smoothstep(0.28, 1.0, fu)) * 0.92;
          const cg = ctx.createRadialGradient(ox, oy, fr * 0.08, ox, oy, Math.max(2, fr));
          cg.addColorStop(0.0, `rgba(255, 245, 195, ${(alpha * (1.0 - fu * 0.6)).toFixed(2)})`);
          cg.addColorStop(0.38, `rgba(255, 148, 38, ${(alpha * 0.92).toFixed(2)})`);
          cg.addColorStop(0.75, `rgba(182, 48, 16, ${(alpha * 0.65).toFixed(2)})`);
          cg.addColorStop(1.0, 'rgba(60, 18, 12, 0)');
          ctx.fillStyle = cg;
          ctx.beginPath(); ctx.arc(ox, oy, Math.max(2, fr), 0, Math.PI * 2); ctx.fill();
        }
      }

      // Stage 3: Parabolic dark dirt clods, jagged splinters & hot glowing sparks (0.015s .. 1.65s)
      if (dt >= 0.015 && dt < 1.70) {
        const dRng = new DeterministicRNG(seed + 223);
        const grav = 920 * s;
        // 18 dark soil chunks & wooden/concrete splinters
        for (let i = 0; i < 18; i++) {
          const ang = dRng.range(-Math.PI * 0.92, -Math.PI * 0.08);
          const spd = dRng.range(160, 560) * s;
          const vx = Math.cos(ang) * spd;
          const vy = Math.sin(ang) * spd;
          const px = vx * dt;
          const py = vy * dt + 0.5 * grav * dt * dt;
          if (py > 18 * s) continue; // landed on ground plane
          const fade = 1.0 - smoothstep(1.05, 1.65, dt);
          const isSplinter = (i % 3 === 0);
          const sz = dRng.range(3.5, 9.5) * s;
          ctx.save();
          ctx.translate(px, py - 8 * s);
          ctx.rotate(dt * dRng.range(-12, 12) + i);
          ctx.fillStyle = isSplinter
            ? `rgba(88, 66, 46, ${(0.92 * fade).toFixed(2)})`
            : `rgba(34, 30, 26, ${(0.95 * fade).toFixed(2)})`;
          if (isSplinter) {
            ctx.fillRect(-sz * 1.1, -sz * 0.28, sz * 2.2, sz * 0.56);
          } else {
            ctx.beginPath();
            ctx.moveTo(-sz, -sz * 0.3); ctx.lineTo(0, -sz * 0.85);
            ctx.lineTo(sz * 0.9, 0); ctx.lineTo(sz * 0.2, sz * 0.75);
            ctx.lineTo(-sz * 0.75, sz * 0.45);
            ctx.closePath(); ctx.fill();
          }
          ctx.restore();
        }
        // 22 bright glowing incandescent sparks with velocity motion streaks
        for (let i = 0; i < 22; i++) {
          const ang = dRng.range(-Math.PI * 0.96, -Math.PI * 0.04);
          const spd = dRng.range(240, 740) * s;
          const life = dRng.range(0.45, 1.25);
          if (dt > life) continue;
          const drag = Math.exp(-dt * 1.35);
          const vx = Math.cos(ang) * spd * drag;
          const vy = Math.sin(ang) * spd * drag + grav * 0.55 * dt;
          const px = Math.cos(ang) * spd * (1.0 - drag) / 1.35;
          const py = Math.sin(ang) * spd * (1.0 - drag) / 1.35 + 0.28 * grav * dt * dt;
          if (py > 16 * s) continue;
          const u = dt / life;
          const a = (1.0 - u) * 0.96;
          ctx.strokeStyle = u < 0.35
            ? `rgba(255, 240, 175, ${a.toFixed(2)})`
            : `rgba(255, 138, 42, ${a.toFixed(2)})`;
          ctx.lineWidth = Math.max(1.2, (2.6 - u * 1.2) * s);
          ctx.lineCap = 'round';
          ctx.beginPath();
          ctx.moveTo(px, py - 10 * s);
          ctx.lineTo(px - vx * 0.032, py - 10 * s - vy * 0.032);
          ctx.stroke();
        }
      }
      ctx.restore();
    },

    // Deterministic flying projectile (grenade / FPV drone / mortar) paired 1:1 with cam.trackProjectile()
    projectile(ctx, startPos, endPos, progress, opts) {
      const o = opts || {};
      const u = clamp(isFiniteNum(progress) ? progress : 0, 0, 1);
      const arcH = isFiniteNum(o.arcHeight) ? o.arcHeight : 145;
      const kind = o.kind || 'grenade';
      const evalArc = (s) => ({
        x: lerp(startPos.x, endPos.x, s),
        y: lerp(startPos.y, endPos.y, s) - Math.sin(s * Math.PI) * arcH
      });
      const pNow = evalArc(u);
      const pPrev = evalArc(Math.max(0, u - 0.03));
      const ang = Math.atan2(pNow.y - pPrev.y, pNow.x - pPrev.x);

      ctx.save();
      // Subtle aerodynamic smoke/motion trail
      ctx.strokeStyle = kind === 'drone' ? 'rgba(210, 218, 224, 0.22)' : 'rgba(200, 204, 210, 0.30)';
      ctx.lineWidth = kind === 'drone' ? 2.0 : 2.6;
      ctx.lineCap = 'round';
      ctx.beginPath();
      for (let i = 0; i <= 8; i++) {
        const s = Math.max(0, u - i * 0.022);
        const pt = evalArc(s);
        if (i === 0) ctx.moveTo(pt.x, pt.y); else ctx.lineTo(pt.x, pt.y);
      }
      ctx.stroke();

      ctx.translate(pNow.x, pNow.y);
      if (kind === 'drone') {
        ctx.rotate(ang * 0.45);
        // Compact dark FPV quadcopter with payload & spinning blurred rotor discs
        ctx.fillStyle = '#1E2226';
        ctx.strokeStyle = '#0B0D0F';
        ctx.lineWidth = 1.5;
        ctx.beginPath(); ctx.roundRect(-14, -4, 28, 8, 2); ctx.fill(); ctx.stroke();
        ctx.fillStyle = '#4B5542'; // underslung warhead
        ctx.beginPath(); ctx.roundRect(-9, 4, 20, 7, 3); ctx.fill(); ctx.stroke();
        // Blurred rotor discs
        ctx.fillStyle = 'rgba(210, 220, 228, 0.45)';
        ctx.beginPath();
        ctx.ellipse(-15, -7, 11, 2.2, 0, 0, Math.PI * 2);
        ctx.ellipse(15, -7, 11, 2.2, 0, 0, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = '#E04840';
        ctx.beginPath(); ctx.arc(11, -1, 2.0, 0, Math.PI * 2); ctx.fill();
      } else {
        // Spinning tactical frag grenade
        ctx.rotate(u * 14.0);
        ctx.fillStyle = '#3B4834';
        ctx.strokeStyle = '#141912';
        ctx.lineWidth = 1.5;
        ctx.beginPath(); ctx.ellipse(0, 0, 7.5, 9.5, 0, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
        ctx.fillStyle = '#7E848A';
        ctx.fillRect(-3.5, -13, 7, 4.5);
      }
      ctx.restore();
      return pNow;
    },

    // Persistent battlefield smoke column for ruined streets / burning vehicles
    smokePlume(ctx, pos, size, t, opts) {
      const o = opts || {};
      const s = clamp(isFiniteNum(size) ? size : 1.0, 0.3, 3.0);
      const seed = isFiniteNum(o.seed) ? o.seed : Math.round(pos.x * 17 + pos.y * 7);
      const windX = isFiniteNum(o.windX) ? o.windX : 36;
      const count = 10;
      ctx.save();
      for (let i = 0; i < count; i++) {
        const phase = ((t * 0.24 + i / count + DeterministicRNG.hash01(seed + i * 19)) % 1.0);
        const px = pos.x + windX * phase * 3.0 * s + Math.sin(phase * 5.0 + i) * 14 * s;
        const py = pos.y - phase * 260 * s;
        const rad = (20 + phase * 68) * s;
        const alpha = Math.sin(phase * Math.PI) * 0.34;
        const g = ctx.createRadialGradient(px, py, rad * 0.15, px, py, rad);
        g.addColorStop(0, `rgba(38, 40, 44, ${alpha.toFixed(2)})`);
        g.addColorStop(1, 'rgba(38, 40, 44, 0)');
        ctx.fillStyle = g;
        ctx.beginPath(); ctx.arc(px, py, rad, 0, Math.PI * 2); ctx.fill();
      }
      ctx.restore();
    }
  };

  // ==================== Multi-Layer 2.5D Parallax StageMap (Outdoor + 5 Diverse Interiors/Streets) ====================
  const MAP_PRESET_LIST = [
    'winter_base', 'forest_camp', 'urban_night', 'studio_diorama',
    'interior_concrete_hall', 'interior_brick_breach', 'interior_basement_bunker',
    'interior_corridor_stairs', 'street_ruined_village'
  ];

  class StageMap {
    static get SCALE_TABLE() { return WORLD_SCALE; }
    // Consistent perspective depth foreshortening between horizonY (685) and foreground groundY (920)
    static getPerspectiveScale(y, opts) {
      const o = opts || {};
      const horizonY = isFiniteNum(o.horizonY) ? o.horizonY : 685;
      const nearY = isFiniteNum(o.nearY) ? o.nearY : 920;
      const farScale = isFiniteNum(o.farScale) ? o.farScale : 0.48;
      const nearScale = isFiniteNum(o.nearScale) ? o.nearScale : 1.38;
      const u = clamp((y - horizonY) / Math.max(1, nearY - horizonY), -0.15, 1.35);
      return clamp(lerp(farScale, nearScale, u), 0.35, 1.85);
    }
    // Helper computing exact draw scale for 'soldier' | 'tank' | 'truck' | 'house' at depth Y
    static getScaleForUnit(unitType, y, opts) {
      const pScale = StageMap.getPerspectiveScale(y, opts);
      // Note: 'tank' and 'house_facade' props ALREADY encode WORLD_SCALE ratios (1.55x / 2.60x) inside their local geometry!
      // 'armored_truck' base local height is ~185px, so normalize to truckHeight (1.90 * 268 = 509px -> ratio ~2.75) when requested
      if (unitType === 'truck') return pScale * (WORLD_SCALE.truckHeight * WORLD_SCALE.refSoldierPx / 185.0);
      return pScale;
    }

    constructor(preset, opts) {
      this.preset = preset || 'winter_base';
      const defaultWeather = (
        this.preset === 'urban_night' ? 'rain' :
        this.preset === 'winter_base' ? 'snow' :
        this.preset.startsWith('interior_') ? 'dust' : 'dust'
      );
      this.opts = Object.assign({
        seed: 101,
        weather: defaultWeather,
        weatherDensity: this.preset.startsWith('interior_') ? 0.45 : 1.0,
        timeOfDay: 'dusk',
        props: []
      }, opts || {});
      this._buildStaticLayers();
    }

    _buildStaticLayers() {
      const rng = new DeterministicRNG(this.opts.seed);
      this.stars = [];
      for (let i = 0; i < 65; i++) {
        this.stars.push({ x: rng.range(0, 1920), y: rng.range(20, 420), r: rng.range(0.8, 2.0), ph: rng.range(0, 6.28) });
      }
      this.clouds = [];
      for (let i = 0; i < 7; i++) {
        this.clouds.push({ x: rng.range(-100, 2000), y: rng.range(70, 290), w: rng.range(220, 440), h: rng.range(36, 74), sp: rng.range(4, 14) });
      }
      this.farTrees = [];
      for (let i = 0; i < 42; i++) {
        this.farTrees.push({ x: -120 + i * 54 + rng.range(-16, 16), h: rng.range(95, 195), w: rng.range(34, 62) });
      }
      this.midTrees = [];
      for (let i = 0; i < 14; i++) {
        const x = -80 + i * 160 + rng.range(-35, 35);
        // Leave clean center composition framing for actors
        if (x > 460 && x < 1460) continue;
        this.midTrees.push({ x, h: rng.range(220, 340), w: rng.range(75, 118) });
      }
      this.particles = [];
      const pCount = Math.round(115 * clamp(this.opts.weatherDensity, 0, 2.5));
      for (let i = 0; i < pCount; i++) {
        this.particles.push({
          x0: rng.range(-150, 2070),
          y0: rng.range(-120, 1120),
          depth: rng.range(0.45, 1.45),
          speedY: rng.range(65, 175),
          driftX: rng.range(-55, -18),
          size: rng.range(1.6, 4.4),
          phase: rng.range(0, 6.28)
        });
      }
    }

    _drawPineTree(ctx, x, baseY, w, h, color, snowCap) {
      ctx.fillStyle = color;
      for (let tier = 0; tier < 3; tier++) {
        const ty = baseY - h * (0.28 + tier * 0.25);
        const tw = w * (1.0 - tier * 0.24);
        const th = h * 0.44;
        ctx.beginPath();
        ctx.moveTo(x, ty - th);
        ctx.lineTo(x + tw * 0.5, ty);
        ctx.lineTo(x - tw * 0.5, ty);
        ctx.closePath();
        ctx.fill();
        if (snowCap) {
          ctx.fillStyle = 'rgba(218, 230, 242, 0.32)';
          ctx.beginPath();
          ctx.moveTo(x, ty - th);
          ctx.lineTo(x + tw * 0.26, ty - th * 0.42);
          ctx.lineTo(x - tw * 0.22, ty - th * 0.45);
          ctx.closePath();
          ctx.fill();
          ctx.fillStyle = color;
        }
      }
    }

    _renderInteriorOrStreet(ctx, t, camera, w, h) {
      const p = this.preset;
      ctx.save();
      if (p === 'interior_concrete_hall') {
        // Blown-out industrial concrete hall: cool slate columns, oblique daylight window shaft on far left (clear of actor heads!)
        const bg = ctx.createLinearGradient(0, 0, 0, h);
        bg.addColorStop(0, '#161A1E'); bg.addColorStop(0.65, '#252B30'); bg.addColorStop(1, '#14171A');
        ctx.fillStyle = bg; ctx.fillRect(0, 0, w, h);

        if (camera) camera.applyStageTransform(ctx, 0.72);
        // Back wall concrete panels
        ctx.fillStyle = '#2B3136'; ctx.fillRect(-200, 60, w + 400, 680);
        ctx.strokeStyle = 'rgba(12, 14, 16, 0.45)'; ctx.lineWidth = 2;
        for (let x = -120; x < w + 240; x += 240) {
          ctx.beginPath(); ctx.moveTo(x, 60); ctx.lineTo(x, 740); ctx.stroke();
        }
        // Broken industrial window on left edge (x: 110..340, safely away from center actor heads!)
        ctx.fillStyle = '#3D5062'; ctx.fillRect(110, 140, 230, 280);
        ctx.strokeStyle = '#181C20'; ctx.lineWidth = 6; ctx.strokeRect(110, 140, 230, 280);
        ctx.beginPath(); ctx.moveTo(225, 140); ctx.lineTo(225, 420); ctx.moveTo(110, 280); ctx.lineTo(340, 280); ctx.stroke();
        // Diagonal volumetric daylight shaft across floor
        const shaft = ctx.createLinearGradient(120, 150, 740, 880);
        shaft.addColorStop(0, 'rgba(190, 212, 230, 0.16)');
        shaft.addColorStop(1, 'rgba(190, 212, 230, 0)');
        ctx.fillStyle = shaft;
        ctx.beginPath(); ctx.moveTo(110, 140); ctx.lineTo(340, 140); ctx.lineTo(860, 860); ctx.lineTo(420, 860); ctx.closePath(); ctx.fill();
        // Heavy concrete pillars framing edges
        ctx.fillStyle = '#1D2227';
        ctx.fillRect(-40, 40, 110, 720);
        ctx.fillRect(1780, 40, 130, 720);
        // Ceiling I-beam
        ctx.fillStyle = '#161A1E'; ctx.fillRect(-200, 40, w + 400, 65);
        ctx.restore();

        // Concrete floor + crates on edges
        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 1.0);
        const fl = ctx.createLinearGradient(0, 700, 0, h);
        fl.addColorStop(0, '#32373C'); fl.addColorStop(1, '#181B1F');
        ctx.fillStyle = fl; ctx.fillRect(-300, 700, w + 600, h - 620);
        drawStageProp(ctx, 'crate_stack', 240, 755, 0.92, t);
        drawStageProp(ctx, 'sandbags', 1620, 765, 1.05, t);
        for (const pr of this.opts.props) drawStageProp(ctx, pr.type, pr.x, pr.y, pr.scale, t);
        ctx.restore();
      } else if (p === 'interior_brick_breach') {
        // Assaulted red-brick interior with jagged shell breach on far right & warm dusk sky beyond
        const sky = ctx.createLinearGradient(0, 0, 0, h);
        sky.addColorStop(0, '#1B1C24'); sky.addColorStop(0.6, '#3B2F2C'); sky.addColorStop(1, '#1A1615');
        ctx.fillStyle = sky; ctx.fillRect(0, 0, w, h);

        if (camera) camera.applyStageTransform(ctx, 0.74);
        // Weathered dusty brick wall
        const bw = ctx.createLinearGradient(0, 60, 0, 740);
        bw.addColorStop(0, '#442C24'); bw.addColorStop(0.55, '#52352A'); bw.addColorStop(1, '#2D1E19');
        ctx.fillStyle = bw; ctx.fillRect(-200, 60, w + 400, 680);
        ctx.strokeStyle = 'rgba(20, 12, 10, 0.34)'; ctx.lineWidth = 1.6;
        for (let ry = 85; ry < 720; ry += 32) {
          ctx.beginPath(); ctx.moveTo(-200, ry); ctx.lineTo(w + 200, ry); ctx.stroke();
        }
        // Jagged shell breach on right side (x: 1380..1760) showing twilight exterior & rubble
        ctx.fillStyle = '#252B36';
        ctx.beginPath();
        ctx.moveTo(1420, 690); ctx.lineTo(1380, 420); ctx.lineTo(1465, 225);
        ctx.lineTo(1640, 185); ctx.lineTo(1755, 340); ctx.lineTo(1735, 690);
        ctx.closePath(); ctx.fill();
        ctx.strokeStyle = '#221511'; ctx.lineWidth = 5; ctx.stroke();
        // Fallen timber ceiling beam
        ctx.save(); ctx.translate(180, 90); ctx.rotate(0.18);
        ctx.fillStyle = '#3B2B1F'; ctx.fillRect(0, 0, 460, 26); ctx.restore();
        ctx.restore();

        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 1.0);
        const fl = ctx.createLinearGradient(0, 700, 0, h);
        fl.addColorStop(0, '#3B2E28'); fl.addColorStop(1, '#1A1513');
        ctx.fillStyle = fl; ctx.fillRect(-300, 700, w + 600, h - 620);
        // Brick rubble piles near breach
        ctx.fillStyle = '#3F2820';
        ctx.beginPath(); ctx.moveTo(1340, 745); ctx.lineTo(1480, 675); ctx.lineTo(1640, 705); ctx.lineTo(1760, 750); ctx.closePath(); ctx.fill();
        drawStageProp(ctx, 'table', 290, 775, 0.95, t);
        for (const pr of this.opts.props) drawStageProp(ctx, pr.type, pr.x, pr.y, pr.scale, t);
        ctx.restore();
      } else if (p === 'interior_basement_bunker') {
        // Low-ceiling reinforced concrete bunker with warm caged overhead tungsten lamps & steel blast door
        ctx.fillStyle = '#0E1012'; ctx.fillRect(0, 0, w, h);
        if (camera) camera.applyStageTransform(ctx, 0.72);
        ctx.fillStyle = '#202427'; ctx.fillRect(-200, 120, w + 400, 620);
        // Ribbed bunker ceiling arches
        ctx.fillStyle = '#141719'; ctx.fillRect(-200, 0, w + 400, 145);
        for (let ax = 60; ax < w; ax += 420) {
          ctx.fillStyle = '#181B1E'; ctx.fillRect(ax, 120, 48, 620);
        }
        // Heavy steel blast door on left edge
        ctx.fillStyle = '#2B3134'; ctx.strokeStyle = '#0E1012'; ctx.lineWidth = 4;
        ctx.fillRect(130, 280, 195, 420); ctx.strokeRect(130, 280, 195, 420);
        ctx.beginPath(); ctx.arc(285, 495, 22, 0, Math.PI * 2); ctx.stroke();
        // Overhead caged warm tungsten lamps (positioned high at y=155, clear of actor faces!)
        for (const lx of [520, 1400]) {
          const glow = ctx.createRadialGradient(lx, 175, 6, lx, 220, 320);
          glow.addColorStop(0, 'rgba(246, 200, 126, 0.34)');
          glow.addColorStop(0.45, 'rgba(220, 165, 88, 0.10)');
          glow.addColorStop(1, 'rgba(220, 165, 88, 0)');
          ctx.fillStyle = glow; ctx.beginPath(); ctx.arc(lx, 220, 320, 0, Math.PI * 2); ctx.fill();
          ctx.fillStyle = '#F8DDA2'; ctx.beginPath(); ctx.arc(lx, 162, 10, 0, Math.PI * 2); ctx.fill();
        }
        ctx.restore();

        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 1.0);
        const fl = ctx.createLinearGradient(0, 700, 0, h);
        fl.addColorStop(0, '#262A2D'); fl.addColorStop(1, '#111315');
        ctx.fillStyle = fl; ctx.fillRect(-300, 700, w + 600, h - 620);
        drawStageProp(ctx, 'sandbags', 1610, 765, 1.0, t);
        for (const pr of this.opts.props) drawStageProp(ctx, pr.type, pr.x, pr.y, pr.scale, t);
        ctx.restore();
      } else if (p === 'interior_corridor_stairs') {
        // Residential/office narrow hallway with olive-grey plaster, recessed stair landing & cool moonlight window
        ctx.fillStyle = '#111519'; ctx.fillRect(0, 0, w, h);
        if (camera) camera.applyStageTransform(ctx, 0.72);
        ctx.fillStyle = '#2B312E'; ctx.fillRect(-200, 80, w + 400, 640);
        // Lower dado wainscot strip
        ctx.fillStyle = '#1E2522'; ctx.fillRect(-200, 440, w + 400, 280);
        ctx.fillStyle = '#141917'; ctx.fillRect(-200, 434, w + 400, 8);
        // Wooden doorframe left & recessed dark stair landing right
        ctx.fillStyle = '#2F251E'; ctx.fillRect(150, 240, 185, 465);
        ctx.fillStyle = '#121518'; ctx.fillRect(168, 258, 149, 447);
        ctx.fillStyle = '#181E24'; ctx.fillRect(1480, 180, 290, 525);
        // Cool moonlight strip through stairwell window
        ctx.fillStyle = 'rgba(165, 198, 228, 0.18)';
        for (let sy = 220; sy <= 340; sy += 28) ctx.fillRect(1530, sy, 180, 14);
        ctx.restore();

        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 1.0);
        const fl = ctx.createLinearGradient(0, 700, 0, h);
        fl.addColorStop(0, '#2C2824'); fl.addColorStop(1, '#141210');
        ctx.fillStyle = fl; ctx.fillRect(-300, 700, w + 600, h - 620);
        for (const pr of this.opts.props) drawStageProp(ctx, pr.type, pr.x, pr.y, pr.scale, t);
        ctx.restore();
      } else {
        // 'street_ruined_village' — Eastern-European ruined street with perspective-scaled houses (houseHeight=2.6),
        // power lines, tank tracks & distant smoke columns (100% clean negative space behind center actor heads!)
        const sky = ctx.createLinearGradient(0, 0, 0, h * 0.72);
        sky.addColorStop(0, '#131820'); sky.addColorStop(0.55, '#28313C'); sky.addColorStop(1, '#464A4F');
        ctx.fillStyle = sky; ctx.fillRect(0, 0, w, h);

        // Distant horizon ridge + soft smoke columns on far edges
        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 0.30);
        ctx.fillStyle = '#1F262D';
        ctx.beginPath(); ctx.moveTo(-200, 700);
        ctx.lineTo(180, 625); ctx.lineTo(640, 650); ctx.lineTo(1180, 615); ctx.lineTo(1680, 645); ctx.lineTo(2200, 695);
        ctx.lineTo(2200, 760); ctx.lineTo(-200, 760); ctx.closePath(); ctx.fill();
        VFX.smokePlume(ctx, { x: 240, y: 635 }, 0.9, t, { seed: 301, windX: 28 });
        VFX.smokePlume(ctx, { x: 1710, y: 630 }, 1.1, t, { seed: 409, windX: 28 });
        ctx.restore();

        // Midground ruined houses strictly calibrated to WORLD_SCALE (houseHeight=2.6, placed on flanks leaving clean sky/haze behind center!)
        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 0.65);
        drawStageProp(ctx, 'house_facade', 175, 712, StageMap.getPerspectiveScale(712), t);
        drawStageProp(ctx, 'house_facade', 1745, 718, StageMap.getPerspectiveScale(718), t);
        // Utility pole & sagging power cable on far left flank
        ctx.strokeStyle = '#1B1E22'; ctx.lineWidth = 7;
        ctx.beginPath(); ctx.moveTo(410, 705); ctx.lineTo(410, 310); ctx.stroke();
        ctx.lineWidth = 1.6; ctx.strokeStyle = 'rgba(20, 24, 28, 0.55)';
        ctx.beginPath(); ctx.moveTo(-120, 340); ctx.quadraticCurveTo(145, 392, 410, 330); ctx.stroke();
        ctx.restore();

        // Asphalt / dirt village road with muddy tank tracks
        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 1.0);
        const road = ctx.createLinearGradient(0, 685, 0, h);
        road.addColorStop(0, '#444647'); road.addColorStop(0.28, '#36383A'); road.addColorStop(1, '#1E2022');
        ctx.fillStyle = road; ctx.fillRect(-300, 684, w + 600, h - 600);
        // Muddy shoulder & twin tank tread impressions
        ctx.fillStyle = 'rgba(28, 25, 22, 0.32)';
        ctx.fillRect(-300, 738, w + 600, 22);
        ctx.fillRect(-300, 818, w + 600, 26);
        for (const pr of this.opts.props) drawStageProp(ctx, pr.type, pr.x, pr.y, pr.scale, t);
        ctx.restore();
      }
      this._renderWeather(ctx, t, camera, w, h, false);
    }

    render(ctx, t, camera, w, h) {
      if (this.preset.startsWith('interior_') || this.preset === 'street_ruined_village') {
        this._renderInteriorOrStreet(ctx, t, camera, w, h);
        return;
      }
      // 1. Sky gradient (parallax 0.0)
      const sky = ctx.createLinearGradient(0, 0, 0, h * 0.72);
      if (this.preset === 'winter_base') {
        sky.addColorStop(0, '#0D141D');
        sky.addColorStop(0.52, '#1A2736');
        sky.addColorStop(1, '#314252');
      } else if (this.preset === 'forest_camp') {
        sky.addColorStop(0, '#0C1119');
        sky.addColorStop(0.55, '#1D2936');
        sky.addColorStop(1, '#3B4249');
      } else if (this.preset === 'urban_night') {
        sky.addColorStop(0, '#07090D');
        sky.addColorStop(0.6, '#12161E');
        sky.addColorStop(1, '#202630');
      } else {
        sky.addColorStop(0, '#08080A');
        sky.addColorStop(1, '#141518');
      }
      ctx.fillStyle = sky;
      ctx.fillRect(0, 0, w, h);

      // Stars & cold moon / ambient glow
      if (this.preset !== 'studio_diorama') {
        for (const st of this.stars) {
          const tw = 0.35 + 0.65 * Math.abs(Math.sin(t * 0.8 + st.ph));
          ctx.fillStyle = `rgba(220, 232, 245, ${(tw * 0.45).toFixed(2)})`;
          ctx.beginPath();
          ctx.arc(st.x, st.y, st.r, 0, Math.PI * 2);
          ctx.fill();
        }
        // Subtle moon glow
        const mx = w * 0.78, my = h * 0.20;
        const mg = ctx.createRadialGradient(mx, my, 12, mx, my, 240);
        mg.addColorStop(0, 'rgba(215, 228, 245, 0.28)');
        mg.addColorStop(1, 'rgba(215, 228, 245, 0)');
        ctx.fillStyle = mg;
        ctx.beginPath();
        ctx.arc(mx, my, 240, 0, Math.PI * 2);
        ctx.fill();
      }

      // Drifting clouds (parallax 0.12) — soft multi-lobe volumetric mist puffs
      ctx.save();
      if (camera) camera.applyStageTransform(ctx, 0.12);
      for (const c of this.clouds) {
        const cx = ((c.x + t * c.sp) % (w + 600)) - 300;
        const lobes = [
          [0, 0, c.w * 0.45, c.h * 0.55],
          [-c.w * 0.26, c.h * 0.12, c.w * 0.30, c.h * 0.42],
          [c.w * 0.25, c.h * 0.08, c.w * 0.32, c.h * 0.44]
        ];
        for (const [ox, oy, rx, ry] of lobes) {
          const cg = ctx.createRadialGradient(cx + ox, c.y + oy, 4, cx + ox, c.y + oy, rx);
          cg.addColorStop(0, 'rgba(175, 196, 218, 0.085)');
          cg.addColorStop(0.6, 'rgba(165, 186, 208, 0.035)');
          cg.addColorStop(1, 'rgba(160, 180, 202, 0)');
          ctx.fillStyle = cg;
          ctx.save();
          ctx.translate(cx + ox, c.y + oy);
          ctx.scale(1.0, ry / Math.max(rx, 1));
          ctx.beginPath();
          ctx.arc(0, 0, rx, 0, Math.PI * 2);
          ctx.fill();
          ctx.restore();
        }
      }
      ctx.restore();

      // 2. Far mountain ridge (parallax 0.25)
      if (this.preset !== 'studio_diorama') {
        ctx.save();
        if (camera) camera.applyStageTransform(ctx, 0.25);
        ctx.fillStyle = this.preset === 'winter_base' ? '#1E2C3A' : '#151B22';
        ctx.beginPath();
        ctx.moveTo(-200, h * 0.72);
        const peaks = [[-120, 560], [180, 430], [490, 520], [820, 390], [1180, 495], [1540, 415], [1890, 515], [2200, 560]];
        for (const [px, py] of peaks) ctx.lineTo(px, py);
        ctx.lineTo(2200, h * 0.78);
        ctx.closePath();
        ctx.fill();
        ctx.restore();
      }

      // 3. Distant treeline + outpost silhouettes (parallax 0.48)
      ctx.save();
      if (camera) camera.applyStageTransform(ctx, 0.48);
      if (this.preset === 'winter_base' || this.preset === 'forest_camp') {
        for (const tr of this.farTrees) {
          this._drawPineTree(ctx, tr.x, 678, tr.w, tr.h, '#16202A', this.preset === 'winter_base');
        }
        if (this.preset === 'winter_base') {
          // Barracks building silhouette with warm illuminated windows
          ctx.fillStyle = '#1B222A';
          ctx.fillRect(180, 540, 460, 138);
          ctx.fillStyle = '#242C36';
          ctx.fillRect(168, 528, 484, 16);
          for (let wx = 216; wx <= 566; wx += 74) {
            ctx.fillStyle = '#D9B16A';
            ctx.fillRect(wx, 574, 42, 34);
            const wg = ctx.createRadialGradient(wx + 21, 591, 4, wx + 21, 591, 58);
            wg.addColorStop(0, 'rgba(232, 186, 108, 0.26)');
            wg.addColorStop(1, 'rgba(232, 186, 108, 0)');
            ctx.fillStyle = wg;
            ctx.beginPath();
            ctx.arc(wx + 21, 591, 58, 0, Math.PI * 2);
            ctx.fill();
          }
          // Watchtower on far right
          drawStageProp(ctx, 'watchtower', 1640, 682, 0.92, t);
        }
      }
      ctx.restore();

      // 4. Midground stage, fence/wall, props & ground plane (parallax 0.78 -> 1.0)
      ctx.save();
      if (camera) camera.applyStageTransform(ctx, 0.80);
      if (this.preset === 'winter_base') {
        // Perimeter concrete wall + floodlight poles
        ctx.fillStyle = '#252C34';
        ctx.fillRect(-200, 616, w + 400, 74);
        ctx.strokeStyle = '#14181D';
        ctx.lineWidth = 2;
        for (let sx = -120; sx < w + 240; sx += 110) {
          ctx.beginPath();
          ctx.moveTo(sx, 616);
          ctx.lineTo(sx, 690);
          ctx.stroke();
        }
        // Midground pines framing edges
        for (const tr of this.midTrees) {
          this._drawPineTree(ctx, tr.x, 705, tr.w, tr.h, '#19252E', true);
        }
        drawStageProp(ctx, 'armored_truck', 250, 718, 0.85, t);
        drawStageProp(ctx, 'crate_stack', 1640, 725, 0.95, t);
      } else if (this.preset === 'forest_camp') {
        for (const tr of this.midTrees) {
          this._drawPineTree(ctx, tr.x, 710, tr.w, tr.h, '#17231F', false);
        }
        drawStageProp(ctx, 'campfire', 960, 748, 1.0, t);
      }
      ctx.restore();

      // 5. Ground plane (parallax 1.0)
      ctx.save();
      if (camera) camera.applyStageTransform(ctx, 1.0);
      const grd = ctx.createLinearGradient(0, 685, 0, h);
      if (this.preset === 'winter_base') {
        grd.addColorStop(0, '#9EB0C0');
        grd.addColorStop(0.22, '#7D90A2');
        grd.addColorStop(1, '#3D4B58');
      } else if (this.preset === 'forest_camp') {
        grd.addColorStop(0, '#2A332A');
        grd.addColorStop(1, '#141914');
      } else if (this.preset === 'urban_night') {
        grd.addColorStop(0, '#23272E');
        grd.addColorStop(1, '#101216');
      } else {
        grd.addColorStop(0, '#18191D');
        grd.addColorStop(1, '#0B0B0D');
      }
      ctx.fillStyle = grd;
      ctx.fillRect(-300, 684, w + 600, h - 600);

      // Ground horizon line & subtle texture bands
      ctx.strokeStyle = 'rgba(10, 14, 18, 0.45)';
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.moveTo(-300, 685);
      ctx.lineTo(w + 300, 685);
      ctx.stroke();

      if (this.preset === 'winter_base') {
        // Soft snowdrift mounds
        ctx.fillStyle = 'rgba(210, 224, 238, 0.20)';
        ctx.beginPath();
        ctx.ellipse(340, 712, 260, 24, 0, 0, Math.PI * 2);
        ctx.ellipse(1520, 720, 310, 28, 0, 0, Math.PI * 2);
        ctx.fill();
      }

      // Custom stage props
      for (const pr of this.opts.props) {
        drawStageProp(ctx, pr.type, pr.x, pr.y, pr.scale, t);
      }
      ctx.restore();

      // Background weather layer
      this._renderWeather(ctx, t, camera, w, h, false);
    }

    renderForeground(ctx, t, camera, w, h) {
      this._renderWeather(ctx, t, camera, w, h, true);

      // Restrained cinematic vignette keeping subtitle area crisp
      const vig = ctx.createRadialGradient(w * 0.5, h * 0.48, w * 0.34, w * 0.5, h * 0.5, w * 0.72);
      vig.addColorStop(0, 'rgba(0,0,0,0)');
      vig.addColorStop(1, 'rgba(4,5,8,0.48)');
      ctx.fillStyle = vig;
      ctx.fillRect(0, 0, w, h);
    }

    _renderWeather(ctx, t, camera, w, h, foregroundOnly) {
      const mode = this.opts.weather;
      if (!mode || mode === 'none') return;

      ctx.save();
      if (camera) camera.applyStageTransform(ctx, foregroundOnly ? 1.22 : 0.72);
      for (const pt of this.particles) {
        const isFg = pt.depth >= 1.05;
        if (isFg !== foregroundOnly) continue;

        const spanW = w + 320;
        const spanH = h + 240;
        let px = (pt.x0 + t * pt.driftX * pt.depth) % spanW;
        if (px < -160) px += spanW;
        let py = (pt.y0 + t * pt.speedY * pt.depth) % spanH;
        if (py < -120) py += spanH;

        if (mode === 'snow') {
          px += Math.sin(t * 2.1 + pt.phase) * 16 * pt.depth;
          const alpha = isFg ? 0.68 : 0.36;
          ctx.fillStyle = `rgba(232, 240, 248, ${alpha})`;
          ctx.beginPath();
          ctx.arc(px, py, pt.size * (isFg ? 1.15 : 0.8), 0, Math.PI * 2);
          ctx.fill();
        } else if (mode === 'rain') {
          ctx.strokeStyle = isFg ? 'rgba(185, 206, 228, 0.38)' : 'rgba(160, 182, 204, 0.22)';
          ctx.lineWidth = isFg ? 1.6 : 1.0;
          ctx.beginPath();
          ctx.moveTo(px, py);
          ctx.lineTo(px - 8, py + 24 * pt.depth);
          ctx.stroke();
        } else if (mode === 'dust' || mode === 'sparks') {
          const alpha = 0.25 + 0.35 * Math.abs(Math.sin(t * 3.0 + pt.phase));
          ctx.fillStyle = mode === 'sparks'
            ? `rgba(255, 175, 80, ${alpha.toFixed(2)})`
            : `rgba(200, 205, 212, ${(alpha * 0.5).toFixed(2)})`;
          ctx.beginPath();
          ctx.arc(px, h - py, pt.size * 0.75, 0, Math.PI * 2);
          ctx.fill();
        }
      }
      ctx.restore();
    }
  }

  // ==================== Safe-Zone Subtitle Renderer ====================
  function renderSubtitles(ctx, subData, t, w, h) {
    if (!subData || !Array.isArray(subData.subtitles)) return null;
    let active = null;
    for (const entry of subData.subtitles) {
      if (t >= entry.start && t <= entry.end) {
        active = entry;
        break;
      }
    }
    if (!active) return null;

    ctx.save();
    const fontSize = Math.round(h * 0.031); // ~33px at 1080p
    const speakerFontSize = Math.round(h * 0.017);
    ctx.font = `600 ${fontSize}px "Inter", sans-serif`;

    const cleanSubWord = (w) => String(w || '').replace(/\+(?=[аеёиоуыэюяАЕЁИОУЫЭЮЯ])/g, '').replace(/\u0301/g, '');
    const rawWords = Array.isArray(active.words) && active.words.length > 0
      ? active.words
      : active.text.split(/\s+/).map(word => ({ word, start: active.start, end: active.end }));
    const words = rawWords.map(wd => ({ word: cleanSubWord(wd.word), start: wd.start, end: wd.end }));

    const maxTextWidth = w * 0.76;
    const lines = [];
    let currentLine = [];
    let currentWidth = 0;
    const spaceW = ctx.measureText(' ').width;

    for (const wd of words) {
      const ww = ctx.measureText(wd.word).width;
      if (currentLine.length > 0 && currentWidth + spaceW + ww > maxTextWidth) {
        lines.push({ words: currentLine, width: currentWidth });
        currentLine = [wd];
        currentWidth = ww;
      } else {
        currentWidth += (currentLine.length > 0 ? spaceW : 0) + ww;
        currentLine.push(wd);
      }
    }
    if (currentLine.length > 0) lines.push({ words: currentLine, width: currentWidth });

    const lineHeight = fontSize * 1.28;
    const padX = 28;
    const padY = 14;
    const speakerGap = active.speaker ? (speakerFontSize + 8) : 0;
    let boxW = 0;
    for (const ln of lines) boxW = Math.max(boxW, ln.width);
    boxW = Math.min(w * 0.84, Math.max(boxW + padX * 2, 260));
    const boxH = padY * 2 + speakerGap + lines.length * lineHeight;

    // Strictly inside 90% title-safe lower zone (bottom at 94% of 1080p = 1015px)
    const boxX = (w - boxW) * 0.5;
    const boxY = h * 0.945 - boxH;

    ctx.fillStyle = 'rgba(6, 6, 8, 0.84)';
    ctx.strokeStyle = 'rgba(230, 230, 230, 0.20)';
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.roundRect(boxX, boxY, boxW, boxH, 3);
    ctx.fill();
    ctx.stroke();

    if (active.speaker) {
      ctx.font = `600 ${speakerFontSize}px "JetBrains Mono", monospace`;
      ctx.textAlign = 'center';
      ctx.textBaseline = 'top';
      ctx.fillStyle = active.emotion === 'furious' || active.emotion === 'angry' ? '#D96868' : '#A6ADB8';
      ctx.fillText(active.speaker.toUpperCase(), w * 0.5, boxY + padY - 2);
    }

    ctx.font = `600 ${fontSize}px "Inter", sans-serif`;
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';

    for (let li = 0; li < lines.length; li++) {
      const ln = lines[li];
      let cursorX = (w - ln.width) * 0.5;
      const ly = boxY + padY + speakerGap + li * lineHeight;
      for (let wi = 0; wi < ln.words.length; wi++) {
        const wd = ln.words[wi];
        const isCurrent = t >= wd.start && t <= wd.end;
        const isSpoken = t > wd.end;
        ctx.fillStyle = isCurrent ? '#FFFFFF' : (isSpoken ? '#D0D4DA' : '#969CA6');
        ctx.fillText(wd.word, cursorX, ly);
        cursorX += ctx.measureText(wd.word).width + spaceW;
      }
    }

    ctx.restore();
    return { x: boxX, y: boxY, width: boxW, height: boxH, text: active.text, id: active.id };
  }

  // ==================== Studio Runtime & __ANIM_DEBUG__ Bridge ====================
  function createStudio(config) {
    const cfg = Object.assign({
      canvasId: 'stage',
      width: 1920,
      height: 1080,
      fps: 60,
      duration: 15.0,
      seed: 1337,
      sceneMood: 'calm',
      audioUrl: '/audio/master_mix.wav',
      lipSyncUrl: '/audio/lipsync.json',
      subtitlesUrl: '/audio/subtitles.json',
      breathsUrl: '/audio/breaths.json',
      chapters: [],
      keyEvents: []
    }, config || {});

    if (cfg.sceneMood && SCENE_MOODS.indexOf(cfg.sceneMood) !== -1) {
      _activeSceneMood = cfg.sceneMood;
    }

    const canvas = document.getElementById(cfg.canvasId);
    if (!canvas) throw new Error(`Canvas #${cfg.canvasId} not found`);
    canvas.width = cfg.width;
    canvas.height = cfg.height;
    const ctx = canvas.getContext('2d');

    const camera = new DirectorCamera(cfg.width, cfg.height);
    const trackedActors = [];
    let lipSyncData = null;
    let subtitlesData = null;
    let breathsData = null;
    let renderFrameFn = null;
    let currentTime = 0;
    let playing = false;
    let rafId = 0;
    let lastPerf = 0;
    let lastSubtitleBounds = null;
    let jsErrors = [];
    let audioEl = null;
    let audioLoaded = false;
    let assetsReady = false;

    global.addEventListener('error', (ev) => {
      const msg = String(ev.message || ev.error || 'Unknown JS error');
      jsErrors.push(msg);
      if (global.chrome && global.chrome.webview && typeof global.chrome.webview.postMessage === 'function') {
        try {
          global.chrome.webview.postMessage(JSON.stringify({ type: 'console_error', message: msg }));
        } catch (_) {}
      }
    });

    function currentChapterLabel() {
      let label = '';
      for (const ch of cfg.chapters) {
        if (isFiniteNum(ch.time) && currentTime >= ch.time) {
          label = ch.label || ch.title || '';
        }
      }
      return label;
    }

    function dominantEmotion() {
      let best = 'calm';
      let bestScore = -1;
      for (const a of trackedActors) {
        const score = (a.lipSync && a.lipSync.open > 0.12 ? 2.0 : 0.0) + (a.emotion !== 'calm' ? (a.emotionIntensity || 0.5) : 0.0);
        if (score > bestScore) {
          bestScore = score;
          best = a.emotion || 'calm';
        }
      }
      return best;
    }

    function postHostState() {
      if (global.chrome && global.chrome.webview && typeof global.chrome.webview.postMessage === 'function') {
        try {
          global.chrome.webview.postMessage(JSON.stringify({
            type: 'studio_state',
            t: currentTime,
            time: currentTime,
            duration: cfg.duration,
            fps: cfg.fps,
            playing: playing,
            chapter: currentChapterLabel(),
            emotion: dominantEmotion(),
            chapters: cfg.chapters
          }));
        } catch (_) { /* host disconnected */ }
      }
    }

    function computeSmoothSpeechCurves(lsData) {
      if (!lsData || !lsData.actors) return;
      for (const actorId of Object.keys(lsData.actors)) {
        const arr = lsData.actors[actorId];
        if (!Array.isArray(arr) || arr.length === 0) continue;
        // Deterministic Gaussian temporal low-pass (sigma = 0.14s) for silky body/head phrase motion
        const sigma = 0.14;
        const twoSig2 = 2 * sigma * sigma;
        for (let i = 0; i < arr.length; i++) {
          const ti = arr[i].t;
          let sumW = 0, sumE = 0;
          for (let j = Math.max(0, i - 12); j <= Math.min(arr.length - 1, i + 12); j++) {
            const dt = arr[j].t - ti;
            if (Math.abs(dt) > 0.42) continue;
            const w = Math.exp(-(dt * dt) / twoSig2);
            sumW += w;
            sumE += w * clamp((arr[j].energy || 0) * 1.15, 0, 1);
          }
          arr[i].smoothSpeech = sumW > 0 ? clamp(sumE / sumW, 0, 1) : 0;
        }
      }
    }

    function lookupLipSync(actorId, t) {
      if (!lipSyncData || !lipSyncData.actors || !lipSyncData.actors[actorId]) {
        return { open: 0, energy: 0, emphasis: 0, phoneme: 'idle', smoothSpeech: 0 };
      }
      const arr = lipSyncData.actors[actorId];
      const len = arr.length;
      if (len === 0) return { open: 0, energy: 0, emphasis: 0, phoneme: 'idle', smoothSpeech: 0 };

      // Continuous 60+ FPS linear interpolation between bracketing frames (zero 30 Hz stepping!)
      let lo = 0, hi = len - 1;
      while (lo <= hi) {
        const mid = (lo + hi) >> 1;
        if (arr[mid].t < t) lo = mid + 1;
        else hi = mid - 1;
      }
      const i1 = clamp(lo, 0, len - 1);
      const i0 = clamp(lo - 1, 0, len - 1);
      const f0 = arr[i0];
      const f1 = arr[i1];
      const d0 = Math.abs(f0.t - t);
      const d1 = Math.abs(f1.t - t);
      if (Math.min(d0, d1) > 0.08) {
        return { open: 0, energy: 0, emphasis: 0, phoneme: 'idle', smoothSpeech: 0 };
      }
      const span = f1.t - f0.t;
      if (i0 === i1 || span <= 1e-5 || span > 0.12) {
        return d0 <= d1 ? f0 : f1;
      }
      const alpha = clamp((t - f0.t) / span, 0, 1);
      return {
        open: lerp(f0.open || 0, f1.open || 0, alpha),
        energy: lerp(f0.energy || 0, f1.energy || 0, alpha),
        emphasis: lerp(f0.emphasis || 0, f1.emphasis || 0, alpha),
        smoothSpeech: lerp(f0.smoothSpeech || 0, f1.smoothSpeech || 0, alpha),
        phoneme: alpha < 0.5 ? (f0.phoneme || 'idle') : (f1.phoneme || 'idle')
      };
    }

    function lookupBreath(actorId, t) {
      const cues = breathsData && Array.isArray(breathsData.breaths) ? breathsData.breaths : null;
      const hasTrack = !!(cues && cues.length > 0);
      if (!hasTrack) {
        return { active: false, phase: 'idle', progress: 0, intensity: 0, type: '', hasTrack: false };
      }
      for (const c of cues) {
        if (c.actorId === actorId && t >= c.start && t <= c.end && c.end > c.start) {
          return {
            active: true,
            phase: c.phase || 'exhale',
            progress: clamp((t - c.start) / (c.end - c.start), 0, 1),
            intensity: isFiniteNum(c.intensity) ? c.intensity : 0.85,
            type: c.type || '',
            hasTrack: true
          };
        }
      }
      return { active: false, phase: 'idle', progress: 0, intensity: 0, type: '', hasTrack: true };
    }

    function drawAt(t) {
      currentTime = clamp(isFiniteNum(t) ? t : 0, 0, cfg.duration);
      camera.resetPunch();
      ctx.save();
      ctx.setTransform(1, 0, 0, 1, 0, 0);
      ctx.clearRect(0, 0, cfg.width, cfg.height);

      const frameState = {
        fps: cfg.fps,
        duration: cfg.duration,
        frame: Math.round(currentTime * cfg.fps),
        lipSyncFor: (actorId) => lookupLipSync(actorId, currentTime),
        emotionBeatFor: (actorId) => lookupLipSync(actorId, currentTime).smoothSpeech || 0,
        breathFor: (actorId) => lookupBreath(actorId, currentTime)
      };

      if (typeof renderFrameFn === 'function') {
        renderFrameFn(ctx, currentTime, frameState);
      }

      lastSubtitleBounds = renderSubtitles(ctx, subtitlesData, currentTime, cfg.width, cfg.height);
      ctx.restore();
    }

    function tick(now) {
      if (!playing) return;
      if (!lastPerf) lastPerf = now;
      const dt = clamp((now - lastPerf) * 0.001, 0, 0.05);
      lastPerf = now;

      let nextT = currentTime + dt;
      if (audioEl && audioLoaded && !audioEl.paused && isFiniteNum(audioEl.currentTime)) {
        nextT = audioEl.currentTime;
      }
      if (nextT >= cfg.duration) {
        nextT = cfg.duration;
        playing = false;
        if (audioEl) audioEl.pause();
      }
      drawAt(nextT);
      postHostState();
      if (playing) {
        rafId = global.requestAnimationFrame(tick);
      }
    }

    async function loadAssets() {
      const fetchJson = async (url) => {
        if (!url) return null;
        try {
          const r = await fetch(url, { cache: 'no-store' });
          if (r.ok) return await r.json();
        } catch (_) { /* optional asset */ }
        return null;
      };
      const [ls, subs, br] = await Promise.all([
        fetchJson(cfg.lipSyncUrl),
        fetchJson(cfg.subtitlesUrl),
        fetchJson(cfg.breathsUrl)
      ]);
      lipSyncData = ls;
      computeSmoothSpeechCurves(lipSyncData);
      subtitlesData = subs;
      breathsData = br;
      if (subs && isFiniteNum(subs.durationSec) && subs.durationSec > cfg.duration) {
        cfg.duration = subs.durationSec;
      }
      if (cfg.audioUrl) {
        audioEl = new Audio();
        audioEl.preload = 'auto';
        audioEl.src = cfg.audioUrl;
        audioEl.addEventListener('canplaythrough', () => { audioLoaded = true; }, { once: true });
      }
      assetsReady = true;
      drawAt(currentTime);
      postHostState();
    }

    const debugApi = {
      seekTo(t) {
        playing = false;
        if (rafId) global.cancelAnimationFrame(rafId);
        if (audioEl) {
          audioEl.pause();
          try { if (audioLoaded) audioEl.currentTime = clamp(t, 0, cfg.duration); } catch (_) {}
        }
        drawAt(t);
        postHostState();
        return this.getState();
      },
      play() {
        if (currentTime >= cfg.duration - 0.02) currentTime = 0;
        playing = true;
        lastPerf = 0;
        if (audioEl) {
          try {
            audioEl.currentTime = currentTime;
            audioEl.play().catch(() => {});
          } catch (_) {}
        }
        rafId = global.requestAnimationFrame(tick);
        postHostState();
      },
      pause() {
        playing = false;
        if (rafId) global.cancelAnimationFrame(rafId);
        if (audioEl) audioEl.pause();
        postHostState();
      },
      setVolume(v) {
        if (audioEl) audioEl.volume = clamp(v, 0, 1);
      },
      setAudioMuted(m) {
        if (audioEl) audioEl.muted = !!m;
      },
      setMuted(m) {
        if (audioEl) audioEl.muted = !!m;
      },
      getDuration() { return cfg.duration; },
      getFps() { return cfg.fps; },
      getChapters() { return cfg.chapters.slice(); },
      getKeyEvents() {
        const keys = new Set([0, Math.max(0, cfg.duration - 1 / cfg.fps)]);
        for (const ch of cfg.chapters) if (isFiniteNum(ch.time)) keys.add(ch.time);
        for (const ev of cfg.keyEvents) if (isFiniteNum(ev.time)) keys.add(ev.time);
        if (subtitlesData && Array.isArray(subtitlesData.subtitles)) {
          for (const sub of subtitlesData.subtitles) {
            keys.add(sub.start + 0.15);
            keys.add((sub.start + sub.end) * 0.5);
          }
        }
        return Array.from(keys).sort((a, b) => a - b);
      },
      get ready() { return assetsReady; },
      getState() {
        let hasNaN = !isFiniteNum(currentTime) || !isFiniteNum(camera.x) || !isFiniteNum(camera.y) || !isFiniteNum(camera.zoom);
        const actorStates = trackedActors.map((a) => {
          if (!isFiniteNum(a.x) || !isFiniteNum(a.y)) hasNaN = true;
          const tel = a._telemetry || null;
          if (tel && (!isFiniteNum(tel.rootX) || !isFiniteNum(tel.headX) || !isFiniteNum(tel.headY))) {
            hasNaN = true;
          }
          return {
            id: a.id,
            emotion: a.emotion,
            intensity: a.emotionIntensity,
            action: a.action,
            phoneme: a.lipSync ? a.lipSync.phoneme : 'idle',
            openness: a.lipSync ? a.lipSync.open : 0,
            root: tel ? { x: Number(tel.rootX.toFixed(2)), y: Number(tel.rootY.toFixed(2)) } : { x: a.x, y: a.y },
            head: tel ? { x: Number(tel.headX.toFixed(2)), y: Number(tel.headY.toFixed(2)), angleDeg: Number(tel.headAngleDeg.toFixed(2)) } : null,
            feetY: tel ? [Number(tel.footLY.toFixed(2)), Number(tel.footRY.toFixed(2))] : null,
            handAnchor: (tel && tel.handAnchorX !== null) ? { x: Number(tel.handAnchorX.toFixed(2)), y: Number(tel.handAnchorY.toFixed(2)) } : null,
            weaponMuzzle: (a._weaponWorld && a._weaponWorld.muzzle) ? {
              x: Number(a._weaponWorld.muzzle.x.toFixed(2)),
              y: Number(a._weaponWorld.muzzle.y.toFixed(2)),
              active: !!a._weaponWorld.active,
              dropped: !!a._weaponWorld.dropped
            } : null,
            bones: a._boneWorld || {},
            anatomy: a._anatomy || {
              errors: [],
              shoulderAttachDriftPx: 0,
              handDetachDriftPx: 0,
              elbowBendValid: true,
              kneeBendValid: true,
              armCoversChestPatch: false
            },
            isGrounded: tel ? !!tel.isGrounded : true
          };
        });
        return {
          t: currentTime,
          frame: Math.round(currentTime * cfg.fps),
          duration: cfg.duration,
          fps: cfg.fps,
          width: cfg.width,
          height: cfg.height,
          playing: playing,
          ready: assetsReady,
          camera: {
            x: Number((camera.x + camera.shakeX).toFixed(2)),
            y: Number((camera.y + camera.shakeY).toFixed(2)),
            zoom: Number((camera.zoom + camera.punchZoom).toFixed(4)),
            shotType: camera._activeShotType || 'wide'
          },
          sceneMood: _activeSceneMood,
          actors: actorStates,
          subtitleBounds: lastSubtitleBounds,
          hasNaN: hasNaN,
          jsErrors: jsErrors.slice()
        };
      }
    };

    global.__ANIM_DEBUG__ = debugApi;

    return {
      canvas,
      ctx,
      camera,
      width: cfg.width,
      height: cfg.height,
      fps: cfg.fps,
      get duration() { return cfg.duration; },
      registerActor(actor) {
        if (actor && trackedActors.indexOf(actor) === -1) trackedActors.push(actor);
        return actor;
      },
      setRenderFrame(fn) { renderFrameFn = fn; },
      start() {
        drawAt(0);
        return loadAssets();
      },
      debug: debugApi
    };
  }

  // ==================== Reusable Model & Asset Library API ====================
  const _modelCache = new Map();

  async function listModels() {
    try {
      const resp = await fetch('/api/models', { cache: 'no-store' });
      if (resp.ok) {
        const data = await resp.json();
        return Array.isArray(data.models) ? data.models : [];
      }
    } catch (_) { /* endpoint unavailable */ }
    return [];
  }

  async function fetchModelDefinition(modelId) {
    const cleanId = String(modelId || '').trim();
    if (!cleanId) throw new Error('SpaceAnim.loadModel requires a non-empty model id');
    if (_modelCache.has(cleanId)) {
      return _modelCache.get(cleanId);
    }
    const urls = [
      `/assets/models/${encodeURIComponent(cleanId)}.model.json`,
      `/library/models/${encodeURIComponent(cleanId)}.model.json`
    ];
    for (const u of urls) {
      try {
        const r = await fetch(u, { cache: 'no-store' });
        if (r.ok) {
          const doc = await r.json();
          if (doc && typeof doc === 'object' && doc.id) {
            _modelCache.set(cleanId, doc);
            return doc;
          }
        }
      } catch (_) { /* try next store */ }
    }
    throw new Error(`Saved model '${cleanId}' not found in project (/assets/models/) or studio library (/library/models/).`);
  }

  async function loadModel(modelId, overrides) {
    const def = await fetchModelDefinition(modelId);
    const ov = overrides || {};
    const category = def.category || 'character';
    if (category === 'character') {
      const basePreset = CHARACTER_PRESETS[def.basePreset] || CHARACTER_PRESETS.commander;
      const cfg = def.config || {};
      const mergedProps = Object.assign(
        {},
        basePreset.proportions || {},
        cfg.proportions || {},
        ov.proportions || {}
      );
      const mergedLayers = []
        .concat(Array.isArray(def.customLayers) ? def.customLayers : [])
        .concat(Array.isArray(ov.customLayers) ? ov.customLayers : []);
      const finalCfg = Object.assign(
        {},
        basePreset,
        cfg,
        ov,
        {
          id: ov.id || def.id,
          name: ov.name || def.name || def.id,
          modelId: def.id,
          defaultVoice: def.defaultVoice || null,
          proportions: mergedProps,
          customLayers: mergedLayers
        }
      );
      return new CharacterRig(finalCfg);
    }
    if (category === 'map') {
      const mergedOpts = Object.assign({}, def.config || {}, ov);
      return new StageMap(def.basePreset || 'winter_base', mergedOpts);
    }
    // category === 'prop' or generic asset descriptor
    return Object.assign({}, def, { config: Object.assign({}, def.config || {}, ov) });
  }

  global.SpaceAnim = {
    version: '2.1.0',
    DeterministicRNG,
    Mat2D,
    Camera25D,
    DirectorCamera,
    CharacterRig,
    StageMap,
    VFX,
    WORLD_SCALE,
    SCENE_MOODS,
    MAP_PRESET_LIST,
    setSceneMood(mood) {
      if (mood && SCENE_MOODS.indexOf(mood) !== -1) _activeSceneMood = mood;
      return _activeSceneMood;
    },
    getSceneMood() { return _activeSceneMood; },
    getScaleForUnit: StageMap.getScaleForUnit,
    getPerspectiveScale: StageMap.getPerspectiveScale,
    drawStageProp,
    solveTwoBoneIK,
    drawOrganicLimb,
    drawHand,
    segIntersectsRect,
    CHARACTER_PRESETS,
    WEAPON_MODELS,
    STRICT_BONE_ANCHORS,
    POSTURE_LIST,
    HAND_POSES,
    PROP_TYPES,
    createPresetCharacter(presetName, overrides) {
      const base = CHARACTER_PRESETS[presetName] || CHARACTER_PRESETS.commander;
      return new CharacterRig(Object.assign({}, base, overrides || {}));
    },
    listModels,
    loadModel,
    fetchModelDefinition,
    createStudio
  };
})(window);
