#!/usr/bin/env python3
"""
Space Engine Studio — Deterministic Headless Web Animation QA Sampler & High-Speed Multi-Worker 60 FPS MP4 Exporter.
Drives installed Chrome/Edge via Playwright against an ephemeral local HTTP server,
calling window.__ANIM_DEBUG__.seekTo(t) deterministically:
  - qa-capture: auto-linter (0 JS errors, no NaN, audio RMS check, subtitle safe-zone/overlap check,
                all-frame jitter/foot-lift/anchor audit), captures every Nth frame (--step 5) + key frames,
                builds labeled 3x2 PNG contact sheets.
  - export-mp4: parallel multi-worker chunked Chromium + CDP JPEG (q=95) -> mjpeg stdin pipe -> HW H.264
                (h264_amf / h264_nvenc / h264_qsv, fallback libx264 veryfast crf 18) -> ffmpeg concat -c copy
                + 48kHz stereo AAC audio mux, default 60 FPS, automatic GPU Chromium fallback, no duration ceiling.
"""
import argparse
import base64
import concurrent.futures
import functools
import http.server
import json
import math
import os
import shutil
import socketserver
import struct
import subprocess
import sys
import tempfile
import threading
import time
import wave
from io import BytesIO
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont
from playwright.sync_api import sync_playwright

MIN_AUDIO_RMS = 0.002


def default_worker_count() -> int:
    cpus = os.cpu_count() or 4
    return min(6, max(2, cpus // 2))


def collect_models_manifest(project_dir: Path | None, library_dir: Path | None) -> list[dict]:
    items: list[dict] = []
    seen: set[str] = set()
    stores: list[tuple[str, Path | None, str]] = [
        ("project", (project_dir / "assets" / "models") if project_dir else None, "/assets/models"),
        ("library", (library_dir / "models") if library_dir else None, "/library/models"),
    ]
    for scope, folder, url_base in stores:
        if not folder or not folder.exists():
            continue
        for fp in sorted(folder.glob("*.model.json")):
            try:
                doc = json.loads(fp.read_text(encoding="utf-8"))
                mid = str(doc.get("id") or fp.name.replace(".model.json", "")).strip()
                if not mid:
                    continue
                preview_name = doc.get("previewImage") or f"{mid}.png"
                preview_file = folder / preview_name
                entry = {
                    "id": mid,
                    "name": doc.get("name", mid),
                    "category": doc.get("category", "character"),
                    "version": doc.get("version", "1.0.0"),
                    "basePreset": doc.get("basePreset", ""),
                    "tags": doc.get("tags", []),
                    "scope": scope,
                    "overriddenByProject": scope == "library" and mid in seen,
                    "modelUrl": f"{url_base}/{fp.name}",
                    "previewUrl": f"{url_base}/{preview_name}" if preview_file.exists() else "",
                }
                seen.add(mid)
                items.append(entry)
            except Exception:
                continue
    return items


class StudioHttpHandler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, project_dir: Path, sdk_dir: Path, library_dir: Path | None = None, **kwargs):
        self.project_dir = project_dir
        self.sdk_dir = sdk_dir
        self.library_dir = library_dir or (sdk_dir.parent.parent / "library")
        super().__init__(*args, directory=str(project_dir), **kwargs)

    def translate_path(self, path: str) -> str:
        clean = path.split("?", 1)[0].split("#", 1)[0]
        if clean.startswith("/sdk/"):
            rel = clean[len("/sdk/"):].lstrip("/")
            return str((self.sdk_dir / rel).resolve())
        if clean.startswith("/library/"):
            rel = clean[len("/library/"):].lstrip("/")
            return str((self.library_dir / rel).resolve())
        if clean == "/" or clean == "":
            return str((self.project_dir / "web" / "index.html").resolve())
        return super().translate_path(clean)

    def do_GET(self) -> None:
        clean = self.path.split("?", 1)[0]
        if clean == "/favicon.ico":
            self.send_response(204)
            self.end_headers()
            return
        if clean == "/api/models":
            payload = json.dumps({"models": collect_models_manifest(self.project_dir, self.library_dir)},
                                 ensure_ascii=False).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
            return
        super().do_GET()

    def end_headers(self) -> None:
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_message(self, format, *args) -> None:
        pass  # keep stdout clean for structured reports


class ThreadedTCPServer(socketserver.ThreadingMixIn, socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True


def start_local_server(project_dir: Path, sdk_dir: Path) -> tuple[ThreadedTCPServer, str]:
    handler = functools.partial(StudioHttpHandler, project_dir=project_dir, sdk_dir=sdk_dir)
    srv = ThreadedTCPServer(("127.0.0.1", 0), handler)
    port = srv.server_address[1]
    thread = threading.Thread(target=srv.serve_forever, daemon=True)
    thread.start()
    return srv, f"http://127.0.0.1:{port}/web/index.html"


def launch_browser(pw, prefer_gpu: bool = True, skip_gpu_probe: bool = False):
    """Launch headless Chrome/Edge/Chromium with Windows D3D11 ANGLE GPU acceleration and clean fallback."""
    base_args = [
        "--autoplay-policy=no-user-gesture-required",
        "--disable-gpu-sandbox",
        "--font-render-hinting=none",
    ]
    gpu_args = base_args + (
        [
            "--use-gl=angle",
            "--use-angle=d3d11",
            "--enable-gpu-rasterization",
            "--ignore-gpu-blocklist",
        ]
        if sys.platform == "win32"
        else [
            "--enable-gpu-rasterization",
            "--ignore-gpu-blocklist",
        ]
    )
    arg_profiles = [gpu_args, base_args] if prefer_gpu else [base_args]

    for profile_idx, launch_args in enumerate(arg_profiles):
        for channel in ("chrome", "msedge", None):
            browser = None
            try:
                kwargs = {"headless": True, "args": launch_args}
                if channel:
                    kwargs["channel"] = channel
                browser = pw.chromium.launch(**kwargs)
                if prefer_gpu and profile_idx == 0 and not skip_gpu_probe:
                    probe_page = browser.new_page(viewport={"width": 64, "height": 64})
                    ok = probe_page.evaluate(
                        "() => { const c = document.createElement('canvas'); c.width = 16; c.height = 16; const ctx = c.getContext('2d'); if (!ctx) return false; ctx.fillRect(0,0,8,8); return true; }"
                    )
                    probe_page.close()
                    if not ok:
                        browser.close()
                        browser = None
                        continue
                return browser
            except Exception:
                if browser is not None:
                    try:
                        browser.close()
                    except Exception:
                        pass
                continue
    raise RuntimeError("Could not launch headless Chrome, Edge, or Playwright Chromium.")


def probe_h264_encoder(ffmpeg_exe: str, bitrate_kbps: int, fps: int) -> tuple[str, list[str]]:
    """Probe hardware H.264 encoders (AMF -> NVENC -> QSV) with a real 2-frame test, falling back to libx264."""
    br = max(2000, int(bitrate_kbps))
    gop = str(max(15, int(fps)))
    candidates: list[tuple[str, list[str]]] = [
        (
            "h264_amf",
            [
                "-c:v", "h264_amf",
                "-usage", "transcoding",
                "-quality", "speed",
                "-rc", "vbr_peak",
                "-b:v", f"{br}k",
                "-maxrate", f"{int(br * 1.4)}k",
                "-g", gop,
                "-pix_fmt", "yuv420p",
            ],
        ),
        (
            "h264_nvenc",
            [
                "-c:v", "h264_nvenc",
                "-preset", "p4",
                "-rc", "vbr",
                "-cq", "19",
                "-b:v", f"{br}k",
                "-g", gop,
                "-pix_fmt", "yuv420p",
            ],
        ),
        (
            "h264_qsv",
            [
                "-c:v", "h264_qsv",
                "-preset", "veryfast",
                "-b:v", f"{br}k",
                "-g", gop,
                "-pix_fmt", "yuv420p",
            ],
        ),
    ]

    for name, enc_args in candidates:
        cmd = [
            ffmpeg_exe, "-y", "-hide_banner", "-loglevel", "error",
            "-f", "lavfi", "-i", "testsrc2=size=256x256:rate=30:duration=0.1",
            "-frames:v", "2",
            *enc_args,
            "-f", "null", "-",
        ]
        try:
            res = subprocess.run(cmd, capture_output=True, timeout=6)
            if res.returncode == 0:
                return name, enc_args
        except Exception:
            continue

    return (
        "libx264",
        [
            "-c:v", "libx264",
            "-preset", "veryfast",
            "-crf", "18",
            "-g", gop,
            "-pix_fmt", "yuv420p",
        ],
    )


def check_project_audio(project_dir: Path) -> tuple[bool, str]:
    script_path = project_dir / "audio_script.json"
    has_dialogue = False
    if script_path.exists():
        try:
            doc = json.loads(script_path.read_text(encoding="utf-8"))
            has_dialogue = bool(doc.get("lines"))
        except Exception as exc:
            return False, f"Invalid audio_script.json: {exc}"

    master_wav = project_dir / "audio" / "master_mix.wav"
    if not master_wav.exists():
        if has_dialogue:
            return False, "Missing audio/master_mix.wav while dialogue lines exist in audio_script.json"
        return True, "No dialogue lines; master_mix.wav optional"

    try:
        with wave.open(str(master_wav), "rb") as wf:
            n = wf.getnframes()
            ch = wf.getnchannels()
            sr = wf.getframerate()
            sw = wf.getsampwidth()
            raw = wf.readframes(n)
        if n == 0 or sw != 2:
            return False, "audio/master_mix.wav is empty or unsupported format"
        vals = struct.unpack(f"<{n * ch}h", raw)
        rms = math.sqrt(sum((v / 32768.0) ** 2 for v in vals) / (n * ch))
        dur = n / float(sr)
        if has_dialogue and rms < MIN_AUDIO_RMS:
            return False, f"audio/master_mix.wav is effectively silent (rms={rms:.5f} < {MIN_AUDIO_RMS})"
        return True, f"audio/master_mix.wav valid ({dur:.2f}s, {sr}Hz {ch}ch, rms={rms:.4f})"
    except Exception as exc:
        return False, f"Failed reading master_mix.wav: {exc}"


def build_contact_sheets(tiles: list[dict], out_dir: Path, cols: int = 3, rows: int = 2) -> list[str]:
    if not tiles:
        return []
    tile_w, tile_h = 640, 360
    hdr_h = 28
    sheet_w = cols * tile_w
    sheet_h = rows * (tile_h + hdr_h)
    per_sheet = cols * rows
    sheets: list[str] = []

    try:
        font = ImageFont.truetype("C:/Windows/Fonts/consola.ttf", 14)
    except Exception:
        font = ImageFont.load_default()

    for sheet_idx in range(0, len(tiles), per_sheet):
        chunk = tiles[sheet_idx:sheet_idx + per_sheet]
        canvas = Image.new("RGB", (sheet_w, sheet_h), (5, 5, 5))
        draw = ImageDraw.Draw(canvas)

        for local_i, tile in enumerate(chunk):
            r = local_i // cols
            c = local_i % cols
            ox = c * tile_w
            oy = r * (tile_h + hdr_h)

            draw.rectangle([ox, oy, ox + tile_w - 1, oy + hdr_h - 1], fill=(12, 12, 14), outline=(36, 36, 40))
            label = f"F{tile['frame']:04d} | {tile['t']:05.2f}s | {tile['actorsSummary']}"
            if tile.get("isKey"):
                label = "[KEY] " + label
            draw.text((ox + 8, oy + 6), label[:86], fill=(236, 236, 236), font=font)

            with Image.open(tile["path"]) as im:
                thumb = im.convert("RGB").resize((tile_w, tile_h), Image.Resampling.LANCZOS)
                canvas.paste(thumb, (ox, oy + hdr_h))
            draw.rectangle([ox, oy + hdr_h, ox + tile_w - 1, oy + hdr_h + tile_h - 1], outline=(30, 30, 34))

        out_path = out_dir / f"contact_sheet_{len(sheets) + 1:02d}.png"
        canvas.save(out_path, "PNG", optimize=True)
        sheets.append(str(out_path))

    return sheets


def run_qa_capture(args) -> int:
    project_dir = Path(args.project).resolve()
    sdk_dir = Path(args.sdk_dir).resolve()
    qa_dir = project_dir / "_qa_tmp"
    if qa_dir.exists():
        shutil.rmtree(qa_dir, ignore_errors=True)
    qa_dir.mkdir(parents=True, exist_ok=True)

    audio_ok, audio_msg = check_project_audio(project_dir)
    srv, url = start_local_server(project_dir, sdk_dir)
    console_errors: list[str] = []
    nan_detected = False
    subtitle_overlaps = 0
    captured_tiles: list[dict] = []

    try:
        with sync_playwright() as pw:
            browser = launch_browser(pw, prefer_gpu=True)
            page = browser.new_page(viewport={"width": 1920, "height": 1080}, device_scale_factor=1)
            page.on("console", lambda msg: console_errors.append(msg.text) if msg.type == "error" else None)
            page.on("pageerror", lambda err: console_errors.append(str(err)))

            page.goto(url, wait_until="networkidle")
            page.wait_for_function("() => window.__ANIM_DEBUG__ !== undefined && window.__ANIM_DEBUG__.ready !== false", timeout=20000)
            page.evaluate("() => window.__ANIM_DEBUG__.setAudioMuted(true)")
            page.wait_for_timeout(120)

            duration = float(page.evaluate("() => window.__ANIM_DEBUG__.getDuration()"))
            fps = int(page.evaluate("() => window.__ANIM_DEBUG__.getFps()"))
            key_times = page.evaluate("() => window.__ANIM_DEBUG__.getKeyEvents()") or []

            total_frames = max(1, int(math.ceil(duration * fps)))

            # Full consecutive-frame smoothness, jitter & ground-anchor audit across ALL frames
            jitter_audit = page.evaluate("""({totalFrames, fps, duration}) => {
                const prev = {};
                const prevDelta = {};
                let jitterEvents = 0;
                let footLifts = 0;
                let anchorDrifts = 0;
                let maxHeadJitterPx = 0;
                let maxRootJitterPx = 0;
                let anatomyErrors = 0;
                let maxShoulderDriftPx = 0;
                let maxHandDriftPx = 0;
                let elbowViolations = 0;
                let kneeViolations = 0;
                let chestPatchClips = 0;
                const samples = [];
                const anatomySamples = [];
                const shotTypesSet = new Set();
                let shotChanges = 0;
                let lastShotType = null;
                let prevCam = null;

                for (let f = 0; f < totalFrames; f++) {
                    const t = Math.min(duration, f / fps);
                    const st = window.__ANIM_DEBUG__.seekTo(t);
                    let isSceneCut = false;
                    if (st.camera) {
                        if (st.camera.shotType) {
                            shotTypesSet.add(st.camera.shotType);
                            if (lastShotType !== null && st.camera.shotType !== lastShotType) shotChanges++;
                            lastShotType = st.camera.shotType;
                        }
                        if (prevCam) {
                            const camJump = Math.hypot((st.camera.x || 0) - (prevCam.x || 0), (st.camera.y || 0) - (prevCam.y || 0));
                            const zoomJump = Math.abs((st.camera.zoom || 1) - (prevCam.zoom || 1));
                            if (camJump > 60 || zoomJump > 0.14) isSceneCut = true;
                        }
                        prevCam = st.camera;
                    }
                    for (const a of (st.actors || [])) {
                        const id = a.id;
                        if (a.anatomy) {
                            const an = a.anatomy;
                            if (typeof an.shoulderAttachDriftPx === 'number' && an.shoulderAttachDriftPx > maxShoulderDriftPx) {
                                maxShoulderDriftPx = an.shoulderAttachDriftPx;
                            }
                            if (typeof an.handDetachDriftPx === 'number' && an.handDetachDriftPx > maxHandDriftPx) {
                                maxHandDriftPx = an.handDetachDriftPx;
                            }
                            if (an.elbowBendValid === false) elbowViolations++;
                            if (an.kneeBendValid === false) kneeViolations++;
                            if (an.armCoversChestPatch === true) chestPatchClips++;
                            if (Array.isArray(an.errors) && an.errors.length > 0) {
                                anatomyErrors++;
                                if (anatomySamples.length < 8) {
                                    anatomySamples.push({
                                        frame: f,
                                        t: +t.toFixed(2),
                                        actor: id,
                                        action: a.action,
                                        errors: an.errors.slice()
                                    });
                                }
                            }
                        }
                        if (a.isGrounded && Array.isArray(a.feetY) && a.root) {
                            const lift = Math.max(Math.abs(a.feetY[0] - a.root.y), Math.abs(a.feetY[1] - a.root.y));
                            if (lift > 1.5) {
                                footLifts++;
                            }
                        }
                        const p = prev[id];
                        if (p && p.action === a.action && !isSceneCut) {
                            if (a.action === 'pushups' && a.handAnchor && p.handAnchor) {
                                const hd = Math.hypot(a.handAnchor.x - p.handAnchor.x, a.handAnchor.y - p.handAnchor.y);
                                if (hd > 1.2) anchorDrifts++;
                            }
                            if (a.root && p.root && a.head && p.head) {
                                const drx = a.root.x - p.root.x;
                                const dry = a.root.y - p.root.y;
                                const dhx = a.head.x - p.head.x;
                                const dhy = a.head.y - p.head.y;
                                const pd = prevDelta[id];
                                if (pd) {
                                    const rootOscX = (pd.drx * drx < 0) ? Math.min(Math.abs(pd.drx), Math.abs(drx)) : 0;
                                    const rootOscY = (pd.dry * dry < 0) ? Math.min(Math.abs(pd.dry), Math.abs(dry)) : 0;
                                    const headOscX = (pd.dhx * dhx < 0) ? Math.min(Math.abs(pd.dhx), Math.abs(dhx)) : 0;
                                    const headOscY = (pd.dhy * dhy < 0) ? Math.min(Math.abs(pd.dhy), Math.abs(dhy)) : 0;
                                    const rootJit = Math.hypot(rootOscX, rootOscY);
                                    const headJit = Math.hypot(headOscX, headOscY);
                                    if (rootJit > maxRootJitterPx) maxRootJitterPx = rootJit;
                                    if (headJit > maxHeadJitterPx) maxHeadJitterPx = headJit;
                                    if (rootJit > 2.5 || headJit > 2.5) {
                                        jitterEvents++;
                                        if (samples.length < 5) {
                                            samples.push({frame: f, actor: id, rootJit: +rootJit.toFixed(2), headJit: +headJit.toFixed(2)});
                                        }
                                    }
                                }
                                prevDelta[id] = {drx, dry, dhx, dhy};
                            }
                        } else {
                            prevDelta[id] = null;
                        }
                        prev[id] = a;
                    }
                }
                return {
                    jitterEvents,
                    footLifts,
                    anchorDrifts,
                    maxRootJitterPx: +maxRootJitterPx.toFixed(2),
                    maxHeadJitterPx: +maxHeadJitterPx.toFixed(2),
                    anatomyErrors,
                    maxShoulderDriftPx: +maxShoulderDriftPx.toFixed(2),
                    maxHandDriftPx: +maxHandDriftPx.toFixed(2),
                    elbowViolations,
                    kneeViolations,
                    chestPatchClips,
                    shotTypes: Array.from(shotTypesSet),
                    shotChanges,
                    samples,
                    anatomySamples
                };
            }""", {"totalFrames": total_frames, "fps": fps, "duration": duration})

            step = max(1, int(args.step))
            sampled_frames = set(range(0, total_frames, step))
            sampled_frames.add(total_frames - 1)
            key_frame_set = set()
            for kt in key_times:
                kf = max(0, min(total_frames - 1, int(round(float(kt) * fps))))
                sampled_frames.add(kf)
                key_frame_set.add(kf)

            # Verify zero foreign DOM UI overlays inside the 1920x1080 canvas frame
            dom_controls = page.evaluate("""() => {
                const els = Array.from(document.querySelectorAll('button, input, select, audio[controls], video[controls]'));
                return els.filter(el => {
                    const r = el.getBoundingClientRect();
                    return r.width > 0 && r.height > 0;
                }).length;
            }""")
            if dom_controls > 0:
                subtitle_overlaps += int(dom_controls)

            cdp = page.context.new_cdp_session(page)
            for f_idx in sorted(sampled_frames):
                t = min(duration, f_idx / float(fps))
                st = page.evaluate("(t) => window.__ANIM_DEBUG__.seekTo(t)", t)
                if st.get("hasNaN"):
                    nan_detected = True
                for je in st.get("jsErrors", []):
                    if je not in console_errors:
                        console_errors.append(je)

                sub_box = st.get("subtitleBounds")
                if sub_box:
                    if (sub_box["x"] < 0 or sub_box["y"] < 0 or
                        sub_box["x"] + sub_box["width"] > 1920.5 or
                        sub_box["y"] + sub_box["height"] > 1080.5):
                        subtitle_overlaps += 1

                frame_path = qa_dir / f"frame_{f_idx:05d}.png"
                cap = cdp.send("Page.captureScreenshot", {"format": "png"})
                frame_path.write_bytes(base64.b64decode(cap["data"]))

                actors_str = " ".join(
                    f"{a['id']}:{a.get('action', 'idle')}/{a['emotion']}({a['phoneme']})"
                    for a in st.get("actors", [])
                ) or "scene"
                captured_tiles.append({
                    "frame": f_idx,
                    "t": t,
                    "path": str(frame_path),
                    "isKey": f_idx in key_frame_set,
                    "actorsSummary": actors_str,
                })

            browser.close()
    finally:
        srv.shutdown()

    sheet_paths: list[str] = []
    if args.contact_sheet:
        sheet_paths = build_contact_sheets(captured_tiles, qa_dir)

    jitter_events = int(jitter_audit.get("jitterEvents", 0))
    foot_lifts = int(jitter_audit.get("footLifts", 0))
    anchor_drifts = int(jitter_audit.get("anchorDrifts", 0))
    max_root_jit = float(jitter_audit.get("maxRootJitterPx", 0.0))
    max_head_jit = float(jitter_audit.get("maxHeadJitterPx", 0.0))
    anatomy_errors = int(jitter_audit.get("anatomyErrors", 0))
    max_sh_drift = float(jitter_audit.get("maxShoulderDriftPx", 0.0))
    max_hand_drift = float(jitter_audit.get("maxHandDriftPx", 0.0))
    elbow_violations = int(jitter_audit.get("elbowViolations", 0))
    knee_violations = int(jitter_audit.get("kneeViolations", 0))
    patch_clips = int(jitter_audit.get("chestPatchClips", 0))
    anatomy_samples = jitter_audit.get("anatomySamples", [])
    shot_types = jitter_audit.get("shotTypes", [])
    shot_changes = int(jitter_audit.get("shotChanges", 0))

    passed = (
        len(console_errors) == 0
        and not nan_detected
        and audio_ok
        and subtitle_overlaps == 0
        and jitter_events == 0
        and foot_lifts == 0
        and anchor_drifts == 0
        and anatomy_errors == 0
    )
    summary = (
        f"frames={len(captured_tiles)} sheets={len(sheet_paths)} "
        f"jsErr={len(console_errors)} nan={nan_detected} "
        f"subOverlap={subtitle_overlaps} jitter={jitter_events} "
        f"(maxRoot={max_root_jit:.2f}px, maxHead={max_head_jit:.2f}px) "
        f"footLift={foot_lifts} anchorDrift={anchor_drifts} "
        f"anatomyErr={anatomy_errors} (shDrift={max_sh_drift:.2f}px, handDrift={max_hand_drift:.2f}px, "
        f"elbowBad={elbow_violations}, kneeBad={knee_violations}, patchClip={patch_clips}) "
        f"shots={','.join(shot_types) or 'wide'}(cuts={shot_changes}) "
        f"audio={audio_msg}"
    )
    if console_errors:
        summary += " | console=" + "; ".join(console_errors[:3])
    if anatomy_samples:
        summary += " | anatomy=" + "; ".join(
            f"F{s['frame']} {s['actor']}({s['action']}):{','.join(s['errors'])}" for s in anatomy_samples[:3]
        )

    report = {
        "passed": passed,
        "capturedFrames": len(captured_tiles),
        "contactSheetCount": len(sheet_paths),
        "contactSheets": sheet_paths,
        "frames": [t["path"] for t in captured_tiles],
        "jsErrorCount": len(console_errors),
        "jsErrors": console_errors,
        "nanDetected": nan_detected,
        "audioValid": audio_ok,
        "audioMessage": audio_msg,
        "subtitleOverlapCount": subtitle_overlaps,
        "jitterEventsCount": jitter_events,
        "maxRootJitterPx": max_root_jit,
        "maxHeadJitterPx": max_head_jit,
        "footLiftCount": foot_lifts,
        "anchorDriftCount": anchor_drifts,
        "anatomyErrorsCount": anatomy_errors,
        "maxShoulderDriftPx": max_sh_drift,
        "maxHandDriftPx": max_hand_drift,
        "elbowViolationsCount": elbow_violations,
        "kneeViolationsCount": knee_violations,
        "chestPatchClipCount": patch_clips,
        "shotTypes": shot_types,
        "shotChanges": shot_changes,
        "anatomySamples": anatomy_samples,
        "jitterSamples": jitter_audit.get("samples", []),
        "outputDir": "" if args.cleanup else str(qa_dir),
        "summary": summary,
    }

    if args.report_json:
        Path(args.report_json).write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")

    if args.cleanup:
        shutil.rmtree(qa_dir, ignore_errors=True)

    print(summary)
    return 0 if passed else 2


def _render_export_chunk(job: dict) -> dict:
    """Top-level worker process function: renders [start_frame .. end_frame) via CDP JPEG q=95 -> FFmpeg mjpeg pipe."""
    worker_idx = int(job["worker_idx"])
    start_frame = int(job["start_frame"])
    end_frame = int(job["end_frame"])
    duration = float(job["duration"])
    fps = int(job["fps"])
    width = int(job["width"])
    height = int(job["height"])
    url = str(job["url"])
    ffmpeg_exe = str(job["ffmpeg"])
    encoder_args = list(job["encoder_args"])
    chunk_mp4 = Path(job["chunk_mp4"])
    preview_frame_idx = int(job["preview_frame_idx"])
    preview_out = Path(job["preview_out"]) if job.get("preview_out") else None
    jpeg_quality = int(job.get("jpeg_quality", 95))
    legacy_png = bool(job.get("legacy_png", False))
    prefer_gpu = bool(job.get("prefer_gpu", True))

    t0 = time.perf_counter()
    page_errors: list[str] = []
    frame_count = max(0, end_frame - start_frame)
    if frame_count == 0:
        return {"worker_idx": worker_idx, "frames": 0, "elapsed": 0.0, "errors": [], "chunk_mp4": str(chunk_mp4)}

    ff_cmd = [
        ffmpeg_exe, "-y", "-hide_banner", "-loglevel", "error",
        "-f", "image2pipe",
        "-vcodec", "png" if legacy_png else "mjpeg",
        "-framerate", str(fps),
        "-i", "-",
        *encoder_args,
        "-r", str(fps),
        "-video_track_timescale", "60000",
        "-an",
        str(chunk_mp4),
    ]

    with sync_playwright() as pw:
        browser = launch_browser(pw, prefer_gpu=prefer_gpu, skip_gpu_probe=True)
        try:
            page = browser.new_page(viewport={"width": width, "height": height}, device_scale_factor=1)
            page.on("pageerror", lambda err: page_errors.append(str(err)))

            # domcontentloaded + ready flag avoids 15s networkidle stalls on <audio preload="auto">!
            page.goto(url, wait_until="domcontentloaded")
            page.wait_for_function(
                "() => window.__ANIM_DEBUG__ !== undefined && window.__ANIM_DEBUG__.ready === true",
                timeout=25000,
            )
            page.evaluate("() => window.__ANIM_DEBUG__.setAudioMuted(true)")

            cdp = None if legacy_png else page.context.new_cdp_session(page)
            proc = subprocess.Popen(ff_cmd, stdin=subprocess.PIPE, stderr=subprocess.PIPE)
            assert proc.stdin is not None

            try:
                for f_idx in range(start_frame, end_frame):
                    t = min(duration, f_idx / float(fps))
                    if legacy_png:
                        page.evaluate("(t) => { window.__ANIM_DEBUG__.seekTo(t); }", t)
                        frame_bytes = page.screenshot(type="png")
                    else:
                        # Single-socket CDP seek (returns 0, skipping full getState JSON IPC!) + fast JPEG capture
                        cdp.send("Runtime.evaluate", {"expression": f"window.__ANIM_DEBUG__.seekTo({t:.6f});0"})
                        cap = cdp.send(
                            "Page.captureScreenshot",
                            {"format": "jpeg", "quality": jpeg_quality, "optimizeForSpeed": True},
                        )
                        frame_bytes = base64.b64decode(cap["data"])

                    if preview_out is not None and f_idx == preview_frame_idx:
                        try:
                            with Image.open(BytesIO(frame_bytes)) as im:
                                im.convert("RGB").resize((480, 270), Image.Resampling.LANCZOS).save(preview_out, "PNG")
                        except Exception:
                            pass

                    proc.stdin.write(frame_bytes)
            finally:
                try:
                    proc.stdin.close()
                except Exception:
                    pass

            stderr_out = proc.stderr.read().decode("utf-8", errors="replace") if proc.stderr else ""
            ret = proc.wait()
            if ret != 0 or not chunk_mp4.exists() or chunk_mp4.stat().st_size == 0:
                raise RuntimeError(f"Worker {worker_idx} FFmpeg failed (exit {ret}): {stderr_out.strip()}")
        finally:
            browser.close()

    elapsed = time.perf_counter() - t0
    return {
        "worker_idx": worker_idx,
        "frames": frame_count,
        "elapsed": elapsed,
        "errors": page_errors,
        "chunk_mp4": str(chunk_mp4),
    }


def run_export_mp4(args) -> int:
    t_total_start = time.perf_counter()
    project_dir = Path(args.project).resolve()
    sdk_dir = Path(args.sdk_dir).resolve()
    out_mp4 = Path(args.output).resolve()
    out_mp4.parent.mkdir(parents=True, exist_ok=True)

    audio_ok, audio_msg = check_project_audio(project_dir)
    if not audio_ok:
        print(f"[ERROR] {audio_msg}", file=sys.stderr)
        return 3

    master_wav = project_dir / "audio" / "master_mix.wav"
    has_audio = master_wav.exists()

    width = (int(args.width) // 2) * 2
    height = (int(args.height) // 2) * 2
    fps = max(15, min(120, int(args.fps)))
    bitrate_kbps = max(1000, int(args.bitrate))
    req_workers = int(getattr(args, "workers", 0) or 0)
    workers = default_worker_count() if req_workers <= 0 else max(1, min(16, req_workers))
    legacy_png = bool(getattr(args, "legacy_png", False))

    if legacy_png:
        enc_name = "libx264"
        enc_args = ["-c:v", "libx264", "-preset", "medium", "-b:v", f"{bitrate_kbps}k", "-pix_fmt", "yuv420p"]
    else:
        enc_name, enc_args = probe_h264_encoder(args.ffmpeg, bitrate_kbps, fps)

    srv, url = start_local_server(project_dir, sdk_dir)
    tmp_dir = Path(tempfile.mkdtemp(prefix="se_export_chunks_", dir=str(out_mp4.parent)))
    try:
        # Fast duration lookup from audio metadata first (avoids launching an extra 7th browser!)
        duration = 0.0
        for meta_rel in ("audio/subtitles.json", "audio/lipsync.json", "audio_script.json"):
            mp = project_dir / meta_rel
            if mp.exists():
                try:
                    md = json.loads(mp.read_text(encoding="utf-8"))
                    d_val = float(md.get("durationSec") or md.get("duration") or 0.0)
                    if d_val > 0.05:
                        duration = d_val
                        break
                except Exception:
                    pass

        if duration <= 0.05:
            with sync_playwright() as pw:
                browser = launch_browser(pw, prefer_gpu=not legacy_png)
                try:
                    page = browser.new_page(viewport={"width": width, "height": height}, device_scale_factor=1)
                    page.goto(url, wait_until="domcontentloaded")
                    page.wait_for_function(
                        "() => window.__ANIM_DEBUG__ !== undefined && window.__ANIM_DEBUG__.ready === true",
                        timeout=20000,
                    )
                    duration = float(page.evaluate("() => window.__ANIM_DEBUG__.getDuration()"))
                finally:
                    browser.close()

        total_frames = max(1, int(math.ceil(duration * fps)))
        eff_workers = min(workers, max(1, total_frames // max(fps, 15)))
        preview_frame_idx = min(total_frames - 1, max(1, int(total_frames * 0.45)))

        print(
            f"[EXPORT] Starting {total_frames} frames @ {fps} FPS ({width}x{height}), "
            f"workers={eff_workers}, encoder={enc_name}, capture={'PNG' if legacy_png else 'CDP-JPEG-95'}",
            flush=True,
        )

        # Partition [0 .. total_frames) evenly across workers
        jobs: list[dict] = []
        base_chunk = total_frames // eff_workers
        rem = total_frames % eff_workers
        cursor = 0
        for w_idx in range(eff_workers):
            cnt = base_chunk + (1 if w_idx < rem else 0)
            s_f = cursor
            e_f = cursor + cnt
            cursor = e_f
            chunk_mp4 = tmp_dir / f"chunk_{w_idx:02d}.mp4"
            jobs.append({
                "worker_idx": w_idx,
                "start_frame": s_f,
                "end_frame": e_f,
                "duration": duration,
                "fps": fps,
                "width": width,
                "height": height,
                "url": url,
                "ffmpeg": args.ffmpeg,
                "encoder_args": enc_args,
                "chunk_mp4": str(chunk_mp4),
                "preview_frame_idx": preview_frame_idx,
                "preview_out": str(project_dir / "preview.png") if (s_f <= preview_frame_idx < e_f) else "",
                "jpeg_quality": 95,
                "legacy_png": legacy_png,
                "prefer_gpu": not legacy_png,
            })

        all_errors: list[str] = []
        completed_frames = 0
        if eff_workers == 1:
            res = _render_export_chunk(jobs[0])
            all_errors.extend(res["errors"])
            completed_frames += res["frames"]
            print(f"[EXPORT] 100% ({completed_frames}/{total_frames} frames)", flush=True)
        else:
            with concurrent.futures.ProcessPoolExecutor(max_workers=eff_workers) as pool:
                fut_map = {pool.submit(_render_export_chunk, j): j["worker_idx"] for j in jobs}
                for fut in concurrent.futures.as_completed(fut_map):
                    res = fut.result()
                    all_errors.extend(res["errors"])
                    completed_frames += res["frames"]
                    pct = int(completed_frames * 100 / total_frames)
                    print(
                        f"[EXPORT] {pct}% ({completed_frames}/{total_frames} frames | "
                        f"worker #{res['worker_idx']} done in {res['elapsed']:.2f}s)",
                        flush=True,
                    )

        if all_errors:
            print(f"[ERROR] JS runtime errors during export: {'; '.join(all_errors[:3])}", file=sys.stderr)
            return 4

        # Fast lossless stream-copy concat + 48kHz stereo AAC audio mux
        concat_list = tmp_dir / "concat_list.txt"
        lines = []
        for j in jobs:
            escaped = str(Path(j["chunk_mp4"]).resolve()).replace("\\", "/").replace("'", "'\\''")
            lines.append(f"file '{escaped}'")
        concat_list.write_text("\n".join(lines) + "\n", encoding="utf-8")

        mux_cmd = [
            args.ffmpeg, "-y", "-hide_banner", "-loglevel", "error",
            "-f", "concat", "-safe", "0", "-i", str(concat_list),
        ]
        if has_audio:
            mux_cmd += ["-i", str(master_wav)]
        mux_cmd += ["-c:v", "copy", "-movflags", "+faststart"]
        if has_audio:
            mux_cmd += ["-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-ac", "2", "-shortest"]
        mux_cmd.append(str(out_mp4))

        mux_res = subprocess.run(mux_cmd, capture_output=True, text=True)
        if mux_res.returncode != 0 or not out_mp4.exists() or out_mp4.stat().st_size == 0:
            print(f"[ERROR] FFmpeg concat/mux failed (exit {mux_res.returncode}): {mux_res.stderr.strip()}", file=sys.stderr)
            return 5

        total_elapsed = max(0.001, time.perf_counter() - t_total_start)
        eff_fps = total_frames / total_elapsed
        print(
            f"[OK] MP4 exported: {out_mp4} ({out_mp4.stat().st_size} bytes, {total_frames} frames @ {fps}fps, "
            f"{total_elapsed:.2f}s, {eff_fps:.1f} frames/sec, workers={eff_workers}, encoder={enc_name})"
        )
        return 0
    finally:
        srv.shutdown()
        shutil.rmtree(tmp_dir, ignore_errors=True)


def run_render_model_preview(args) -> int:
    model_path = Path(args.model_json).resolve()
    sdk_dir = Path(args.sdk_dir).resolve()
    out_png = Path(args.output).resolve()
    out_png.parent.mkdir(parents=True, exist_ok=True)

    model_doc = json.loads(model_path.read_text(encoding="utf-8"))
    sdk_js = (sdk_dir / "space_anim.js").read_text(encoding="utf-8")
    size = max(128, min(1024, int(args.size)))

    html = f"""<!DOCTYPE html>
<html><head><meta charset="utf-8" /><style>
*{{margin:0;padding:0;box-sizing:border-box;}}
html,body{{width:{size}px;height:{size}px;overflow:hidden;background:#0B0C10;}}
canvas{{width:{size}px;height:{size}px;display:block;}}
</style></head><body>
<canvas id="pv" width="{size}" height="{size}"></canvas>
<script>{sdk_js}</script>
<script>
(function() {{
  const c = document.getElementById('pv');
  const ctx = c.getContext('2d');
  const W = {size}, H = {size};
  const model = {json.dumps(model_doc, ensure_ascii=False)};

  const bg = ctx.createRadialGradient(W*0.5, H*0.42, 20, W*0.5, H*0.5, W*0.72);
  bg.addColorStop(0, '#181B22');
  bg.addColorStop(1, '#08090C');
  ctx.fillStyle = bg;
  ctx.fillRect(0, 0, W, H);
  ctx.fillStyle = '#101218';
  ctx.fillRect(0, H * 0.80, W, H * 0.20);
  ctx.strokeStyle = '#252932';
  ctx.lineWidth = 1.5;
  ctx.beginPath(); ctx.moveTo(0, H * 0.80); ctx.lineTo(W, H * 0.80); ctx.stroke();

  const cat = model.category || 'character';
  if (cat === 'character') {{
    const base = SpaceAnim.CHARACTER_PRESETS[model.basePreset] || SpaceAnim.CHARACTER_PRESETS.commander;
    const cfg = Object.assign({{}}, base, model.config || {{}}, {{
      id: model.id || 'preview',
      name: model.name || 'Preview',
      x: W * 0.5,
      y: H * 0.84,
      scale: (H / 512) * 1.32,
      facing: 1,
      proportions: Object.assign({{}}, base.proportions || {{}}, (model.config && model.config.proportions) || {{}}),
      customLayers: Array.isArray(model.customLayers) ? model.customLayers : []
    }});
    const rig = new SpaceAnim.CharacterRig(cfg);
    rig.setEmotion('calm', 0.5).playAction('idle', {{}}).lookAt(0.35, 0.0);
    rig.update(0.8);
    rig.render(ctx, null, {{ coldWeather: false }});
  }} else if (cat === 'prop') {{
    const propType = model.basePreset || (model.config && model.config.type) || 'crate_stack';
    const sc = (model.config && model.config.previewScale) || 1.15;
    SpaceAnim.drawStageProp(ctx, propType, W * 0.5, H * 0.80, sc * (W / 512), 1.2);
  }} else if (cat === 'map') {{
    const stage = new SpaceAnim.StageMap(model.basePreset || 'winter_base', Object.assign({{ seed: 2026 }}, model.config || {{}}));
    ctx.save();
    ctx.scale(W / 1920, H / 1080);
    stage.render(ctx, 1.5, null, 1920, 1080);
    stage.renderForeground(ctx, 1.5, null, 1920, 1080);
    ctx.restore();
  }}
  window.__PREVIEW_DONE__ = true;
}})();
</script></body></html>"""

    with sync_playwright() as pw:
        browser = launch_browser(pw, prefer_gpu=True)
        page = browser.new_page(viewport={"width": size, "height": size}, device_scale_factor=1)
        page.set_content(html, wait_until="load")
        page.wait_for_function("() => window.__PREVIEW_DONE__ === true", timeout=10000)
        page.screenshot(path=str(out_png), type="png")
        browser.close()

    print(f"[OK] Model preview rendered: {out_png}")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Space Engine Studio Web Animation QA & Fast 60 FPS Export Tool")
    sub = ap.add_subparsers(dest="cmd", required=True)

    qa = sub.add_parser("qa-capture")
    qa.add_argument("--project", required=True)
    qa.add_argument("--sdk-dir", required=True)
    qa.add_argument("--step", type=int, default=5)
    qa.add_argument("--contact-sheet", action="store_true")
    qa.add_argument("--cleanup", action="store_true")
    qa.add_argument("--report-json", default="")

    exp = sub.add_parser("export-mp4")
    exp.add_argument("--project", required=True)
    exp.add_argument("--sdk-dir", required=True)
    exp.add_argument("--output", required=True)
    exp.add_argument("--ffmpeg", required=True)
    exp.add_argument("--width", type=int, default=1920)
    exp.add_argument("--height", type=int, default=1080)
    exp.add_argument("--fps", type=int, default=60)
    exp.add_argument("--bitrate", type=int, default=12000)
    exp.add_argument("--workers", type=int, default=0, help="Parallel chunk workers (0 = auto min(6, max(2, cpu//2)))")
    exp.add_argument("--legacy-png", action="store_true", help="Single-format legacy PNG capture (for A/B speed benchmarking)")

    prv = sub.add_parser("render-model-preview")
    prv.add_argument("--model-json", required=True)
    prv.add_argument("--sdk-dir", required=True)
    prv.add_argument("--output", required=True)
    prv.add_argument("--size", type=int, default=512)

    args = ap.parse_args()
    if args.cmd == "qa-capture":
        return run_qa_capture(args)
    if args.cmd == "export-mp4":
        return run_export_mp4(args)
    if args.cmd == "render-model-preview":
        return run_render_model_preview(args)
    return 1


if __name__ == "__main__":
    sys.exit(main())
