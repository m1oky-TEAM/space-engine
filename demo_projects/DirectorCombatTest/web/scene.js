(async () => {
  'use strict';

  const SA = window.SpaceAnim;
  const DURATION = 12.0;
  const FPS = 60;

  const studio = SA.createStudio({
    canvasId: 'stage',
    width: 1920,
    height: 1080,
    fps: FPS,
    duration: DURATION,
    seed: 202606,
    sceneMood: 'combat', // enforces grim non-smiling combat faces outside active speech!
    audioUrl: '/audio/master_mix.wav',
    lipSyncUrl: '/audio/lipsync.json',
    subtitlesUrl: '/audio/subtitles.json',
    breathsUrl: '/audio/breaths.json',
    chapters: [
      { time: 0.0, title: 'Wide: Tank Scale & Street' },
      { time: 2.3, title: 'CloseUp: Sokol Combat Callout' },
      { time: 5.0, title: 'TrackProjectile: FPV Incoming' },
      { time: 6.2, title: 'VFX Explosion & Group Surrender' },
      { time: 9.0, title: 'Interior Breach TwoShot (Accented)' }
    ],
    keyEvents: [
      { time: 0.6 },
      { time: 3.1 },
      { time: 5.55 },
      { time: 6.20 },
      { time: 6.32 },
      { time: 6.75 },
      { time: 7.75 },
      { time: 9.45 },
      { time: 10.6 }
    ]
  });

  // Two genuinely distinct stage presets (ruined street -> breached brick interior!)
  const streetMap = new SA.StageMap('street_ruined_village', {
    weather: 'dust',
    weatherDensity: 0.55,
    seed: 4412,
    props: [
      { type: 'sandbags', x: 1150, y: 830, scale: 1.02 }
    ]
  });
  const interiorMap = new SA.StageMap('interior_brick_breach', {
    weather: 'dust',
    weatherDensity: 0.45,
    seed: 8821
  });

  // Actors (including captive_a loaded straight from .model.json with voiceStyle: 'accented'!)
  const sokol = SA.createPresetCharacter('commander', {
    id: 'sokol',
    name: 'Сокол',
    x: 520,
    y: 848,
    scale: SA.getPerspectiveScale(848),
    facing: 1,
    patchText: 'SKL',
    handItem: 'none'
  });

  const captiveA = await SA.loadModel('captive_a', {
    id: 'captive_a',
    x: 1330,
    y: 844,
    scale: SA.getPerspectiveScale(844),
    facing: -1
  });

  const captiveB = SA.createPresetCharacter('recruit', {
    id: 'captive_b',
    name: 'Боец-2',
    x: 1500,
    y: 856,
    scale: SA.getPerspectiveScale(856),
    facing: -1,
    patchText: 'B2',
    nvg: false,
    coat: '#505745',
    handItem: 'none'
  });

  // Distant airborne paratrooper demonstrating parachute_hang -> parachute_fall!
  const para = SA.createPresetCharacter('recruit', {
    id: 'para',
    name: 'Десант',
    x: 330,
    y: 430,
    scale: 0.52,
    facing: 1,
    nvg: false,
    handItem: 'none'
  });

  studio.registerActor(sokol);
  studio.registerActor(captiveA);
  studio.registerActor(captiveB);
  studio.registerActor(para);

  const DRONE_START = { x: 260, y: 420 };
  const DRONE_END   = { x: 1150, y: 812 };
  const BLAST_TIME  = 6.18;

  // DirectorCamera plan — dynamic shot cadence every 2-3s (NEVER a single static wide!)
  studio.camera.setDirectorPlan([
    { start: 0.0, end: 2.3, type: 'wide', x: 960, y: 585, zoom: 1.0, blendDur: 0.0 },
    { start: 2.3, end: 5.0, type: 'closeUp', actor: sokol, sideOffset: 54, zoom: 1.92, blendDur: 0.55 },
    { start: 5.0, end: 6.18, type: 'trackProjectile', startPos: DRONE_START, endPos: DRONE_END, arcHeight: 130, zoom: 1.38, blendDur: 0.25 },
    { start: 6.18, end: 9.0, type: 'wide', x: 1020, y: 600, zoom: 1.06, blendDur: 0.22 },
    { start: 9.0, end: 12.0, type: 'twoShot', actor: sokol, actorB: captiveA, zoom: 1.24, yOffset: -190, blendDur: 0.0 }
  ]);

  sokol.setTimeline([
    {
      start: 0.0, end: 2.3,
      x: 520, y: 848, facing: 1,
      emotion: 'tense', intensity: 0.8,
      posture: 'crouch_aim',
      lookAt: captiveA, blendDur: 0.30
    },
    {
      start: 2.3, end: 5.0,
      x: 530, y: 850, facing: 1,
      emotion: 'angry', intensity: 0.72,
      posture: 'talk_active',
      holdProp: 'radio', propMode: 'chest_talk',
      lookAt: captiveA, blendDur: 0.35
    },
    {
      start: 5.0, end: 6.8,
      x: 530, y: 850, facing: 1,
      emotion: 'furious', intensity: 0.85,
      posture: 'crouch_aim', holdProp: 'none',
      lookAt: DRONE_END, blendDur: 0.28
    },
    {
      start: 6.8, end: 9.0,
      x: 575, y: 850, facing: 1,
      emotion: 'tense', intensity: 0.8,
      action: 'aim', holdProp: 'none',
      lookAt: captiveA, blendDur: 0.35
    },
    {
      start: 9.0, end: 12.0,
      x: 680, y: 862, facing: 1,
      emotion: 'tense', intensity: 0.75,
      action: 'aim', holdProp: 'none',
      lookAt: captiveA, blendDur: 0.0
    }
  ]);

  captiveA.setTimeline([
    {
      start: 0.0, end: 6.75,
      x: 1330, y: 844, facing: -1,
      emotion: 'calm', intensity: 0.5, // automatically upgraded to grim 'tense' by sceneMood='combat'!
      posture: 'crouch_aim',
      lookAt: sokol, blendDur: 0.30
    },
    {
      start: 6.75, end: 9.0,
      x: 1330, y: 844, facing: -1,
      emotion: 'scared', intensity: 0.90,
      posture: 'surrender', actionOpts: { startTime: 6.75 },
      lookAt: sokol, blendDur: 0.30
    },
    {
      start: 9.0, end: 12.0,
      x: 1210, y: 862, facing: -1,
      emotion: 'scared', intensity: 0.92,
      posture: 'surrender', actionOpts: { startTime: 6.75 },
      lookAt: sokol, blendDur: 0.0
    }
  ]);

  captiveB.setTimeline([
    {
      start: 0.0, end: 6.75,
      x: 1500, y: 856, facing: -1,
      emotion: 'calm', intensity: 0.5, // zero stuck smile in combat!
      action: 'aim',
      lookAt: sokol, blendDur: 0.30
    },
    {
      start: 6.75, end: 9.0,
      x: 1500, y: 856, facing: -1,
      emotion: 'scared', intensity: 0.88,
      posture: 'surrender', actionOpts: { startTime: 6.75 },
      lookAt: sokol, blendDur: 0.30
    }
  ]);

  para.setTimeline([
    {
      start: 0.0, end: 5.2,
      x: 330, y: 420, facing: 1,
      emotion: 'tense', intensity: 0.7,
      action: 'parachute_hang', actionOpts: { startTime: 0.0, drawCanopy: true },
      blendDur: 0.0
    },
    {
      start: 5.2, end: 9.0,
      x: 330, y: 420, facing: 1,
      emotion: 'scared', intensity: 0.95,
      action: 'parachute_fall', actionOpts: { startTime: 5.2, gravity: 240, driftX: 24, drawCanopy: true },
      blendDur: 0.0
    }
  ]);

  studio.setRenderFrame((ctx, t, state) => {
    const camera = studio.camera;
    const width = studio.width;
    const height = studio.height;
    const isInterior = (t >= 9.0);

    // Deterministic stateless weapon state
    if (t < 2.3 || t >= 5.0) {
      sokol.equipWeapon('ak74', { aimAngle: -0.02, fireTimes: [1.10, 1.32] });
    } else {
      sokol.weapon = null;
    }
    if (t < 6.75) {
      captiveA.equipWeapon('m4', { aimAngle: -0.02 });
      captiveA._dropWeaponSpec = null;
      captiveB.equipWeapon('m4', { aimAngle: -0.02 });
      captiveB._dropWeaponSpec = null;
    } else if (!isInterior) {
      captiveA.equipWeapon('m4', { aimAngle: 0.0 });
      captiveA.dropWeapon(6.75, { vx: 55, vy: -52 });
      captiveB.equipWeapon('m4', { aimAngle: 0.0 });
      captiveB.dropWeapon(6.88, { vx: 48, vy: -46 });
    } else {
      captiveA.weapon = null;
      captiveB.weapon = null;
    }

    sokol.applyTimeline(t);
    captiveA.applyTimeline(t);
    if (!isInterior) {
      captiveB.applyTimeline(t);
      para.applyTimeline(t);
    }

    // Perspective-consistent scale in Act I vs clean medium-close scale in Act II interior
    sokol.scale = isInterior ? 1.32 : SA.getPerspectiveScale(sokol.y);
    captiveA.scale = isInterior ? 1.30 : SA.getPerspectiveScale(captiveA.y);
    captiveB.scale = SA.getPerspectiveScale(captiveB.y);

    sokol.update(t, state.lipSyncFor('sokol'), state.emotionBeatFor('sokol'), state.breathFor('sokol'));
    captiveA.update(t, state.lipSyncFor('captive_a'), state.emotionBeatFor('captive_a'), state.breathFor('captive_a'));
    if (!isInterior) {
      captiveB.update(t, state.lipSyncFor('captive_b'), state.emotionBeatFor('captive_b'), state.breathFor('captive_b'));
      para.update(t, { open: 0, energy: 0, emphasis: 0, phoneme: 'idle', smoothSpeech: 0 }, 0, null);
    }

    // Apply DirectorCamera plan BEFORE rendering (explosion VFX below adds damped cam.punch automatically!)
    camera.applyDirector(t);
    if (!isInterior && t >= BLAST_TIME && t < BLAST_TIME + 0.45) {
      camera.punch(15.0, t - BLAST_TIME, 1, { explosion: true });
    }

    if (!isInterior) {
      // Act I: Ruined village street + WORLD_SCALE Main Battle Tank (1.55x height, 3.8x length!)
      streetMap.render(ctx, t, camera, width, height);

      // Render sky paratrooper in background
      if (t < 7.8) {
        para.render(ctx, camera, { coldWeather: false });
      }

      // Render WORLD_SCALE Main Battle Tank at y = 765 (strictly taller & massively longer than soldiers!)
      ctx.save();
      camera.applyStageTransform(ctx, 1.0);
      const tankY = 768;
      SA.drawStageProp(ctx, 'tank', 940, tankY, SA.getScaleForUnit('tank', tankY), t);
      ctx.restore();

      // Render grounded actors depth-sorted
      const actors = [sokol, captiveA, captiveB].sort((a, b) => a.y - b.y);
      for (const a of actors) a.render(ctx, camera, { coldWeather: false });

      // Render flying FPV drone during trackProjectile (5.0s .. 6.18s)
      if (t >= 5.0 && t < BLAST_TIME) {
        const prog = (t - 5.0) / (BLAST_TIME - 5.0);
        ctx.save();
        camera.applyStageTransform(ctx, 1.0);
        SA.VFX.projectile(ctx, DRONE_START, DRONE_END, prog, { kind: 'drone', arcHeight: 130 });
        ctx.restore();
      }

      // Render layered 5-stage deterministic VFX.explosion at BLAST_TIME!
      if (t >= BLAST_TIME) {
        ctx.save();
        camera.applyStageTransform(ctx, 1.0);
        SA.VFX.explosion(ctx, { x: 1150, y: 825 }, 1.25, t - BLAST_TIME, { seed: 901, windX: 28 });
        ctx.restore();
      }

      streetMap.renderForeground(ctx, t, camera, width, height);
    } else {
      // Act II: Breached red-brick interior (proves room variety + accented captive surrender dialogue!)
      interiorMap.render(ctx, t, camera, width, height);
      const actors = [sokol, captiveA].sort((a, b) => a.y - b.y);
      for (const a of actors) a.render(ctx, camera, { coldWeather: false });
      interiorMap.renderForeground(ctx, t, camera, width, height);
    }
  });

  studio.start();
})();
