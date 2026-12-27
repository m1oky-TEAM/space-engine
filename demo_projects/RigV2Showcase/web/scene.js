(() => {
  'use strict';

  const SA = window.SpaceAnim;
  const DURATION = 10.0;
  const FPS = 60;

  // Briefing table + supply box right in the center between Commander (facing +1) & Soldier (facing -1)
  const TABLE_X = 960;
  const TABLE_Y = 858;
  const TABLE_SCALE = 1.12;
  const BOX_X = 960;
  const BOX_Y = Math.round(TABLE_Y - 112 * TABLE_SCALE + 2); // sits squarely on tabletop (~734)
  const BOX_TARGET = { x: BOX_X, y: BOX_Y - 26 };

  const studio = SA.createStudio({
    canvasId: 'stage',
    width: 1920,
    height: 1080,
    fps: FPS,
    duration: DURATION,
    seed: 202602,
    audioUrl: '/audio/master_mix.wav',
    lipSyncUrl: '/audio/lipsync.json',
    subtitlesUrl: '/audio/subtitles.json',
    breathsUrl: '/audio/breaths.json',
    chapters: [
      { time: 0.0, title: 'Relaxed & Attention' },
      { time: 1.4, title: 'Talk Active & PointAt Box' },
      { time: 3.1, title: 'HoldProp Radio & Folder' },
      { time: 5.2, title: 'Salute, Hips & Cross Arms' },
      { time: 6.7, title: 'Crouch Aim (2-Hand IK)' },
      { time: 8.3, title: 'Organic Walk Cycle' }
    ],
    keyEvents: [
      { time: 0.6 },
      { time: 1.9 },
      { time: 2.65 },
      { time: 3.65 },
      { time: 4.65 },
      { time: 5.65 },
      { time: 6.35 },
      { time: 7.45 },
      { time: 8.95 },
      { time: 9.55 }
    ]
  });

  const stageMap = new SA.StageMap('winter_base', {
    weather: 'snow',
    weatherDensity: 0.72,
    seed: 7742,
    props: [
      { type: 'watchtower', x: 255, y: 695, scale: 0.92 },
      { type: 'crate_stack', x: 1620, y: 748, scale: 0.96 }
    ]
  });

  const commander = SA.createPresetCharacter('commander', {
    id: 'commander',
    name: 'Командир',
    x: 680,
    y: 858,
    scale: 1.46,
    facing: 1,
    patchText: 'CMD',
    handItem: 'none'
  });

  const soldier = SA.createPresetCharacter('recruit', {
    id: 'soldier',
    name: 'Боец',
    x: 1240,
    y: 858,
    scale: 1.42,
    facing: -1,
    patchText: '04',
    nvg: true,
    nvgGlow: '#5CFF8D',
    handItem: 'none'
  });

  studio.registerActor(commander);
  studio.registerActor(soldier);

  // Full Semantic Acting API timeline exercising ALL CharacterRig v2 states on BOTH facings (+1 & -1)
  commander.setTimeline([
    {
      start: 0.0, end: 1.4,
      x: 680, y: 858, facing: 1,
      emotion: 'calm', intensity: 0.45,
      posture: 'relaxed', holdProp: 'none',
      lookAt: soldier, blendDur: 0.35
    },
    {
      start: 1.4, end: 3.1,
      x: 680, y: 858, facing: 1,
      emotion: 'calm', intensity: 0.65,
      posture: 'talk_active',
      pointAt: BOX_TARGET, pointHand: 'far', pointIntensity: 1.0,
      holdProp: 'none',
      lookAt: BOX_TARGET, blendDur: 0.36
    },
    {
      start: 3.1, end: 4.15,
      x: 680, y: 858, facing: 1,
      emotion: 'calm', intensity: 0.55,
      posture: 'relaxed',
      holdProp: 'radio', propMode: 'chest_talk',
      lookAt: soldier, blendDur: 0.35
    },
    {
      start: 4.15, end: 5.2,
      x: 680, y: 858, facing: 1,
      emotion: 'angry', intensity: 0.45,
      posture: 'relaxed',
      holdProp: 'radio', propMode: 'near_ear',
      lookAt: soldier, blendDur: 0.35
    },
    {
      start: 5.2, end: 6.0,
      x: 680, y: 858, facing: 1,
      emotion: 'angry', intensity: 0.65,
      posture: 'hands_on_hips', holdProp: 'none',
      lookAt: soldier, blendDur: 0.34
    },
    {
      start: 6.0, end: 6.7,
      x: 680, y: 858, facing: 1,
      emotion: 'calm', intensity: 0.5,
      posture: 'salute', holdProp: 'none',
      lookAt: soldier, blendDur: 0.32
    },
    {
      start: 6.7, end: 8.3,
      x: 690, y: 854, facing: -1,
      emotion: 'angry', intensity: 0.72,
      posture: 'crouch_aim', holdProp: 'none',
      lookAt: { x: 180, y: 650 }, blendDur: 0.36
    },
    {
      start: 8.3, end: 10.0,
      x: (t) => 670 - Math.min(1, Math.max(0, (t - 8.3) / 1.7)) * 210,
      y: 868, facing: -1,
      emotion: 'calm', intensity: 0.5,
      action: 'walk', actionOpts: { speed: 1.05 },
      holdProp: 'none',
      lookAt: { x: 160, y: 640 }, blendDur: 0.34
    }
  ]);

  soldier.setTimeline([
    {
      start: 0.0, end: 1.4,
      x: 1240, y: 858, facing: -1,
      emotion: 'calm', intensity: 0.4,
      posture: 'attention', holdProp: 'none',
      lookAt: commander, blendDur: 0.35
    },
    {
      start: 1.4, end: 2.25,
      x: 1185, y: 858, facing: -1,
      emotion: 'calm', intensity: 0.5,
      posture: 'lean_table', holdProp: 'none',
      lookAt: BOX_TARGET, blendDur: 0.36
    },
    {
      start: 2.25, end: 3.1,
      x: 1235, y: 858, facing: -1,
      emotion: 'calm', intensity: 0.55,
      posture: 'talk_active',
      pointAt: BOX_TARGET, pointHand: 'far', pointIntensity: 1.0,
      holdProp: 'none',
      lookAt: BOX_TARGET, blendDur: 0.35
    },
    {
      start: 3.1, end: 4.15,
      x: 1240, y: 858, facing: -1,
      emotion: 'calm', intensity: 0.5,
      posture: 'talk_active',
      holdProp: 'folder', propMode: 'present_forward',
      lookAt: commander, blendDur: 0.35
    },
    {
      start: 4.15, end: 5.2,
      x: 1240, y: 858, facing: -1,
      emotion: 'calm', intensity: 0.5,
      posture: 'relaxed',
      holdProp: 'radio', propMode: 'chest_talk',
      lookAt: commander, blendDur: 0.35
    },
    {
      start: 5.2, end: 6.0,
      x: 1240, y: 858, facing: -1,
      emotion: 'calm', intensity: 0.5,
      posture: 'salute', holdProp: 'none',
      lookAt: commander, blendDur: 0.32
    },
    {
      start: 6.0, end: 6.7,
      x: 1240, y: 858, facing: -1,
      emotion: 'calm', intensity: 0.5,
      posture: 'cross_arms', holdProp: 'none',
      lookAt: commander, blendDur: 0.34
    },
    {
      start: 6.7, end: 8.3,
      x: 1230, y: 862, facing: 1,
      emotion: 'angry', intensity: 0.65,
      posture: 'crouch_aim', holdProp: 'none',
      lookAt: { x: 1740, y: 650 }, blendDur: 0.36
    },
    {
      start: 8.3, end: 10.0,
      x: (t) => 1250 + Math.min(1, Math.max(0, (t - 8.3) / 1.7)) * 210,
      y: 868, facing: 1,
      emotion: 'calm', intensity: 0.5,
      action: 'walk', actionOpts: { speed: 1.05 },
      holdProp: 'none',
      lookAt: { x: 1760, y: 640 }, blendDur: 0.34
    }
  ]);

  const SHOT_WIDE = { x: 960, y: 625, zoom: 1.15, roll: 0 };
  const SHOT_TABLE = { x: 960, y: 635, zoom: 1.24, roll: 0 };
  const SHOT_COMBAT = { x: 960, y: 645, zoom: 1.18, roll: 0 };

  studio.setRenderFrame((ctx, t, state) => {
    const camera = studio.camera;
    const width = studio.width;
    const height = studio.height;

    // Gentle deterministic camera choreography
    if (t < 1.4) {
      camera.setShot(SHOT_WIDE);
    } else if (t < 5.2) {
      const u = Math.min(1, (t - 1.4) / 0.65);
      camera.lerpShot(SHOT_WIDE, SHOT_TABLE, u);
    } else if (t < 6.7) {
      const u = Math.min(1, (t - 5.2) / 0.55);
      camera.lerpShot(SHOT_TABLE, SHOT_WIDE, u);
    } else if (t < 8.3) {
      const u = Math.min(1, (t - 6.7) / 0.55);
      camera.lerpShot(SHOT_WIDE, SHOT_COMBAT, u);
    } else {
      const u = Math.min(1, (t - 8.3) / 0.55);
      camera.lerpShot(SHOT_COMBAT, SHOT_WIDE, u);
    }

    // Stateless deterministic weapon equip for crouch_aim window (6.7s .. 8.3s)
    if (t >= 6.7 && t < 8.3) {
      commander.equipWeapon('ak74', { aimAngle: -0.02, fireTimes: [7.42, 7.62] });
      soldier.equipWeapon('m4', { aimAngle: -0.02, fireTimes: [7.52] });
    } else {
      commander.weapon = null;
      soldier.weapon = null;
    }

    commander.applyTimeline(t);
    soldier.applyTimeline(t);

    commander.update(t, state.lipSyncFor('commander'), state.emotionBeatFor('commander'), state.breathFor('commander'));
    soldier.update(t, state.lipSyncFor('soldier'), state.emotionBeatFor('soldier'), state.breathFor('soldier'));

    // Render 2.5D parallax background
    stageMap.render(ctx, t, camera, width, height);

    // Render center briefing table & supply box inside world stage space
    ctx.save();
    camera.applyStageTransform(ctx, 1.0);
    // Keep table slightly behind characters on walk/crouch or cleanly centered between them
    SA.drawStageProp(ctx, 'table', TABLE_X, TABLE_Y, TABLE_SCALE, t);
    SA.drawStageProp(ctx, 'supply_box', BOX_X, BOX_Y, TABLE_SCALE, t);
    ctx.restore();

    // Depth-sort characters by Y so echeloned crouch_aim renders strictly back-to-front
    const actors = [commander, soldier].sort((a, b) => a.y - b.y);
    for (const actor of actors) {
      actor.render(ctx, camera, { coldWeather: true });
    }

    // Foreground drifting snow & vignette
    stageMap.renderForeground(ctx, t, camera, width, height);
  });

  studio.start();
})();
