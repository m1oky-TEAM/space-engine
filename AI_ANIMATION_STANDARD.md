# Space Engine Studio — 2D/2.5D Animation Production Standard & SDK Reference

This document is embedded directly into **Space Engine Studio** (`space_engine_cli --dump-ai-context`, MCP resource `space://standard/animation`, and the Studio UI `AI-контекст` action). Every automated pipeline and AI agent building animations inside `SpaceEngine` MUST adhere to these rules.

---

## 1. Non-Negotiable Quality Rules (Zero Neuroslop)

1. **No static dolls AND zero body/head jitter:**
   - Characters must NEVER stand motionless while speaking or shouting.
   - Anger/fury MUST NEVER be depicted by merely painting the face solid red.
   - **Zero high-frequency jitter:** NEVER apply high-frequency `Math.sin(t * 50+)` oscillation to a character's root, torso, legs, arms, or head, and NEVER drive body/head displacement directly from unfiltered per-frame RMS spikes.
   - **Ground-locked anchors:** Standing feet MUST stay mathematically locked to `y = 0` with flat soles (zero sliding or bouncing). During `pushups`, toes and palms MUST remain rigidly anchored to the ground via 2-bone IK while the body moves on a smooth, heavy effort curve.
   - Express `furious` / `angry` through a decisive **waist-articulated** upper-torso lunge (pelvis & legs remain grounded and upright while chest/shoulders hinge forward at the waist), elevated tense shoulders, steady authoritative `command_gesture`, deeply furrowed brows, squinted eyes, and wide `shout`/`grit` mouth articulation — plus a short damped `camera.punch()` impulse (`<= 0.25s` decay, zero lingering camera shake).
   - **Smooth pose blending & transitions (ZERO 1-frame pose snaps or teleports):** ALWAYS drive character acting via `rig.setTimeline(segments)` with `blendDur` (`0.25–0.45s`) so emotions, actions, facing, and positions interpolate smoothly instead of snapping in 1 frame. Transitions into `pushups` automatically execute a 3-stage physical entry (`crouch -> plant palms on ground -> extend legs into plank`) via `entryDuration` (`~0.95s`).
   - Speech head nods MUST stay smooth (`<= 2.0 Hz`, `±2°–3.5°`) driven by the temporally low-pass smoothed speech phrase envelope (`smoothSpeech`).
   - `qa-capture` runs an automatic **all-frame smoothness, ground-anchor & mathematical anatomy audit** that fails immediately on jitter `> 2.5 px`, foot lift `> 1.5 px`, pushup anchor drift `> 1.2 px`, or ANY **CharacterRig v2 anatomy error (`anatomyErrors > 0`)**:
     - `shoulderAttachDrift > 0.5 px` (arms MUST attach rigidly to outer `nearShoulder`/`farShoulder` sockets with zero gap)
     - `handDetachDrift > 0.5 px` (hands MUST stay locked to wrists)
     - `elbowBendSignInvalid` / `kneeBendSignInvalid` (biomechanical 2-bone IK constraints forbid backwards elbow/knee hyperextension)
     - `armCoversChestPatch` (in `relaxed`, `attention`, `talk_active`, `pointAt`, `idle_side`, `hands_on_hips`, `lean_table`, arms must never slice across the chest patch)
   - **MANDATORY Semantic Acting API (CharacterRig v2):** AI agents MUST drive characters through high-level semantic methods (`actor.lookAt(targetOrPoint)`, `actor.pointAt(worldPoint, { hand, intensity })`, `actor.holdProp(propId, mode)`, `actor.setPosture(name)`) or timeline segment fields (`posture`, `pointAt`, `pointHand`, `holdProp`, `propMode`, `lookAt`) — NEVER manually hack bone angles or draw raw stick-box limbs.
2. **Real lip-sync driven by real audio:**
   - Mouth shapes MUST be driven by `audio/lipsync.json` generated from real 48 kHz WAV voice clips (`idle`, `A`, `E`, `O`, `U`, `M`, `shout`, `grit` + syllable `emphasis`), never by fake sine-wave timers.
   - Every scene with dialogue MUST pass the **Anti-Silent-Video Gate**: every voice clip must exist and have non-zero active RMS (`>= 0.004`). If TTS fails, stop and fix it — never render a muted dialogue video.
3. **Clean frame & zero UI overlap:**
   - Player controls (Play/Pause, timeline scrubber, chapter selector, volume, Export MP4) belong strictly in Space Engine Studio's external bottom dock OUTSIDE the 1920×1080 canvas.
   - Do NOT put HTML buttons, toolbars, watermarks, or debug HUDs inside `web/index.html`.
   - Subtitles MUST render inside the bottom safe zone (`renderSubtitles`) with high-contrast dark backing pill (`rgba(6, 7, 10, 0.84)`), speaker label, and active-word highlighting, timed directly from `audio/subtitles.json`.
4. **Strict Determinism:**
   - NEVER call `Math.random()` inside animation render loops.
   - Always use `SpaceAnim.DeterministicRNG(seed)` or pure functions of `t` (time in seconds).
   - Every scene MUST expose `window.__ANIM_DEBUG__` with `seekTo(t)`, `duration`, `chapters`, `getState()`, and `ready = true` so both `qa-capture` and `export-mp4` render frame-identical output.
5. **No standard emojis, ugly bare primitives, cartoonish HUD tags, or black censor boxes:**
   - Build characters with `SpaceAnim.CharacterRig` (articulated joint pivots, volumetric cel-shading, ground shadows, gaze tracking, async blink, cold breath steam) and environments with `SpaceAnim.StageMap` + `SpaceAnim.drawStageProp` + bone-anchored `attachments`/`customLayers`.
   - **FORBIDDEN:** cartoonish floating game tags over characters' heads (`300`, `200`, `HP`, arcade hit badges) and black censor rectangles (`18+ ЦЕНЗУРА`, `CENSORED`) pasted over empty ground. Always convey injury/elimination through real cinematography: `fallToSit(0.45)`, `kneelAid(targetRig)`, bone-anchored bandages/tourniquets, and `fallBehindCover(0.40)` behind crates, terrain, or the frame edge.
6. **Squad Firing Echeloning & Weapon Discipline (Эшелонирование отряда):**
   - Whenever 2+ fighters shoot in the same direction, NEVER line them up on the same Y depth shooting into a teammate's back.
   - ALWAYS stagger fighters by depth/Y offset AND stance: front rank kneels (`action: 'kneel_aim'`), rear rank stands (`action: 'aim'` / `'aim_fire'`) with a clear firing lane over/beside the front fighter.
   - ALWAYS mount rifles/pistols through `CharacterRig.equipWeapon(...)` (`WeaponMount` 2-handed IK) — NEVER draw floating rifles behind straight outstretched arms, and ALWAYS spawn muzzle flashes/tracers/casings from `rig.getWeaponMuzzleWorldPos()` / `rig.getWeaponEjectWorldPos()`. When disarming/surrendering, ALWAYS use `rig.dropWeapon(t)` so the weapon physically drops, bounces, and stays on the ground instead of vanishing in 1 frame.
7. **Dynamic Camera Direction (FORBIDDEN: Single Static Wide Shot):**
   - NEVER film an entire scene from one static wide camera ("flat puppet theater").
   - **Shot cadence rule:** Change shot size or angle **every 4–8 seconds** using `DirectorCamera` (`cam.wide()`, `cam.closeUp(actor, { sideOffset })` chest-up during key lines, `cam.twoShot(a, b)`, `cam.trackProjectile(startPos, endPos, progress)`, `cam.setDirectorPlan(...)`), plus heavier `cam.punch(..., { explosion: true })` on blasts.
8. **Contextual Mood, Zero Stuck Smiles & Living Group Poses:**
   - ALWAYS set `sceneMood: 'combat' | 'tense' | 'calm' | 'victory'` in `createStudio(...)`. In `'combat'` / `'tense'` mode, characters default to focused `'tense'` brows and **firmly closed mouths outside speech** — background fighters MUST NEVER smile or stand with stuck open mouths during a firefight (`stuckSmileInCombat` fails QA).
   - Use `posture/action: 'surrender'` (both hands raised overhead with bent elbows + scared face + automatic `DeterministicRNG` stagger of `0.08–0.35s`, hand height, and head yaw so prisoners NEVER move like synchronized clones).
   - Use `'parachute_hang'` (bent parted legs in mid-air, hands on risers or weapon, pendulum wind sway) and `'parachute_fall'` (real downward gravity acceleration + body roll when canopy fails).
9. **Physical World Scale Table, Layered VFX & Varied Interiors/Composition:**
   - Strictly obey **`SpaceAnim.WORLD_SCALE`** (`soldierHeight = 1.0`, `tankHeight = 1.55`, `tankLength = 3.80`, `truckHeight = 1.90`, `houseHeight = 2.60`) + `StageMap.getPerspectiveScale(y)` — **tanks and armored vehicles MUST NEVER appear smaller than soldiers!**
   - Use **`SpaceAnim.VFX.explosion(ctx, pos, size, elapsedSec, { camera })`** for blasts (2-frame blinding flash -> expanding shockwave ring -> parabolic dirt clods/splinters/sparks -> billowing rising smoke -> automatic `cam.punch`).
   - NEVER reuse the exact same room across sequential building assaults — alternate across the 5 distinct architectural presets (`interior_concrete_hall`, `interior_brick_breach`, `interior_basement_bunker`, `interior_corridor_stairs`, `street_ruined_village`).
   - **Background Composition Rule:** NEVER place high-contrast flags, bright window bars, or stark vertical poles directly behind characters' heads; keep clean negative space around actor head silhouettes.

---

## 2. SpaceAnim SDK Quick Reference (`/sdk/space_anim.js`)

Global namespace: `window.SpaceAnim`

### 2.1 `CharacterRig` v2 (Anatomical 2.5D Proportions, RubberHose Limbs, 6-Pose Hands, Constrained IK)
**CharacterRig v2** (`SpaceAnim.version === '2.0.0'`) upgrades every preset and every saved `.model.json` automatically to:
- **6.5–7 head anatomical 2.5D silhouette** (tapered torso with trapezius & distinct pelvis/belt, sculpted head with jawline/ears/eyelids and ±15° 2.5D yaw parallax).
- **Rigid 3/4 outer shoulder sockets** (`nearShoulder` & `farShoulder` mathematically anchored to outer torso edges, never neck/chest center) with strict Z-order (`farArm -> farLeg -> pelvis -> torso + vest + chestPatch -> nearLeg -> neck + head + headgear -> WeaponMount -> nearArm -> heldItem`) and clean mirror symmetry for `facing = +1` and `-1`.
- **2-Pass Rigid Tapered Limbs (`SpaceAnim.drawOrganicLimb`)** — strictly straight, fixed-length tapered bone segments (upper arm, forearm, thigh, shin) bridged by seamless joint caps with unified Pass 1 exterior silhouette stroke and Pass 2 longitudinal shading, tailored cuffs, and crisp inner-crook crease + flat outer knee/elbow facet below 145° (ZERO rubbery Bezier bending, ZERO black seam lines across joints, ZERO bone stretching).
- **6-pose stylized vector hands (`SpaceAnim.drawHand`)** — `relaxed`, `open`, `point`, `fist`, `grip` (2-pass palm behind + fingers wrapped OVER held props), `salute`.
- **Biomechanical 2-Bone IK (`SpaceAnim.solveTwoBoneIK`)** — enforces valid human elbow & knee bend directions and anti-hyperextension automatically.

Built-in presets (`preset`):
- `commander` — winter ushanka, tactical parka, armor vest, `CMD` patch, `radio` in hand, stubble.
- `recruit` — olive helmet + glowing `nvg` optics, winter field jacket, light vest.
- `ranger` — green beret/beanie, tactical jacket, field scarf, `axe` in hand.
- `engineer` — safety cap, industrial overalls, safety harness, `flashlight` in hand.
- `host` — studio presenter haircut, dark blazer, handheld `microphone`.

Customization fields (JSON or JS object, also persisted in `web/characters.json` via MCP `character_configure`, 100% backwards-compatible with `.model.json`):
- `id`, `name`, `preset`, `facing` (`1` right / `-1` left), `scale` (`0.6..1.8`)
- `skin`, `hair`, `stubble`, `browColor`, `eyeColor`, `proportions` (`{ shoulderW, torsoH, headScale, legScale }`)
- `coat`, `pants`, `boots`, `vest`, `hasVest`, `patchText`, `patchColor`
- `headgear` (`ushanka`/`helmet`/`beanie`/`cap`/`none`), `headgearColor`, `headgearTrim`, `nvg` (`true/false`), `nvgGlow` (hex color, e.g. `#5CFF8D`)
- `handItem` (`none`/`radio`/`folder`/`clipboard`/`flashlight`/`axe`/`tool`/`microphone`)
- `customLayers` / `attachments`: bone-anchored accessories (`head`, `torso`, `left_arm`, `right_arm`, `left_leg`, `right_leg`, `left_calf`, `right_calf`) or `{ back, front }` draw hooks.

**High-Level Semantic Acting API (PREFERRED — do NOT compute raw bone angles manually):**
- `actor.lookAt(targetOrPoint)` — accepts world `{ x, y }`, another `CharacterRig` instance (automatically tracks eye level), or `(dx, dy)` offset; smoothly steers eye gaze, ±15° 2.5D head yaw parallax, pitch, and subtle shoulder turn.
- `actor.pointAt(worldPoint, { hand: 'near' | 'far', intensity })` — solves constrained 2-bone IK from the outer shoulder directly toward `worldPoint` with `'point'` index-finger hand pose, subtle forward torso lean, and guaranteed chest-patch clearance (`actor.clearPoint()` or `pointAt(null)` clears).
- `actor.holdProp(propId, mode)` — equips `propId` (`'radio'`, `'folder'`, `'clipboard'`, `'flashlight'`, `'axe'`, `'tool'`, `'microphone'`, `'none'`) in mode `'idle_side'`, `'chest_talk'`, `'near_ear'`, or `'present_forward'` with natural IK elbow angle and `'grip'` fingers wrapped OVER the prop body.
- `actor.setPosture(name)` — sets anatomical base stance with smooth pose blending (`0.25–0.45s`) and live breathing: `'relaxed'`, `'attention'`, `'talk_active'`, `'hands_on_hips'`, `'cross_arms'`, `'salute'`, `'lean_table'`, `'crouch_aim'`, `'surrender'` (both hands overhead, bent elbows, deterministic group desync), `'parachute_hang'`, `'parachute_fall'`.
- `actor.setSceneMood(mood)` / `SpaceAnim.setSceneMood(mood)` — `'combat' | 'tense' | 'calm' | 'victory'`.
- `rig.setTimeline(segments)` + `rig.applyTimeline(t)` — declarative timeline supporting `{ start, end, x, y, facing, emotion, intensity, posture, action, actionOpts, pointAt, pointHand, pointIntensity, holdProp, propMode, lookAt, lookX, lookY, blendDur }` that smoothly cross-fades every joint, brow, eyelid, shoulder, and position over `blendDur` (`0.25–0.45s`, default `0.38s`) with zero 1-frame snapping.

Additional Actions & Combat/Tactical Methods:
- `SpaceAnim.createPresetCharacter(presetName, overrides)` — builds a customized `CharacterRig` from a built-in preset (`commander`, `recruit`, `ranger`, `engineer`, `host`).
- `rig.setEmotion(emotion, intensity)` — `emotion` in `calm`, `tense`, `angry`, `furious`, `tired`, `scared`, `panic`, `happy`, `sarcastic`; `intensity` in `0..1`.
- `rig.playAction(action, opts)` — `action` in `idle`, `walk`, `run`, `pushups` (3-stage `crouch -> palms -> plank` transition via `entryDuration`), `command_gesture`, `talk_gesture`, `aim`, `aim_fire`, `kneel_aim`, `crouch_aim`, `drop_weapon`, `salute`, `surrender`, `parachute_hang`, `parachute_fall`, `recoil`, `step_back`, `fall_to_sit`, `kneel_aid`, `fall_behind_cover` (or any posture name).
- **Two-Handed WeaponMount IK & Firing:**
  - `rig.equipWeapon('ak74' | 'm4' | 'rifle' | 'pistol', opts)` — mounts weapon stock to shoulder pocket, solves 2-bone IK for right trigger hand (`gripAnchor`) and left support hand (`handguardAnchor`) in strict Z-order (`back arm -> torso -> weapon -> support hand over handguard -> front arm over grip`), with smooth recoil kick, volumetric muzzle flash, tracer, and spinning brass casings (`fireTimes` or `fireRate`/`fireStart`/`fireEnd`).
  - `rig.getWeaponMuzzleWorldPos()` and `rig.getWeaponEjectWorldPos()` — exact world pixel coordinates `{ x, y, angle, active }` computed via `SpaceAnim.Mat2D`.
  - `rig.dropWeapon(dropTime, opts)` / `action: 'drop_weapon'` — ballistic arc drop with ground bounce; weapon stays lying permanently on the ground.
- **Strict Bone Anchors (`bodyPart`):**
  - `rig.addAttachment({ bodyPart, kind, ... })` / `customLayers` — strictly typed anchors: `head`, `torso`, `left_arm`, `right_arm`, `left_leg`, `right_leg`, `left_calf`, `right_calf`. Built-in kinds: `bandage`, `tourniquet`, `armband`, `patch` (plus custom `shapes` or `draw(ctx, rig, t)`). Every attachment transforms rigidly with its bone matrix in ALL poses (standing, walking, sitting wounded, kneeling aid).
  - `rig.getBoneWorldPos(boneName)` — returns `{ x, y, angle }` in world pixels.
- **Smooth Injury, Aid & Cover Elimination Poses:**
  - `rig.fallToSit(startTime, 0.45)` / `action: 'fall_to_sit'` — smooth collapse from standing into seated wounded posture (back arm supports on ground, front hand clutches injured calf).
  - `rig.kneelAid(targetRig, startTime)` / `action: 'kneel_aid'` — partner smoothly kneels on one knee beside `targetRig` and works with both IK hands directly at `targetRig.getBoneWorldPos('right_calf')`.
  - `rig.fallBehindCover(startTime, 0.40, { coverTopY, dir })` / `action: 'fall_behind_cover'` — smooth arc fall behind cover/crate/frame edge.
- `rig.setLookTarget(x, y)` — world-space eye gaze tracking.
- `rig.update(t, lipSyncFrame, emphasisBeat)` and `rig.render(ctx, camera, { coldWeather: true })` — updates articulated skeleton + facial acting + real lip-sync and renders ground contact shadow, depth-sorted limbs, shading, sweat/tension cues, and cold breath steam.

### 2.2 `StageMap(preset, opts)`, `WORLD_SCALE` & `drawStageProp`
Built-in 2.5D parallax map presets (`preset`):
- Outdoor: `winter_base`, `forest_camp`, `urban_night`, `studio_diorama`, `street_ruined_village` (devastated street with perspective-scaled houses, power poles, tank tracks & smoke columns).
- Diverse Interiors (rotate across multi-building assaults):
  - `interior_concrete_hall` — reinforced concrete columns, broken industrial window with volumetric daylight shaft, crates & sandbags.
  - `interior_brick_breach` — weathered red-brick room with jagged shell breach opening to dusk sky, fallen beam & rubble.
  - `interior_basement_bunker` — low-ceiling ribbed concrete bunker with overhead caged warm tungsten lamps & steel blast door.
  - `interior_corridor_stairs` — narrow residential/office hallway with olive wainscot, doorframe & recessed moonlight stairwell.

Physical World Scale Table (`SpaceAnim.WORLD_SCALE` + `StageMap.getPerspectiveScale(y)`):
- `soldierHeight = 1.0` (`268` local px at `scale = 1.0`), `tankHeight = 1.55`, `tankLength = 3.80`, `truckHeight = 1.90`, `houseHeight = 2.60`.
- Always compute depth scale with `StageMap.getPerspectiveScale(y)` / `SpaceAnim.getScaleForUnit(unitType, y)`.

Weather (`weather`): `snow`, `rain`, `dust`, `sparks`, `none`, with `weatherDensity` (`0..2.5`) and deterministic `seed`.

Volumetric 2.5D Props (`SpaceAnim.drawStageProp(ctx, type, x, y, scale, t)`):
- `tank` — Main Battle Tank calibrated strictly to `WORLD_SCALE` (`1.55×` height, `3.80×` length vs soldier at matching depth).
- `house_facade` — damaged Eastern-European masonry house calibrated to `houseHeight = 2.60`.
- `armored_truck`, `watchtower`, `campfire`, `crate_stack`, `sandbags`, `table`, `supply_box`.

### 2.3 `DirectorCamera`, `VFX` & `createStudio`
- `DirectorCamera` (`studio.camera`):
  - `cam.wide(opts)` — establishing wide shot.
  - `cam.closeUp(actor, { sideOffset, zoom })` — chest-up framing on speaking/key actor with rule-of-thirds lead room & subtitle clearance.
  - `cam.twoShot(actorA, actorB, opts)` — balanced dialogue/confrontation two-shot.
  - `cam.trackProjectile(startPos, endPos, progress, { arcHeight, zoom })` — follows grenades/FPV drones along parabolic arc (returns `{ projectilePos }`).
  - `cam.setDirectorPlan(shots)` + `cam.applyDirector(t)` — declarative shot list with hard cuts (`blendDur: 0`) or smooth dollies (`blendDur: 0.45–0.8s`).
  - `cam.punch(strength, elapsedSinceHit, dir, { explosion: true })` — damped impact/blast camera impulse (auto-reset per frame).
- `SpaceAnim.VFX`:
  - `VFX.explosion(ctx, pos, size, elapsedSec, { camera, seed, windX })` — 5-stage deterministic explosion (2-frame flash -> expanding shockwave ring + dust -> parabolic dirt/splinters/sparks -> fireball + slowly dissipating smoke -> automatic `cam.punch`).
  - `VFX.projectile(ctx, startPos, endPos, progress, { kind: 'grenade' | 'drone', arcHeight })` — flying grenade/FPV drone + smoke trail.
  - `VFX.smokePlume(ctx, pos, size, t, { seed, windX })` — persistent battlefield smoke column.
- `SpaceAnim.createStudio({ canvasId, width, height, fps, duration, seed, sceneMood, audioUrl, lipSyncUrl, subtitlesUrl, chapters, keyEvents })` wires `DirectorCamera`, `sceneMood`, `window.__ANIM_DEBUG__`, `<audio>` master mix playback, safe-zone `renderSubtitles`, and WebView2 `studio_state` messaging automatically.

### 2.4 Reusable Model & Asset Library (MANDATORY Workflow)
- **ALWAYS check existing saved models BEFORE creating new characters, props, or maps from scratch:**
  - Read MCP resources `space://project/models` and `space://library/models`, or call `asset_list_models`.
  - Load reusable models inside `web/scene.js` via `await SpaceAnim.loadModel('<id>', overrides)` and inspect available assets via `await SpaceAnim.listModels()`.
  - Saved models live in `<project>/assets/models/<id>.model.json` (project scope) and `assets/library/models/<id>.model.json` (shared studio library) alongside an auto-rendered 512×512 neutral studio preview `<id>.png`.
  - Whenever you author a well-crafted custom character, vehicle, prop, or map, **save it via MCP `asset_save_model`** (including declarative JSON `customLayers` and `defaultVoice`) so future scenes reuse it immediately without redrawing.

---

## 3. Voice, Breath/Effort, SFX, Lip-Sync & Subtitle Pipeline (`audio_script.json`)

Every Web Animation Studio project defines its soundtrack in `audio_script.json` (including clean speech + synchronized `"breaths"` layer for physical exertion & cold breath steam):
```json
{
  "durationSec": 20.2,
  "lines": [
    {
      "id": "line_01",
      "actor": "commander",
      "speaker": "Командир",
      "start": 0.35,
      "emotion": "calm",
      "voice": "ru_RU-dmitri-medium",
      "pan": -0.25,
      "text": "Волков, доложи обстановку на посту. Связь проверил?",
      "wavFile": "audio/lines/line_01.wav"
    }
  ],
  "breaths": [
    { "id": "br_01", "actor": "commander", "type": "sharp_inhale", "phase": "inhale", "start": 7.65, "intensity": 0.85, "gain": 0.55, "pan": -0.2 },
    { "id": "br_02", "actor": "recruit", "type": "pushup_exhale", "phase": "exhale", "start": 13.60, "fatigue": 0.5, "intensity": 0.95, "gain": 0.65, "pan": 0.25 }
  ],
  "sfx": [
    { "id": "sfx_radio", "preset": "radio_click", "start": 0.15, "gain": 0.55, "wavFile": "audio/sfx/sfx_radio.wav" }
  ],
  "music": [
    { "id": "bed_wind", "preset": "winter_wind_bed", "start": 0.0, "duration": 21.0, "gain": 0.28, "duckDb": -11.0, "loop": true, "wavFile": "audio/sfx/bed_wind.wav" }
  ]
}
```
- **Clean Speech Clarity Chain (`AudioPipeline.cpp`):** 85 Hz Butterworth high-pass filter, +2.5 dB presence clarity boost at 3.0 kHz, soft dynamic de-esser at 7.2 kHz, and natural punctuation micro-pauses without destructive pitch warping.
- **Flexible Voice Styles & Intentional Accents (`tts_bridge.py` + `.model.json`):**
  - Every actor supports `voiceStyle: "native_ru" | "accented"` inside `.model.json` (`defaultVoice`), `audio_script.json` (`voiceProfiles[actor]`), or individual `lines[]` — automatically persisted across episodes.
  - **`voiceStyle: "native_ru"` (default):** strictly enforces native Russian voice models (`ru_RU-dmitri-medium`, `ru_RU-denis-medium`, `ru_RU-irina-medium`, Silero `aidar`/`eugene`, Edge `ru-RU-*`) with zero accidental foreign voice artifacts, plus automatic military acronym expansion (`FPV`, `БТР`, `БМП`, `РПГ`, `ПНВ`).
  - **`voiceStyle: "accented"`:** explicitly preserves author-intended foreign/broken-Russian voices (`accentProfile`, `accentLocale`, `accentVoice`, custom `.onnx`, or F5-TTS/Fish `refAudio`) consistently across episodes (with deterministic offline fallback when disconnected).
- **Russian Pauses, Expanded Stress Dictionary & Combat/Panic Prosody (`tts_bridge.py`):** Ellipses (`...` / `…`) and sentence breaks split into separate clauses with real silence (`0.16–0.46s`). Built-in stress dictionary covers military callsigns, numerals & toponyms (`Со́кол`, `бего́м`, `ше́стеро`, `три зда́ния`, `Ма́лая Токма́чка`, `броня́`, `грана́та`, `сдаёмся`, etc.), generous tail padding prevents swallowing final endings, and `tense` / `combat` / `panic` profiles shape urgent battle intonation.
- **Organic Breath & Exertion Layer:** presets `sharp_inhale`, `anger_exhale`, `pushup_inhale`, `pushup_exhale`, `tired_pant` (multi-formant vocal-tract synthesis, or drop-in local CC0 WAVs in `assets/audio/breath/<preset>.wav`). Exports `audio/breaths.json` so `CharacterRig` expands/contracts the chest and emits cold-air mouth steam puffs 1:1 in sync with each exhale sound.
- Available built-in procedural 48 kHz realistic SFX presets: `explosion` (layered crack + sub-bass shockwave + debris + rolling rumble), `winter_wind_bed`, `snow_drop_cloth`, `pushup_snow_press`, `snow_footsteps`, `radio_click`, `impact_hit`, `heavy_breath`.

Provider fallback order (`auto` / `local`):
1. **F5-TTS / Fish Speech** (`F5_TTS_URL` / `FISH_SPEECH_URL` / `ttsConfig` / `f5-tts_infer-cli`) — supports per-actor, per-emotion voice reference clips via `"voiceRefs": { "actorId": { "calm": "path.wav", "furious": "shout.wav" } }` or per-line `"refAudio"` / `"refText"` in `audio_script.json`.
2. **Silero TTS v4** (`SILERO_TTS_URL` or local `libs/silero/v4_ru.pt` via PyTorch) — 48 kHz Russian neural TTS with native `+` stress mark support (`бег+ом`).
3. **Bundled offline Piper neural TTS** (`libs/piper/`) with automatic clause pause segmentation and verified Russian homograph stress overrides.
4. Updated `edge-tts >= 7.3.1` with automatic per-emotion prosody shaping.
5. ElevenLabs API if an API key is configured in Studio settings or `ELEVENLABS_API_KEY`.

Output artifacts produced atomically in `audio/`:
- `audio/master_mix.wav` — 48 kHz 16-bit stereo master (RMS voice normalization + smooth music auto-ducking + soft-knee compressor + `-1 dBFS` limiter).
- `audio/lipsync.json` — per-frame phoneme (`idle/A/E/O/U/M/shout/grit`), openness, RMS, and syllable emphasis per speaker.
- `audio/subtitles.json` — real-duration timed subtitle cues with per-word timing intervals.

---

## 4. Mandatory Verification Workflow (CLI & MCP)

### Via CLI (`space_engine_cli`)
1. `space_engine_cli --dump-ai-context` — print this standard.
2. `space_engine_cli create-web <Name> <ParentDir> --width 1920 --height 1080 --fps 60`
3. Author/edit `web/scene.js`, `web/characters.json`, `audio_script.json`.
4. `space_engine_cli build-audio <ProjectDir> --fps 60 --provider auto`
5. `space_engine_cli qa-capture <ProjectDir> --step 5 --contact-sheet` — captures every 5th frame + key transition/emotion/speech frames, builds labeled 3×2 contact sheets, runs the JS/NaN/Audio/UI-overlap/jitter/ground-anchor/**anatomy (`anatomyErrors = 0`)** linter.
6. Visually inspect every contact sheet PNG, fix any anatomy/timing/subtitle/composition defect, re-run QA, then pass `--cleanup` (or remove `_qa_tmp`).
7. `space_engine_cli export-mp4 <ProjectDir> <Output.mp4> --width 1920 --height 1080 --fps 60 --bitrate 12000 --workers 0` — standard **60 FPS** multi-worker CDP JPEG + GPU Chromium + HW H.264 (`h264_amf`/`h264_nvenc`/`h264_qsv` -> `libx264 veryfast crf 18`) + lossless chunk concat + 48 kHz AAC audio mux (supports `--fps 30` and arbitrary duration, no 600s limit).

### Via Local MCP Server (`mcp_server/server.py`)
- Read resources: `space://standard/animation`, `space://project/models`, `space://library/models`, `space://catalog/rigs`, `space://catalog/maps`, `space://project/state`.
- Use prompt: `create_animation`.
- Call tools:
  - `project_create_or_open`
  - `asset_list_models`, `asset_get_model`, `asset_save_model`, `asset_delete_model`
  - `character_configure`
  - `scene_write_or_update`
  - `voice_and_audio_build`
  - `qa_capture_frames(step=5, contact_sheet=true)` (returns PNG contact sheets inline as `type: "image"`, runs all-frame jitter & ground-anchor audit, and cleans temporary files immediately)
  - `export_mp4`
