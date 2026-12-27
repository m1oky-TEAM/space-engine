"""
Direct ctypes C ABI bridge to space_engine_core.dll (Engine/API/SpaceEngineCAPI.h).
"""
import ctypes
import os
import sys
from pathlib import Path

SE_OK = 0
SE_TEMPLATE_WEB_ANIM = 5
SE_PLATFORM_VIDEO = 2


class SEProjectCreateParams(ctypes.Structure):
    _fields_ = [
        ("name", ctypes.c_char_p),
        ("directoryPath", ctypes.c_char_p),
        ("templateType", ctypes.c_int32),
        ("platform", ctypes.c_int32),
        ("targetWidth", ctypes.c_int32),
        ("targetHeight", ctypes.c_int32),
        ("targetFps", ctypes.c_int32),
    ]


class SEProjectInfo(ctypes.Structure):
    _fields_ = [
        ("name", ctypes.c_char * 128),
        ("rootPath", ctypes.c_char * 512),
        ("projectFilePath", ctypes.c_char * 512),
        ("sceneFilePath", ctypes.c_char * 512),
        ("previewImagePath", ctypes.c_char * 512),
        ("webEntryFilePath", ctypes.c_char * 512),
        ("aspectLabel", ctypes.c_char * 32),
        ("lastOpenedUtc", ctypes.c_char * 64),
        ("templateType", ctypes.c_int32),
        ("platform", ctypes.c_int32),
        ("targetWidth", ctypes.c_int32),
        ("targetHeight", ctypes.c_int32),
        ("targetFps", ctypes.c_int32),
        ("mobilePortrait", ctypes.c_int32),
        ("showSafeZones", ctypes.c_int32),
        ("showGrid", ctypes.c_int32),
        ("videoUseOrtho", ctypes.c_int32),
        ("videoBitrateKbps", ctypes.c_int32),
        ("videoDurationSec", ctypes.c_int32),
        ("simGravity", ctypes.c_float),
        ("simTimeScale", ctypes.c_float),
        ("showcaseTurntable", ctypes.c_int32),
    ]


class SEAudioMixReport(ctypes.Structure):
    _fields_ = [
        ("totalDurationSec", ctypes.c_double),
        ("masterRms", ctypes.c_float),
        ("masterPeak", ctypes.c_float),
        ("voiceLineCount", ctypes.c_int32),
        ("lipSyncFrameCount", ctypes.c_int32),
    ]


class SEWebQAReport(ctypes.Structure):
    _fields_ = [
        ("passed", ctypes.c_int32),
        ("capturedFrames", ctypes.c_int32),
        ("contactSheetCount", ctypes.c_int32),
        ("jsErrorCount", ctypes.c_int32),
        ("nanDetected", ctypes.c_int32),
        ("audioValid", ctypes.c_int32),
        ("subtitleOverlapCount", ctypes.c_int32),
        ("outputDir", ctypes.c_char * 512),
        ("summary", ctypes.c_char * 1024),
    ]


class SEFFmpegStatusInfo(ctypes.Structure):
    _fields_ = [
        ("available", ctypes.c_int32),
        ("resolvedPath", ctypes.c_char * 512),
        ("versionLine", ctypes.c_char * 256),
        ("errorMessage", ctypes.c_char * 256),
    ]


def _decode_cstr(raw: bytes) -> str:
    return raw.split(b"\x00", 1)[0].decode("utf-8", errors="replace")


def locate_core_dll(repo_root: Path) -> Path:
    env_override = os.environ.get("SPACE_ENGINE_CORE_DLL", "").strip()
    if env_override and Path(env_override).exists():
        return Path(env_override)
    lib_name = "space_engine_core.dll" if sys.platform == "win32" else "libspace_engine_core.so"
    candidates = [
        repo_root / "build-qt" / lib_name,
        repo_root / "build" / lib_name,
        repo_root / lib_name,
    ]
    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(f"Could not find {lib_name} in {[str(c) for c in candidates]}")


class SpaceEngineCoreBridge:
    def __init__(self, repo_root: Path, config_dir_override: str | None = None):
        self.repo_root = repo_root.resolve()
        self.dll_path = locate_core_dll(self.repo_root)
        if sys.platform == "win32" and hasattr(os, "add_dll_directory"):
            os.add_dll_directory(str(self.dll_path.parent))
        self.lib = ctypes.CDLL(str(self.dll_path))
        self._bind_signatures()
        cfg = config_dir_override.encode("utf-8") if config_dir_override else None
        self.handle = self.lib.se_engine_create(cfg)
        if not self.handle:
            raise RuntimeError("se_engine_create returned null handle")

    def _bind_signatures(self) -> None:
        L = self.lib
        L.se_engine_create.argtypes = [ctypes.c_char_p]
        L.se_engine_create.restype = ctypes.c_void_p

        L.se_engine_destroy.argtypes = [ctypes.c_void_p]
        L.se_engine_destroy.restype = None

        L.se_get_last_error.argtypes = [ctypes.c_void_p]
        L.se_get_last_error.restype = ctypes.c_char_p

        L.se_project_create.argtypes = [ctypes.c_void_p, ctypes.POINTER(SEProjectCreateParams), ctypes.POINTER(SEProjectInfo)]
        L.se_project_create.restype = ctypes.c_int32

        L.se_project_open.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(SEProjectInfo)]
        L.se_project_open.restype = ctypes.c_int32

        L.se_project_is_open.argtypes = [ctypes.c_void_p]
        L.se_project_is_open.restype = ctypes.c_int32

        L.se_project_get_info.argtypes = [ctypes.c_void_p, ctypes.POINTER(SEProjectInfo)]
        L.se_project_get_info.restype = ctypes.c_int32

        L.se_probe_ffmpeg.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(SEFFmpegStatusInfo)]
        L.se_probe_ffmpeg.restype = ctypes.c_int32

        L.se_audio_mix_project.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32, ctypes.POINTER(SEAudioMixReport)]
        L.se_audio_mix_project.restype = ctypes.c_int32

        L.se_web_build_audio.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32, ctypes.c_char_p, ctypes.POINTER(SEAudioMixReport)]
        L.se_web_build_audio.restype = ctypes.c_int32

        L.se_web_qa_capture.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32, ctypes.c_int32, ctypes.c_int32, ctypes.POINTER(SEWebQAReport)]
        L.se_web_qa_capture.restype = ctypes.c_int32

        L.se_web_export_mp4.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int32, ctypes.c_int32, ctypes.c_int32, ctypes.c_int32]
        L.se_web_export_mp4.restype = ctypes.c_int32

        if hasattr(L, "se_web_export_mp4_ex"):
            L.se_web_export_mp4_ex.argtypes = [
                ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                ctypes.c_int32, ctypes.c_int32, ctypes.c_int32, ctypes.c_int32, ctypes.c_int32
            ]
            L.se_web_export_mp4_ex.restype = ctypes.c_int32

    def close(self) -> None:
        if getattr(self, "handle", None):
            self.lib.se_engine_destroy(self.handle)
            self.handle = None

    def __del__(self):
        try:
            self.close()
        except Exception:
            pass

    def last_error(self) -> str:
        raw = self.lib.se_get_last_error(self.handle)
        return raw.decode("utf-8", errors="replace") if raw else ""

    @staticmethod
    def _info_to_dict(info: SEProjectInfo) -> dict:
        return {
            "name": _decode_cstr(info.name),
            "rootPath": _decode_cstr(info.rootPath),
            "projectFilePath": _decode_cstr(info.projectFilePath),
            "sceneFilePath": _decode_cstr(info.sceneFilePath),
            "previewImagePath": _decode_cstr(info.previewImagePath),
            "webEntryFilePath": _decode_cstr(info.webEntryFilePath),
            "aspectLabel": _decode_cstr(info.aspectLabel),
            "lastOpenedUtc": _decode_cstr(info.lastOpenedUtc),
            "templateType": int(info.templateType),
            "targetWidth": int(info.targetWidth),
            "targetHeight": int(info.targetHeight),
            "targetFps": int(info.targetFps),
            "videoBitrateKbps": int(info.videoBitrateKbps),
            "videoDurationSec": int(info.videoDurationSec),
        }

    def create_web_project(self, name: str, parent_dir: str, width: int = 1920, height: int = 1080, fps: int = 60) -> dict:
        p = SEProjectCreateParams(
            name=name.encode("utf-8"),
            directoryPath=parent_dir.encode("utf-8"),
            templateType=SE_TEMPLATE_WEB_ANIM,
            platform=SE_PLATFORM_VIDEO,
            targetWidth=width,
            targetHeight=height,
            targetFps=fps,
        )
        info = SEProjectInfo()
        st = self.lib.se_project_create(self.handle, ctypes.byref(p), ctypes.byref(info))
        if st != SE_OK:
            raise RuntimeError(self.last_error() or f"se_project_create failed ({st})")
        return self._info_to_dict(info)

    def open_project(self, path: str) -> dict:
        info = SEProjectInfo()
        st = self.lib.se_project_open(self.handle, path.encode("utf-8"), ctypes.byref(info))
        if st != SE_OK:
            raise RuntimeError(self.last_error() or f"se_project_open failed ({st})")
        return self._info_to_dict(info)

    def get_open_project(self) -> dict | None:
        if not self.lib.se_project_is_open(self.handle):
            return None
        info = SEProjectInfo()
        if self.lib.se_project_get_info(self.handle, ctypes.byref(info)) != SE_OK:
            return None
        return self._info_to_dict(info)

    def probe_ffmpeg(self) -> dict:
        info = SEFFmpegStatusInfo()
        st = self.lib.se_probe_ffmpeg(self.handle, b"", ctypes.byref(info))
        return {
            "available": bool(info.available and st == SE_OK),
            "resolvedPath": _decode_cstr(info.resolvedPath),
            "versionLine": _decode_cstr(info.versionLine),
            "errorMessage": _decode_cstr(info.errorMessage),
        }

    def web_build_audio(self, project_dir: str, fps: int = 60, provider: str = "auto") -> dict:
        rep = SEAudioMixReport()
        st = self.lib.se_web_build_audio(
            self.handle, project_dir.encode("utf-8"), int(fps), provider.encode("utf-8"), ctypes.byref(rep)
        )
        if st != SE_OK:
            raise RuntimeError(self.last_error() or f"se_web_build_audio failed ({st})")
        return {
            "totalDurationSec": round(float(rep.totalDurationSec), 3),
            "masterRms": round(float(rep.masterRms), 5),
            "masterPeak": round(float(rep.masterPeak), 5),
            "voiceLineCount": int(rep.voiceLineCount),
            "lipSyncFrameCount": int(rep.lipSyncFrameCount),
        }

    def web_export_mp4(self, project_dir: str, output_mp4: str, width: int = 1920, height: int = 1080,
                       fps: int = 60, bitrate_kbps: int = 12000, workers: int = 0) -> dict:
        if hasattr(self.lib, "se_web_export_mp4_ex"):
            st = self.lib.se_web_export_mp4_ex(
                self.handle,
                project_dir.encode("utf-8"),
                output_mp4.encode("utf-8"),
                int(width), int(height), int(fps), int(bitrate_kbps), int(workers),
            )
        else:
            st = self.lib.se_web_export_mp4(
                self.handle,
                project_dir.encode("utf-8"),
                output_mp4.encode("utf-8"),
                int(width), int(height), int(fps), int(bitrate_kbps),
            )
        if st != SE_OK:
            raise RuntimeError(self.last_error() or f"se_web_export_mp4 failed ({st})")
        out_path = Path(output_mp4).resolve()
        return {
            "outputPath": str(out_path),
            "sizeBytes": out_path.stat().st_size if out_path.exists() else 0,
            "width": width,
            "height": height,
            "fps": fps,
            "bitrateKbps": bitrate_kbps,
            "workers": workers,
        }
