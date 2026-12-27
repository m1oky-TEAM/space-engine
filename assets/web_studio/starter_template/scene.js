(function () {
  const studio = SpaceAnim.createStudio({
    canvasId: 'stage',
    width: 1920,
    height: 1080,
    fps: 60,
    duration: 12.0,
    seed: 2026,
    audioUrl: '/audio/master_mix.wav',
    lipSyncUrl: '/audio/lipsync.json',
    subtitlesUrl: '/audio/subtitles.json',
    chapters: [
      { time: 0.0, label: '01 Briefing' },
      { time: 6.0, label: '02 Command' }
    ],
    keyEvents: [
      { time: 0.4, label: 'Opening' },
      { time: 6.15, label: 'Emotion Peak' }
    ]
  });

  const stage = new SpaceAnim.StageMap('winter_base', { seed: 2026, weather: 'snow', weatherDensity: 1.0 });
  const commander = studio.registerActor(
    SpaceAnim.createPresetCharacter('commander', { id: 'commander', x: 640, y: 820, scale: 1.16, facing: 1 })
  );
  const recruit = studio.registerActor(
    SpaceAnim.createPresetCharacter('recruit', { id: 'recruit', x: 1260, y: 825, scale: 1.08, facing: -1 })
  );

  studio.setRenderFrame(function (ctx, t, state) {
    const cam = studio.camera;
    cam.reset();
    if (t < 6.0) {
      cam.setShot({ x: 960, y: 540, zoom: 1.02 });
      commander.setEmotion('calm', 0.6).playAction('talk_gesture', {});
      recruit.setEmotion('calm', 0.5).playAction('idle', {});
    } else {
      cam.lerpShot({ x: 960, y: 540, zoom: 1.02 }, { x: 880, y: 520, zoom: 1.14 }, (t - 6.0) / 0.5);
      commander.setEmotion('furious', 0.92).playAction('command_gesture', { startTime: 6.0 });
      recruit.setEmotion('scared', 0.85).playAction('recoil', { startTime: 6.05 });
      cam.punch(12, t - 6.05, 1);
    }

    stage.render(ctx, t, cam, studio.width, studio.height);
    commander.update(t, state.lipSyncFor('commander'), state.emotionBeatFor('commander'));
    recruit.update(t, state.lipSyncFor('recruit'), state.emotionBeatFor('recruit'));
    commander.render(ctx, cam, { coldWeather: true });
    recruit.render(ctx, cam, { coldWeather: true });
    stage.renderForeground(ctx, t, cam, studio.width, studio.height);
  });

  studio.start();
})();
