(async function () {
  const DURATION = 24.8;

  const studio = SpaceAnim.createStudio({
    canvasId: 'stage',
    width: 1920,
    height: 1080,
    fps: 30,
    duration: DURATION,
    seed: 202604,
    audioUrl: '/audio/master_mix.wav',
    lipSyncUrl: '/audio/lipsync.json',
    subtitlesUrl: '/audio/subtitles.json',
    breathsUrl: '/audio/breaths.json',
    chapters: [
      { time: 0.0,  label: '01 Проверка поста' },
      { time: 8.6,  label: '02 Вспышка ярости' },
      { time: 13.7, label: '03 Упор лёжа' }
    ],
    keyEvents: [
      { time: 1.0,  label: 'Commander Calm Inquiry' },
      { time: 5.5,  label: 'Recruit Nervous Pause' },
      { time: 9.6,  label: 'Waist-Articulated Fury Peak' },
      { time: 13.95, label: 'Pushup Entry Stage 1 Crouch' },
      { time: 14.30, label: 'Pushup Entry Stage 2 Palms Snow' },
      { time: 14.60, label: 'Pushup Entry Stage 3 Extend Plank' },
      { time: 15.80, label: 'Pushups Breath & Effort' },
      { time: 18.20, label: 'Pushups Fatigue Exhale' },
      { time: 20.75, label: 'Commander Smooth Blend To Final Order' },
      { time: 21.80, label: 'Final Stern Order' }
    ]
  });

  const stage = new SpaceAnim.StageMap('winter_base', {
    seed: 202604,
    weather: 'snow',
    weatherDensity: 1.25
  });

  // Load reusable saved character models from the project Asset Library
  const commander = studio.registerActor(
    await SpaceAnim.loadModel('cmd_northern_outpost', {
      id: 'commander',
      x: 620,
      y: 792,
      scale: 1.15,
      facing: 1
    })
  );

  const recruit = studio.registerActor(
    await SpaceAnim.loadModel('recruit_volkov_nvg', {
      id: 'recruit',
      x: 1270,
      y: 804,
      scale: 1.07,
      facing: -1
    })
  );

  // Declarative smooth-blended acting timelines (0.35-0.45s cross-fades -> ZERO 1-frame pose snaps!)
  commander.setTimeline([
    {
      start: 0.0, end: 4.10,
      x: 620, y: 792,
      emotion: 'calm', intensity: 0.65,
      action: 'talk_gesture', actionOpts: {},
      lookX: 0.75, lookY: 0.05,
      blendDur: 0.35
    },
    {
      start: 4.10, end: 6.40,
      x: 624, y: 792,
      emotion: 'sarcastic', intensity: 0.52,
      action: 'idle', actionOpts: {},
      lookX: 0.85, lookY: 0.0,
      blendDur: 0.42
    },
    {
      start: 6.40, end: 8.65,
      x: 646, y: 792,
      emotion: 'angry', intensity: 0.72,
      action: 'idle', actionOpts: {},
      lookX: 0.90, lookY: 0.0,
      blendDur: 0.45
    },
    {
      start: 8.65, end: 14.10,
      x: 706, y: 792,
      emotion: 'furious', intensity: 0.96,
      action: 'command_gesture', actionOpts: { startTime: 8.85 },
      lookX: 0.95, lookY: 0.06,
      blendDur: 0.38
    },
    {
      start: 14.10, end: 21.45,
      x: 696, y: 792,
      emotion: 'sarcastic', intensity: 0.62,
      action: 'idle', actionOpts: {},
      lookX: 0.85, lookY: 0.50,
      blendDur: 0.45
    },
    {
      start: 21.45, end: DURATION + 1.0,
      x: 702, y: 792,
      emotion: 'angry', intensity: 0.80,
      action: 'command_gesture', actionOpts: { startTime: 21.55 },
      lookX: 0.88, lookY: 0.48,
      blendDur: 0.42
    }
  ]);

  // Recruit remains on ONE constant ground plane (y = 804) through standing -> 3-stage pushup entry -> reps!
  recruit.setTimeline([
    {
      start: 0.0, end: 4.10,
      x: 1270, y: 804,
      emotion: 'calm', intensity: 0.55,
      action: 'salute', actionOpts: { startTime: 0.45 },
      lookX: 0.75, lookY: -0.05,
      blendDur: 0.35
    },
    {
      start: 4.10, end: 8.88,
      x: 1270, y: 804,
      emotion: 'scared', intensity: 0.62,
      action: 'talk_gesture', actionOpts: {},
      lookX: 0.70, lookY: 0.14,
      blendDur: 0.38
    },
    {
      start: 8.88, end: 13.18,
      x: 1300, y: 804,
      emotion: 'scared', intensity: 0.92,
      action: 'recoil', actionOpts: { startTime: 8.88 },
      lookX: 0.85, lookY: -0.08,
      blendDur: 0.32
    },
    {
      // Smoothly lower defensive arms & brace at attention before dropping into 3-stage pushup entry
      start: 13.18, end: 13.70,
      x: 1300, y: 804,
      emotion: 'scared', intensity: 0.72,
      action: 'idle', actionOpts: {},
      lookX: 0.78, lookY: 0.22,
      blendDur: 0.36
    },
    {
      // 3-stage smooth entry (crouch -> palms on snow -> extend legs) over entryDuration = 1.0s, then reps!
      start: 13.70, end: DURATION + 1.0,
      x: 1300, y: 804,
      emotion: 'tired', intensity: 0.78,
      action: 'pushups',
      actionOpts: {
        startTime: 13.70,
        entryDuration: 1.00,
        fatigueDuration: 9.2,
        repHz: 0.50,
        fatigueSlowdown: 0.24
      },
      lookX: 0.65, lookY: -0.22,
      blendDur: 0.38
    }
  ]);

  function smooth01(x) {
    const c = Math.max(0, Math.min(1, x));
    return c * c * (3 - 2 * c);
  }

  studio.setRenderFrame(function (ctx, t, state) {
    const cam = studio.camera;
    cam.reset();

    // Smooth cinematic camera choreography + single short damped punch on fury onset
    if (t < 4.15) {
      const k = smooth01(t / 4.15);
      cam.lerpShot({ x: 960, y: 545, zoom: 1.00 }, { x: 930, y: 538, zoom: 1.05 }, k);
    } else if (t < 8.75) {
      const k = smooth01((t - 4.15) / 0.85);
      cam.lerpShot({ x: 930, y: 538, zoom: 1.05 }, { x: 1010, y: 535, zoom: 1.08 }, k);
    } else if (t < 13.90) {
      const k = smooth01((t - 8.75) / 0.50);
      cam.lerpShot({ x: 1010, y: 535, zoom: 1.08 }, { x: 895, y: 548, zoom: 1.13 }, k);
      if (t >= 8.98) cam.punch(7.0, t - 8.98, 1);
    } else if (t < 21.30) {
      const k = smooth01((t - 13.90) / 0.85);
      cam.lerpShot({ x: 895, y: 548, zoom: 1.13 }, { x: 985, y: 572, zoom: 1.08 }, k);
    } else {
      const k = smooth01((t - 21.30) / 1.0);
      cam.lerpShot({ x: 985, y: 572, zoom: 1.08 }, { x: 945, y: 552, zoom: 1.03 }, k);
    }

    // Render 2.5D parallax background + actors (with smooth pose blending & breath sync!) + snow foreground
    stage.render(ctx, t, cam, studio.width, studio.height);

    commander.update(t, state.lipSyncFor('commander'), 0, state.breathFor('commander'));
    recruit.update(t, state.lipSyncFor('recruit'), 0, state.breathFor('recruit'));

    commander.render(ctx, cam, { coldWeather: true });
    recruit.render(ctx, cam, { coldWeather: true });

    stage.renderForeground(ctx, t, cam, studio.width, studio.height);
  });

  await studio.start();
})();
