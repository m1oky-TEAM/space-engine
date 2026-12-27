#!/usr/bin/env python3
"""
Space Engine Studio — Local Model Context Protocol (MCP) Server.
JSON-RPC 2.0 over stdio (default) or optional local Streamable HTTP (--http 127.0.0.1:8765).
Directly links space_engine_core.dll via C ABI (core_bridge.py) and Studio Web Animation pipeline.
"""
import argparse
import base64
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from core_bridge import SpaceEngineCoreBridge

REPO_ROOT = Path(__file__).resolve().parent.parent
PROTOCOL_VERSION = "2024-11-05"

RIG_CATALOG = {
    "rigVersion": "2.1.0",
    "sdkUrl": "/sdk/space_anim.js",
    "architecture": {
        "proportions": "6.5-7 head anatomical 2.5D silhouette with sculpted head/jaw/ears/eyelids, 2.5D head yaw parallax (+/-15 deg), tapered torso, pelvis/belt, and outer 3/4 shoulder sockets",
        "limbs": "2-Pass Rigid Tapered Limbs (drawOrganicLimb) — strictly straight fixed-length bones with seamless unified outer outline, zero rubbery Bezier curves, zero internal joint seams",
        "hands": "6 stylized vector hand poses (drawHand) with thumb, palm, and 2-pass finger wrap over held props",
        "ik": "Analytical 2-bone IK (solveTwoBoneIK) with biomechanical elbow/knee bend sign constraints and anti-hyperextension",
        "anatomyQaGate": "Zero tolerance (anatomyErrors == 0): shoulderAttachDrift <= 0.5px, handDetachDrift <= 0.5px, valid elbow/knee bend sign, zero arm-over-chest-patch clipping, zero stuckSmileInCombat"
    },
    "directorCameraApi": {
        "wide": "cam.wide(opts) — establishing wide framing",
        "closeUp": "cam.closeUp(actor, { sideOffset, zoom }) — chest-up speaker framing with lead room",
        "twoShot": "cam.twoShot(actorA, actorB, opts) — balanced dialogue framing",
        "trackProjectile": "cam.trackProjectile(startPos, endPos, progress, { arcHeight, zoom }) — follows grenade/FPV drone",
        "setDirectorPlan": "cam.setDirectorPlan(shots) + cam.applyDirector(t) — mandatory shot change every 4-8 seconds",
        "punch": "cam.punch(strength, elapsedSec, dirX, { explosion: true }) — damped impact/blast camera shock"
    },
    "vfxApi": {
        "explosion": "SpaceAnim.VFX.explosion(ctx, pos, size, elapsedSec, { camera, seed, windX }) — 2-frame flash -> shockwave -> parabolic debris/sparks -> rising smoke -> auto cam.punch",
        "projectile": "SpaceAnim.VFX.projectile(ctx, startPos, endPos, progress, { kind: 'grenade'|'drone', arcHeight })",
        "smokePlume": "SpaceAnim.VFX.smokePlume(ctx, pos, size, t, { seed, windX })"
    },
    "semanticActingApi": {
        "lookAt": "actor.lookAt(targetOrPoint) — smoothly tracks another CharacterRig or world {x, y} with gaze, +/-15 deg 2.5D head yaw parallax, and shoulder turn",
        "pointAt": "actor.pointAt(worldPoint, { hand: 'near' | 'far', intensity: 1 }) — IK pointing gesture with 'point' hand pose and chest-patch clearance",
        "holdProp": "actor.holdProp(propId, mode) — holds prop in 'grip' hand with fingers wrapped OVER prop; modes: 'idle_side', 'chest_talk', 'near_ear', 'present_forward'",
        "setPosture": "actor.setPosture(name) — anatomical base stance with live breathing and smooth pose blending",
        "setSceneMood": "SpaceAnim.setSceneMood('combat'|'tense'|'calm'|'victory') — enforces focused non-smiling combat faces",
        "setTimeline": "actor.setTimeline(segments) — declarative segments supporting posture, pointAt, pointHand, holdProp, propMode, lookAt, emotion, action, blendDur"
    },
    "sceneMoods": ["combat", "tense", "calm", "victory"],
    "voiceStyles": ["native_ru", "accented"],
    "presets": {
        "commander": {
            "description": "Winter tactical commander with fur ushanka, plate carrier, CMD patch, handheld radio with live LED",
            "headgear": "ushanka", "handItem": "radio", "nvg": False, "stubble": True
        },
        "recruit": {
            "description": "Soldier/recruit with matte combat helmet, flip-down NVG with soft green optical glow, vest pouches",
            "headgear": "helmet", "handItem": "none", "nvg": True, "stubble": False
        },
        "ranger": {
            "description": "Field ranger with tactical beanie, dark slate jacket, slung utility axe",
            "headgear": "beanie", "handItem": "axe", "nvg": False, "stubble": True
        },
        "engineer": {
            "description": "Technical specialist with cap, utility rig, volumetric beam flashlight",
            "headgear": "cap", "handItem": "flashlight", "nvg": False, "stubble": False
        },
        "host": {
            "description": "Minimalist studio presenter with dark blazer and broadcast microphone",
            "headgear": "none", "handItem": "microphone", "nvg": False, "stubble": False
        }
    },
    "emotions": ["calm", "tense", "combat", "angry", "furious", "tired", "scared", "panic", "happy", "sarcastic"],
    "postures": [
        "relaxed", "attention", "talk_active", "hands_on_hips",
        "cross_arms", "salute", "lean_table", "crouch_aim",
        "surrender", "parachute_hang", "parachute_fall"
    ],
    "handPoses": ["relaxed", "open", "point", "fist", "grip", "salute"],
    "propTypes": ["none", "radio", "folder", "clipboard", "flashlight", "axe", "tool", "microphone"],
    "propModes": ["idle_side", "chest_talk", "near_ear", "present_forward"],
    "actions": [
        "idle", "walk", "run", "pushups", "command_gesture", "talk_gesture",
        "aim", "aim_fire", "kneel_aim", "crouch_aim", "drop_weapon", "salute",
        "surrender", "parachute_hang", "parachute_fall", "recoil",
        "step_back", "fall_to_sit", "kneel_aid", "fall_behind_cover"
    ],
    "weaponTypes": ["ak74", "m4", "rifle", "pistol"],
    "boneAnchors": ["head", "torso", "left_arm", "right_arm", "left_leg", "right_leg", "left_calf", "right_calf"],
    "phonemes": ["idle", "A", "E", "O", "U", "M", "shout", "grit"],
    "headgearOptions": ["none", "ushanka", "helmet", "beanie", "cap"],
    "handItems": ["none", "radio", "folder", "clipboard", "flashlight", "axe", "tool", "microphone"],
    "customizableFields": [
        "skin", "hair", "headgear", "headgearColor", "headgearTrim", "coat", "pants",
        "boots", "vest", "hasVest", "patchText", "patchColor", "stubble", "browColor",
        "eyeColor", "handItem", "nvg", "nvgGlow", "proportions"
    ]
}

MAP_CATALOG = {
    "maps": {
        "winter_base": "Twilight snowy outpost: mountains, pine forest, illuminated barracks, watchtower searchlight, concrete perimeter wall, armored truck, snowdrifts",
        "forest_camp": "Deep pine clearing at dusk with flickering campfire glow and layered treeline parallax",
        "urban_night": "Atmospheric rain-slicked dark street/rooftop silhouette without neon cliches",
        "studio_diorama": "Clean editorial dark showcase cyclorama for dialogues and explainers",
        "street_ruined_village": "Devastated village street with WORLD_SCALE houses (2.6x), power poles, tank tracks, craters, and distant smoke columns",
        "interior_concrete_hall": "Industrial reinforced-concrete hall with columns, oblique daylight window shaft, crates and sandbags",
        "interior_brick_breach": "Assaulted weathered red-brick room with jagged shell breach opening to dusk sky, fallen timber beam and rubble",
        "interior_basement_bunker": "Low-ceiling ribbed concrete bunker with overhead warm caged tungsten lamps and heavy steel blast door",
        "interior_corridor_stairs": "Narrow residential/office hallway with olive wainscot, wooden doorframe and cool moonlight stairwell"
    },
    "worldScaleTable": {
        "soldierHeight": 1.0,
        "tankHeight": 1.55,
        "tankLength": 3.80,
        "truckHeight": 1.90,
        "houseHeight": 2.60
    },
    "weatherModes": ["snow", "rain", "dust", "sparks", "none"],
    "props": ["armored_truck", "tank", "house_facade", "watchtower", "campfire", "crate_stack", "sandbags", "table", "supply_box"]
}

TOOLS_SPEC = [
    {
        "name": "project_create_or_open",
        "description": "Create a new 2D/2.5D Web Animation Studio project or open an existing project via space_engine_core.dll.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "mode": {"type": "string", "enum": ["create", "open"], "description": "Operation mode"},
                "name": {"type": "string", "description": "Project name (required for mode='create')"},
                "path": {"type": "string", "description": "Parent directory for create, or project directory / .sesproj.json path for open"},
                "width": {"type": "integer", "default": 1920},
                "height": {"type": "integer", "default": 1080},
                "fps": {"type": "integer", "default": 60}
            },
            "required": ["mode", "path"]
        }
    },
    {
        "name": "scene_write_or_update",
        "description": "Write or update web/index.html, web/scene.js, web/styles.css, or audio_script.json with automatic JS/JSON syntax verification.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_dir": {"type": "string", "description": "Optional project directory (defaults to currently open project)"},
                "file_kind": {"type": "string", "enum": ["html", "js", "css", "audio_script"]},
                "content": {"type": "string", "description": "Full UTF-8 file content"},
                "validate_syntax": {"type": "boolean", "default": True}
            },
            "required": ["file_kind", "content"]
        }
    },
    {
        "name": "character_configure",
        "description": "Create or customize a 2D/2.5D character rig preset inside the project's web/characters.json.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_dir": {"type": "string"},
                "actor_id": {"type": "string"},
                "preset": {"type": "string", "enum": ["commander", "recruit", "ranger", "engineer", "host"]},
                "overrides": {"type": "object", "description": "Custom palette, headgear, NVG, handItem, patchText, proportions, x, y, scale, facing"}
            },
            "required": ["actor_id", "preset"]
        }
    },
    {
        "name": "voice_and_audio_build",
        "description": "Synthesize expressive dialogue voices + SFX, verify non-silence (hard anti-silent-video gate), compute spectral WAV lip-sync, and mix 48kHz stereo master WAV.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_dir": {"type": "string"},
                "fps": {"type": "integer", "default": 60},
                "provider": {"type": "string", "enum": ["auto", "local", "f5-tts", "fish-speech", "silero", "piper", "edge-tts", "elevenlabs"], "default": "auto"}
            }
        }
    },
    {
        "name": "qa_capture_frames",
        "description": "Deterministically seek and capture every Nth frame (default step=5) plus key frames in headless Chromium, lint JS/NaN/audio/subtitles, return images directly in MCP response, and delete temp files.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_dir": {"type": "string"},
                "step": {"type": "integer", "default": 5},
                "contact_sheet": {"type": "boolean", "default": True},
                "max_images": {"type": "integer", "default": 6}
            }
        }
    },
    {
        "name": "export_mp4",
        "description": "High-speed multi-worker 60 FPS Web Animation export (CDP JPEG -> HW H.264 / libx264 -> concat + 48kHz AAC audio mux, no 600s limit).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "project_dir": {"type": "string"},
                "output_mp4": {"type": "string"},
                "width": {"type": "integer", "default": 1920},
                "height": {"type": "integer", "default": 1080},
                "fps": {"type": "integer", "default": 60},
                "bitrate_kbps": {"type": "integer", "default": 12000},
                "workers": {"type": "integer", "default": 0, "description": "Parallel render workers (0 = auto min(6, max(2, cpu//2)))"}
            },
            "required": ["output_mp4"]
        }
    },
    {
        "name": "asset_save_model",
        "description": "Validate and save a reusable 2D/2.5D character, prop, or map model (.model.json) to the project or shared Studio library and auto-render its neutral studio PNG preview.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scope": {"type": "string", "enum": ["project", "library"], "default": "project"},
                "project_dir": {"type": "string", "description": "Required if scope='project' and no project is open"},
                "render_preview": {"type": "boolean", "default": True},
                "model": {
                    "type": "object",
                    "description": "Model schema: id, name, category (character|prop|map), version, basePreset, tags, defaultVoice, config, customLayers",
                    "required": ["id", "name", "category"]
                }
            },
            "required": ["model"]
        }
    },
    {
        "name": "asset_list_models",
        "description": "List saved reusable models from the current project and/or shared Studio library, with optional category and tag filters.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scope": {"type": "string", "enum": ["all", "project", "library"], "default": "all"},
                "category": {"type": "string", "enum": ["all", "character", "prop", "map"], "default": "all"},
                "tag": {"type": "string", "default": ""},
                "project_dir": {"type": "string"}
            }
        }
    },
    {
        "name": "asset_get_model",
        "description": "Fetch full JSON definition (and optional PNG preview) of a saved model by ID from project or library.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "id": {"type": "string"},
                "scope": {"type": "string", "enum": ["auto", "project", "library"], "default": "auto"},
                "include_preview": {"type": "boolean", "default": False},
                "project_dir": {"type": "string"}
            },
            "required": ["id"]
        }
    },
    {
        "name": "asset_delete_model",
        "description": "Delete a saved model (.model.json and its preview .png) from project or Studio library.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "id": {"type": "string"},
                "scope": {"type": "string", "enum": ["project", "library"], "default": "project"},
                "project_dir": {"type": "string"}
            },
            "required": ["id"]
        }
    }
]


class SpaceEngineMCPServer:
    def __init__(self, repo_root: Path):
        self.repo_root = repo_root.resolve()
        self.core = SpaceEngineCoreBridge(self.repo_root)
        self.last_qa_report: dict | None = None

    def close(self) -> None:
        self.core.close()

    def _resolve_project_dir(self, explicit: str | None) -> Path:
        if explicit and explicit.strip():
            return Path(explicit).resolve()
        opened = self.core.get_open_project()
        if opened and opened.get("rootPath"):
            return Path(opened["rootPath"]).resolve()
        raise ValueError("No project_dir supplied and no project is currently open.")

    def _read_standard_md(self) -> str:
        p = self.repo_root / "AI_ANIMATION_STANDARD.md"
        if p.exists():
            return p.read_text(encoding="utf-8")
        return "# AI_ANIMATION_STANDARD.md not found in workspace."

    def _build_project_state(self) -> dict:
        opened = self.core.get_open_project()
        state: dict = {
            "projectOpen": opened is not None,
            "project": opened,
            "ffmpeg": self.core.probe_ffmpeg(),
            "lastQaReport": self.last_qa_report,
        }
        if opened and opened.get("rootPath"):
            root = Path(opened["rootPath"])
            state["files"] = {
                "indexHtml": (root / "web" / "index.html").exists(),
                "sceneJs": (root / "web" / "scene.js").exists(),
                "charactersJson": (root / "web" / "characters.json").exists(),
                "audioScript": (root / "audio_script.json").exists(),
                "masterMixWav": (root / "audio" / "master_mix.wav").exists(),
                "lipSyncJson": (root / "audio" / "lipsync.json").exists(),
                "subtitlesJson": (root / "audio" / "subtitles.json").exists(),
            }
            sub_path = root / "audio" / "subtitles.json"
            if sub_path.exists():
                try:
                    state["subtitlesSummary"] = json.loads(sub_path.read_text(encoding="utf-8"))
                except Exception:
                    pass
        return state

    # ==================== Tool Implementations ====================
    def _tool_project_create_or_open(self, args: dict) -> dict:
        mode = args.get("mode", "open")
        path = str(args.get("path", "")).strip()
        if not path:
            raise ValueError("'path' is required")
        if mode == "create":
            name = str(args.get("name", "")).strip()
            if not name:
                raise ValueError("'name' is required when mode='create'")
            info = self.core.create_web_project(
                name=name,
                parent_dir=path,
                width=int(args.get("width", 1920)),
                height=int(args.get("height", 1080)),
                fps=int(args.get("fps", 60)),
            )
        else:
            info = self.core.open_project(path)
        return {"content": [{"type": "text", "text": json.dumps(info, ensure_ascii=False, indent=2)}]}

    def _tool_scene_write_or_update(self, args: dict) -> dict:
        proj = self._resolve_project_dir(args.get("project_dir"))
        kind = args.get("file_kind")
        content = str(args.get("content", ""))
        validate = bool(args.get("validate_syntax", True))

        rel_map = {
            "html": Path("web/index.html"),
            "js": Path("web/scene.js"),
            "css": Path("web/styles.css"),
            "audio_script": Path("audio_script.json"),
        }
        if kind not in rel_map:
            raise ValueError(f"Unsupported file_kind: {kind}")

        if validate:
            if kind == "audio_script":
                parsed = json.loads(content)
                if not isinstance(parsed, dict):
                    raise ValueError("audio_script.json must be a JSON object")
            elif kind == "js":
                node_bin = shutil.which("node")
                if node_bin:
                    with tempfile.NamedTemporaryFile("w", suffix=".js", encoding="utf-8", delete=False) as tf:
                        tf.write(content)
                        tmp_js = tf.name
                    try:
                        res = subprocess.run([node_bin, "--check", tmp_js], capture_output=True, text=True)
                        if res.returncode != 0:
                            raise ValueError(f"JavaScript syntax error:\n{res.stderr.strip()}")
                    finally:
                        Path(tmp_js).unlink(missing_ok=True)

        target = proj / rel_map[kind]
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(content, encoding="utf-8")
        return {
            "content": [{
                "type": "text",
                "text": json.dumps({"written": str(target), "bytes": len(content.encode("utf-8")), "syntaxValidated": validate}, ensure_ascii=False)
            }]
        }

    def _tool_character_configure(self, args: dict) -> dict:
        proj = self._resolve_project_dir(args.get("project_dir"))
        actor_id = str(args.get("actor_id", "")).strip()
        preset = str(args.get("preset", "commander")).strip()
        overrides = args.get("overrides") or {}
        if not actor_id:
            raise ValueError("'actor_id' is required")
        if preset not in RIG_CATALOG["presets"]:
            raise ValueError(f"Unknown preset '{preset}'. Allowed: {list(RIG_CATALOG['presets'].keys())}")

        chars_path = proj / "web" / "characters.json"
        chars_path.parent.mkdir(parents=True, exist_ok=True)
        data = {"schemaVersion": 1, "characters": {}}
        if chars_path.exists():
            try:
                loaded = json.loads(chars_path.read_text(encoding="utf-8"))
                if isinstance(loaded, dict) and isinstance(loaded.get("characters"), dict):
                    data = loaded
            except Exception:
                pass

        entry = {"id": actor_id, "preset": preset, "overrides": overrides}
        data["characters"][actor_id] = entry
        chars_path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        return {"content": [{"type": "text", "text": json.dumps({"charactersFile": str(chars_path), "configured": entry}, ensure_ascii=False, indent=2)}]}

    def _tool_voice_and_audio_build(self, args: dict) -> dict:
        proj = self._resolve_project_dir(args.get("project_dir"))
        fps = int(args.get("fps", 60))
        provider = str(args.get("provider", "auto"))
        report = self.core.web_build_audio(str(proj), fps=fps, provider=provider)
        return {"content": [{"type": "text", "text": json.dumps(report, ensure_ascii=False, indent=2)}]}

    def _tool_qa_capture_frames(self, args: dict) -> dict:
        proj = self._resolve_project_dir(args.get("project_dir"))
        step = max(1, int(args.get("step", 5)))
        contact_sheet = bool(args.get("contact_sheet", True))
        max_images = max(1, min(20, int(args.get("max_images", 6))))

        renderer_py = self.repo_root / "assets" / "web_studio" / "tools" / "web_renderer.py"
        sdk_dir = self.repo_root / "assets" / "web_studio" / "sdk"
        report_file = proj / "_mcp_qa_report.json"

        cmd = [
            sys.executable, str(renderer_py), "qa-capture",
            "--project", str(proj),
            "--sdk-dir", str(sdk_dir),
            "--step", str(step),
            "--report-json", str(report_file),
        ]
        if contact_sheet:
            cmd.append("--contact-sheet")

        res = subprocess.run(cmd, capture_output=True, text=True)
        report = {}
        if report_file.exists():
            try:
                report = json.loads(report_file.read_text(encoding="utf-8"))
            finally:
                report_file.unlink(missing_ok=True)

        img_paths = report.get("contactSheets", []) if contact_sheet else report.get("frames", [])
        if not img_paths:
            img_paths = report.get("frames", [])

        content_blocks: list[dict] = []
        encoded_count = 0
        for p_str in img_paths[:max_images]:
            p = Path(p_str)
            if p.exists():
                b64 = base64.b64encode(p.read_bytes()).decode("ascii")
                content_blocks.append({
                    "type": "image",
                    "data": b64,
                    "mimeType": "image/png"
                })
                encoded_count += 1

        # Immediately clean up temporary QA directory on disk after embedding PNGs into MCP response
        qa_tmp = proj / "_qa_tmp"
        if qa_tmp.exists():
            shutil.rmtree(qa_tmp, ignore_errors=True)

        clean_report = {
            "passed": bool(report.get("passed", False) and res.returncode == 0),
            "capturedFrames": int(report.get("capturedFrames", 0)),
            "contactSheetCount": int(report.get("contactSheetCount", 0)),
            "returnedImageCount": encoded_count,
            "jsErrorCount": int(report.get("jsErrorCount", 0)),
            "jsErrors": report.get("jsErrors", []),
            "nanDetected": bool(report.get("nanDetected", False)),
            "audioValid": bool(report.get("audioValid", False)),
            "audioMessage": report.get("audioMessage", ""),
            "subtitleOverlapCount": int(report.get("subtitleOverlapCount", 0)),
            "jitterEventsCount": int(report.get("jitterEventsCount", 0)),
            "maxRootJitterPx": float(report.get("maxRootJitterPx", 0.0)),
            "maxHeadJitterPx": float(report.get("maxHeadJitterPx", 0.0)),
            "footLiftCount": int(report.get("footLiftCount", 0)),
            "anchorDriftCount": int(report.get("anchorDriftCount", 0)),
            "anatomyErrorsCount": int(report.get("anatomyErrorsCount", 0)),
            "maxShoulderDriftPx": float(report.get("maxShoulderDriftPx", 0.0)),
            "maxHandDriftPx": float(report.get("maxHandDriftPx", 0.0)),
            "elbowViolationsCount": int(report.get("elbowViolationsCount", 0)),
            "kneeViolationsCount": int(report.get("kneeViolationsCount", 0)),
            "chestPatchClipCount": int(report.get("chestPatchClipCount", 0)),
            "anatomySamples": report.get("anatomySamples", []),
            "jitterSamples": report.get("jitterSamples", []),
            "summary": report.get("summary", res.stdout.strip() or res.stderr.strip()),
            "tempCleaned": not qa_tmp.exists(),
        }
        self.last_qa_report = clean_report
        content_blocks.insert(0, {"type": "text", "text": json.dumps(clean_report, ensure_ascii=False, indent=2)})
        return {"content": content_blocks, "isError": not clean_report["passed"]}

    def _tool_export_mp4(self, args: dict) -> dict:
        proj = self._resolve_project_dir(args.get("project_dir"))
        out_mp4 = str(args.get("output_mp4", "")).strip()
        if not out_mp4:
            raise ValueError("'output_mp4' is required")
        result = self.core.web_export_mp4(
            project_dir=str(proj),
            output_mp4=out_mp4,
            width=int(args.get("width", 1920)),
            height=int(args.get("height", 1080)),
            fps=int(args.get("fps", 60)),
            bitrate_kbps=int(args.get("bitrate_kbps", 12000)),
            workers=int(args.get("workers", 0)),
        )
        return {"content": [{"type": "text", "text": json.dumps(result, ensure_ascii=False, indent=2)}]}

    # ==================== Reusable Model / Asset Library Tools ====================
    def _models_dir_for_scope(self, scope: str, project_dir_arg: str | None) -> Path:
        if scope == "library":
            return self.repo_root / "assets" / "library" / "models"
        proj = self._resolve_project_dir(project_dir_arg)
        return proj / "assets" / "models"

    @staticmethod
    def _validate_model_id(raw_id: str) -> str:
        clean = str(raw_id or "").strip()
        if not re.match(r"^[a-zA-Z0-9_-]{1,64}$", clean):
            raise ValueError("Model 'id' must match ^[a-zA-Z0-9_-]{1,64}$")
        return clean

    def _list_models_in_dir(self, folder: Path, scope: str) -> list[dict]:
        if not folder.exists():
            return []
        out: list[dict] = []
        for fp in sorted(folder.glob("*.model.json")):
            try:
                doc = json.loads(fp.read_text(encoding="utf-8"))
                mid = str(doc.get("id") or fp.name.replace(".model.json", "")).strip()
                prev_name = doc.get("previewImage") or f"{mid}.png"
                prev_path = folder / prev_name
                out.append({
                    "id": mid,
                    "name": doc.get("name", mid),
                    "category": doc.get("category", "character"),
                    "version": doc.get("version", "1.0.0"),
                    "basePreset": doc.get("basePreset", ""),
                    "tags": doc.get("tags", []),
                    "defaultVoice": doc.get("defaultVoice"),
                    "scope": scope,
                    "modelPath": str(fp),
                    "previewPath": str(prev_path) if prev_path.exists() else "",
                })
            except Exception:
                continue
        return out

    def _tool_asset_save_model(self, args: dict) -> dict:
        scope = str(args.get("scope", "project")).strip().lower()
        if scope not in ("project", "library"):
            raise ValueError("scope must be 'project' or 'library'")
        raw_model = args.get("model")
        if not isinstance(raw_model, dict):
            raise ValueError("'model' must be a JSON object")

        mid = self._validate_model_id(raw_model.get("id", ""))
        name = str(raw_model.get("name", "")).strip() or mid
        category = str(raw_model.get("category", "character")).strip().lower()
        if category not in ("character", "prop", "map"):
            raise ValueError("category must be 'character', 'prop', or 'map'")

        base_preset = str(raw_model.get("basePreset", "")).strip()
        if category == "character":
            if not base_preset:
                base_preset = "commander"
            if base_preset not in RIG_CATALOG["presets"]:
                raise ValueError(f"Unknown character basePreset '{base_preset}'")
        elif category == "prop" and base_preset and base_preset not in MAP_CATALOG["props"]:
            raise ValueError(f"Unknown prop basePreset '{base_preset}'")
        elif category == "map" and base_preset and base_preset not in MAP_CATALOG["maps"]:
            raise ValueError(f"Unknown map basePreset '{base_preset}'")

        tags = raw_model.get("tags") or []
        if not isinstance(tags, list):
            raise ValueError("'tags' must be an array of strings")
        clean_tags = [str(t).strip() for t in tags if str(t).strip()]

        config = raw_model.get("config") or {}
        if not isinstance(config, dict):
            raise ValueError("'config' must be a JSON object")

        custom_layers = raw_model.get("customLayers") or []
        if not isinstance(custom_layers, list):
            raise ValueError("'customLayers' must be an array")

        normalized = {
            "schemaVersion": 1,
            "id": mid,
            "name": name,
            "category": category,
            "version": str(raw_model.get("version", "1.0.0")).strip() or "1.0.0",
            "basePreset": base_preset,
            "tags": clean_tags,
            "defaultVoice": raw_model.get("defaultVoice") if isinstance(raw_model.get("defaultVoice"), dict) else None,
            "config": config,
            "customLayers": custom_layers,
            "previewImage": f"{mid}.png",
        }

        target_dir = self._models_dir_for_scope(scope, args.get("project_dir"))
        target_dir.mkdir(parents=True, exist_ok=True)
        model_file = target_dir / f"{mid}.model.json"
        tmp_file = target_dir / f"{mid}.model.json.tmp"
        tmp_file.write_text(json.dumps(normalized, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        os.replace(tmp_file, model_file)

        # Also sync Studio library to build-qt/assets/library if saving to shared library
        if scope == "library":
            build_lib_dir = self.repo_root / "build-qt" / "assets" / "library" / "models"
            if (self.repo_root / "build-qt" / "assets").exists():
                build_lib_dir.mkdir(parents=True, exist_ok=True)
                shutil.copy2(model_file, build_lib_dir / model_file.name)

        preview_file = target_dir / f"{mid}.png"
        preview_rendered = False
        if bool(args.get("render_preview", True)):
            renderer_py = self.repo_root / "assets" / "web_studio" / "tools" / "web_renderer.py"
            sdk_dir = self.repo_root / "assets" / "web_studio" / "sdk"
            res = subprocess.run(
                [sys.executable, str(renderer_py), "render-model-preview",
                 "--model-json", str(model_file), "--sdk-dir", str(sdk_dir),
                 "--output", str(preview_file), "--size", "512"],
                capture_output=True, text=True
            )
            if res.returncode != 0 or not preview_file.exists():
                raise RuntimeError(f"Failed rendering model preview: {res.stderr.strip() or res.stdout.strip()}")
            preview_rendered = True
            if scope == "library":
                build_lib_dir = self.repo_root / "build-qt" / "assets" / "library" / "models"
                if build_lib_dir.exists():
                    shutil.copy2(preview_file, build_lib_dir / preview_file.name)

        summary = {
            "saved": True,
            "scope": scope,
            "id": mid,
            "name": name,
            "category": category,
            "modelPath": str(model_file),
            "previewPath": str(preview_file) if preview_rendered else "",
            "loadSnippet": f"await SpaceAnim.loadModel('{mid}')",
        }
        blocks: list[dict] = [{"type": "text", "text": json.dumps(summary, ensure_ascii=False, indent=2)}]
        if preview_rendered and preview_file.exists():
            blocks.append({
                "type": "image",
                "data": base64.b64encode(preview_file.read_bytes()).decode("ascii"),
                "mimeType": "image/png",
            })
        return {"content": blocks}

    def _tool_asset_list_models(self, args: dict) -> dict:
        scope = str(args.get("scope", "all")).strip().lower()
        cat_filter = str(args.get("category", "all")).strip().lower()
        tag_filter = str(args.get("tag", "")).strip().lower()

        items: list[dict] = []
        if scope in ("all", "project"):
            try:
                pdir = self._models_dir_for_scope("project", args.get("project_dir"))
                items.extend(self._list_models_in_dir(pdir, "project"))
            except ValueError:
                if scope == "project":
                    raise
        if scope in ("all", "library"):
            ldir = self._models_dir_for_scope("library", None)
            items.extend(self._list_models_in_dir(ldir, "library"))

        filtered = []
        for it in items:
            if cat_filter != "all" and it.get("category") != cat_filter:
                continue
            if tag_filter and not any(tag_filter in str(t).lower() for t in it.get("tags", [])):
                continue
            filtered.append(it)

        return {"content": [{"type": "text", "text": json.dumps({"count": len(filtered), "models": filtered}, ensure_ascii=False, indent=2)}]}

    def _tool_asset_get_model(self, args: dict) -> dict:
        mid = self._validate_model_id(args.get("id", ""))
        scope = str(args.get("scope", "auto")).strip().lower()
        include_preview = bool(args.get("include_preview", False))

        search_scopes = ["project", "library"] if scope == "auto" else [scope]
        found_path: Path | None = None
        found_scope = ""
        for sc in search_scopes:
            try:
                folder = self._models_dir_for_scope(sc, args.get("project_dir"))
            except ValueError:
                continue
            cand = folder / f"{mid}.model.json"
            if cand.exists():
                found_path = cand
                found_scope = sc
                break

        if not found_path:
            raise FileNotFoundError(f"Model '{mid}' not found in scope '{scope}'")

        doc = json.loads(found_path.read_text(encoding="utf-8"))
        prev_file = found_path.parent / (doc.get("previewImage") or f"{mid}.png")
        result = {
            "scope": found_scope,
            "modelPath": str(found_path),
            "previewPath": str(prev_file) if prev_file.exists() else "",
            "model": doc,
        }
        blocks: list[dict] = [{"type": "text", "text": json.dumps(result, ensure_ascii=False, indent=2)}]
        if include_preview and prev_file.exists():
            blocks.append({
                "type": "image",
                "data": base64.b64encode(prev_file.read_bytes()).decode("ascii"),
                "mimeType": "image/png",
            })
        return {"content": blocks}

    def _tool_asset_delete_model(self, args: dict) -> dict:
        mid = self._validate_model_id(args.get("id", ""))
        scope = str(args.get("scope", "project")).strip().lower()
        if scope not in ("project", "library"):
            raise ValueError("scope must be 'project' or 'library'")

        folder = self._models_dir_for_scope(scope, args.get("project_dir"))
        model_file = folder / f"{mid}.model.json"
        if not model_file.exists():
            raise FileNotFoundError(f"Model '{mid}' does not exist in {scope} store")
        prev_file = folder / f"{mid}.png"
        model_file.unlink()
        prev_deleted = False
        if prev_file.exists():
            prev_file.unlink()
            prev_deleted = True

        return {"content": [{"type": "text", "text": json.dumps({
            "deleted": True, "id": mid, "scope": scope, "previewDeleted": prev_deleted
        }, ensure_ascii=False, indent=2)}]}

    # ==================== JSON-RPC 2.0 Dispatcher ====================
    def handle_request(self, req: dict) -> dict | None:
        method = req.get("method", "")
        req_id = req.get("id")
        params = req.get("params") or {}

        # Notifications have no id and require no response
        if req_id is None and method.startswith("notifications/"):
            return None

        try:
            if method == "initialize":
                result = {
                    "protocolVersion": PROTOCOL_VERSION,
                    "capabilities": {
                        "tools": {"listChanged": False},
                        "resources": {"subscribe": False, "listChanged": False},
                        "prompts": {"listChanged": False},
                    },
                    "serverInfo": {
                        "name": "space-engine-studio",
                        "version": "1.0.0",
                    },
                }
            elif method == "ping":
                result = {}
            elif method == "tools/list":
                result = {"tools": TOOLS_SPEC}
            elif method == "tools/call":
                name = params.get("name", "")
                t_args = params.get("arguments") or {}
                dispatch = {
                    "project_create_or_open": self._tool_project_create_or_open,
                    "scene_write_or_update": self._tool_scene_write_or_update,
                    "character_configure": self._tool_character_configure,
                    "voice_and_audio_build": self._tool_voice_and_audio_build,
                    "qa_capture_frames": self._tool_qa_capture_frames,
                    "export_mp4": self._tool_export_mp4,
                    "asset_save_model": self._tool_asset_save_model,
                    "asset_list_models": self._tool_asset_list_models,
                    "asset_get_model": self._tool_asset_get_model,
                    "asset_delete_model": self._tool_asset_delete_model,
                }
                if name not in dispatch:
                    return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32601, "message": f"Unknown tool: {name}"}}
                result = dispatch[name](t_args)
            elif method == "resources/list":
                result = {
                    "resources": [
                        {
                            "uri": "space://standard/animation",
                            "name": "Space Engine Animation Standard",
                            "description": "Embedded 2D/2.5D animation quality standard, acting rules, audio/lip-sync requirements, and forbidden anti-patterns.",
                            "mimeType": "text/markdown",
                        },
                        {
                            "uri": "space://catalog/rigs",
                            "name": "Character Rigs & Acting Catalog",
                            "description": "JSON catalog of customizable 2D/2.5D character rigs, emotions, procedural actions, and phonemes.",
                            "mimeType": "application/json",
                        },
                        {
                            "uri": "space://catalog/maps",
                            "name": "2.5D Maps, Weather & Props Catalog",
                            "description": "JSON catalog of multi-layer parallax maps, deterministic weather particles, and volumetric props.",
                            "mimeType": "application/json",
                        },
                        {
                            "uri": "space://project/state",
                            "name": "Active Project State",
                            "description": "Current open project metadata, timeline, audio tracks, and latest QA/console report.",
                            "mimeType": "application/json",
                        },
                        {
                            "uri": "space://project/models",
                            "name": "Project Saved Models",
                            "description": "Saved reusable character, prop, and map models (.model.json) inside the active project.",
                            "mimeType": "application/json",
                        },
                        {
                            "uri": "space://library/models",
                            "name": "Studio Shared Model Library",
                            "description": "Shared cross-project reusable character, prop, and map models (.model.json) in assets/library/models/.",
                            "mimeType": "application/json",
                        },
                    ]
                }
            elif method == "resources/read":
                uri = params.get("uri", "")
                if uri == "space://standard/animation":
                    result = {"contents": [{"uri": uri, "mimeType": "text/markdown", "text": self._read_standard_md()}]}
                elif uri == "space://catalog/rigs":
                    result = {"contents": [{"uri": uri, "mimeType": "application/json", "text": json.dumps(RIG_CATALOG, ensure_ascii=False, indent=2)}]}
                elif uri == "space://catalog/maps":
                    result = {"contents": [{"uri": uri, "mimeType": "application/json", "text": json.dumps(MAP_CATALOG, ensure_ascii=False, indent=2)}]}
                elif uri == "space://project/state":
                    result = {"contents": [{"uri": uri, "mimeType": "application/json", "text": json.dumps(self._build_project_state(), ensure_ascii=False, indent=2)}]}
                elif uri == "space://project/models":
                    opened = self.core.get_open_project()
                    models = self._list_models_in_dir(Path(opened["rootPath"]) / "assets" / "models", "project") if (opened and opened.get("rootPath")) else []
                    result = {"contents": [{"uri": uri, "mimeType": "application/json", "text": json.dumps({"scope": "project", "count": len(models), "models": models}, ensure_ascii=False, indent=2)}]}
                elif uri == "space://library/models":
                    models = self._list_models_in_dir(self.repo_root / "assets" / "library" / "models", "library")
                    result = {"contents": [{"uri": uri, "mimeType": "application/json", "text": json.dumps({"scope": "library", "count": len(models), "models": models}, ensure_ascii=False, indent=2)}]}
                else:
                    return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32002, "message": f"Unknown resource URI: {uri}"}}
            elif method == "prompts/list":
                result = {
                    "prompts": [
                        {
                            "name": "create_animation",
                            "description": "System workflow prompt for building a voiced, lip-synced 2D/2.5D animation in Space Engine Studio.",
                            "arguments": [
                                {"name": "topic", "description": "Scene topic or short script concept", "required": False},
                                {"name": "duration_sec", "description": "Target duration in seconds", "required": False},
                                {"name": "language", "description": "Dialogue language (default: ru)", "required": False},
                            ],
                        }
                    ]
                }
            elif method == "prompts/get":
                pname = params.get("name", "")
                pargs = params.get("arguments") or {}
                if pname != "create_animation":
                    return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32602, "message": f"Unknown prompt: {pname}"}}
                topic = pargs.get("topic", "Dramatic 2.5D dialogue scene with clear emotional shift")
                dur = pargs.get("duration_sec", "18")
                lang = pargs.get("language", "ru")
                prompt_text = (
                    f"Create a {dur}-second 2D/2.5D animated scene in Space Engine Studio.\n"
                    f"Topic: {topic}\nLanguage: {lang}\n\n"
                    "Mandatory MCP workflow:\n"
                    "1. Read resources space://standard/animation, space://library/models, space://project/models, space://catalog/rigs, and space://catalog/maps.\n"
                    "2. Call project_create_or_open to create/open a Web Animation Studio project.\n"
                    "3. Reuse existing models via SpaceAnim.loadModel(id, overrides), or save newly designed models with asset_save_model for future reuse.\n"
                    "4. Author web/scene.js and audio_script.json via scene_write_or_update. ALWAYS use CharacterRig v2 Semantic Acting API (lookAt, pointAt, holdProp, setPosture, setTimeline), DirectorCamera shot cuts every 4-8s (wide/closeUp/twoShot/trackProjectile), sceneMood ('combat'|'tense'|'calm'|'victory'), SpaceAnim.WORLD_SCALE for vehicles/buildings, VFX.explosion for blasts, and explicit voiceStyle ('native_ru'|'accented').\n"
                    "5. Call voice_and_audio_build to generate crisp speech, natural breaths, spectral lip-sync, and 48kHz stereo master mix.\n"
                    "6. Call qa_capture_frames(step=5, contact_sheet=true), inspect EVERY contact sheet and verify 0 anatomyErrors, 0 jitter, 0 footLift, and 0 JS errors.\n"
                    "7. Call export_mp4 to deliver the final voiced H.264/AAC MP4.\n\n"
                    "--- EMBEDDED STUDIO STANDARD ---\n" + self._read_standard_md()
                )
                result = {
                    "description": "Space Engine Studio 2D/2.5D Animation Production Prompt",
                    "messages": [{"role": "user", "content": {"type": "text", "text": prompt_text}}],
                }
            else:
                return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32601, "message": f"Method not found: {method}"}}

            return {"jsonrpc": "2.0", "id": req_id, "result": result}
        except Exception as exc:
            return {
                "jsonrpc": "2.0",
                "id": req_id,
                "error": {"code": -32000, "message": str(exc)},
            }


def serve_stdio(server: SpaceEngineMCPServer) -> None:
    stdin = sys.stdin.buffer
    stdout = sys.stdout.buffer

    while True:
        first_line = stdin.readline()
        if not first_line:
            break
        stripped = first_line.strip()
        if not stripped:
            continue

        # Support both Content-Length framed MCP and newline-delimited JSON-RPC
        if stripped.lower().startswith(b"content-length:"):
            content_len = int(stripped.split(b":", 1)[1].strip())
            while True:
                hdr = stdin.readline()
                if not hdr or hdr in (b"\r\n", b"\n"):
                    break
            body = stdin.read(content_len)
            framed = True
        else:
            body = stripped
            framed = False

        try:
            req = json.loads(body.decode("utf-8"))
        except Exception as exc:
            resp = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": f"Parse error: {exc}"}}
        else:
            resp = server.handle_request(req)

        if resp is not None:
            payload = json.dumps(resp, ensure_ascii=False).encode("utf-8")
            if framed:
                stdout.write(f"Content-Length: {len(payload)}\r\n\r\n".encode("ascii") + payload)
            else:
                stdout.write(payload + b"\n")
            stdout.flush()


def serve_http(server: SpaceEngineMCPServer, host: str, port: int) -> None:
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/health":
                body = json.dumps({"status": "ok", "server": "space-engine-studio"}).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            else:
                self.send_response(404)
                self.end_headers()

        def do_POST(self):
            if self.path not in ("/mcp", "/"):
                self.send_response(404)
                self.end_headers()
                return
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length)
            try:
                req = json.loads(raw.decode("utf-8"))
                resp = server.handle_request(req)
            except Exception as exc:
                resp = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": str(exc)}}
            if resp is None:
                self.send_response(202)
                self.end_headers()
                return
            body = json.dumps(resp, ensure_ascii=False).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format, *args):
            pass

    httpd = ThreadingHTTPServer((host, port), Handler)
    print(f"[SpaceEngine MCP] Listening on http://{host}:{port}/mcp", file=sys.stderr, flush=True)
    try:
        httpd.serve_forever()
    finally:
        httpd.server_close()


def main() -> int:
    ap = argparse.ArgumentParser(description="Space Engine Studio MCP Server (stdio / Streamable HTTP)")
    ap.add_argument("--http", default="", help="Optional host:port for local HTTP JSON-RPC transport (e.g. 127.0.0.1:8765)")
    args = ap.parse_args()

    server = SpaceEngineMCPServer(REPO_ROOT)
    try:
        if args.http:
            host, port_str = args.http.rsplit(":", 1)
            serve_http(server, host, int(port_str))
        else:
            serve_stdio(server)
    finally:
        server.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
