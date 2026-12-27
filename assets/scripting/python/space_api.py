# File: assets/scripting/python/space_api.py
# Space Engine Studio — Native C ABI Python SDK (ctypes binding to SEScriptHostAPI)
import ctypes
import importlib.util
import os
import traceback


class Vec3(ctypes.Structure):
    _fields_ = [("x", ctypes.c_float), ("y", ctypes.c_float), ("z", ctypes.c_float)]

    def __repr__(self) -> str:
        return f"Vec3({self.x:.3f}, {self.y:.3f}, {self.z:.3f})"


class RaycastHit(ctypes.Structure):
    _fields_ = [
        ("hit", ctypes.c_int32),
        ("entityId", ctypes.c_uint64),
        ("distance", ctypes.c_float),
        ("point", Vec3),
        ("normal", Vec3),
    ]


_CTX = ctypes.c_void_p
_U64 = ctypes.c_uint64
_I32 = ctypes.c_int32
_F32 = ctypes.c_float
_CSTR = ctypes.c_char_p
_SIZE = ctypes.c_size_t


class _HostAPI(ctypes.Structure):
    _fields_ = [
        ("apiVersion", ctypes.c_uint32),
        ("FindEntityByName", ctypes.CFUNCTYPE(_U64, _CTX, _CSTR)),
        ("EntityExists", ctypes.CFUNCTYPE(_I32, _CTX, _U64)),
        ("CreateEntity", ctypes.CFUNCTYPE(_U64, _CTX, _CSTR, _CSTR)),
        ("DestroyEntity", ctypes.CFUNCTYPE(_I32, _CTX, _U64)),
        ("GetPosition", ctypes.CFUNCTYPE(_I32, _CTX, _U64, ctypes.POINTER(Vec3))),
        ("SetPosition", ctypes.CFUNCTYPE(_I32, _CTX, _U64, Vec3)),
        ("GetRotation", ctypes.CFUNCTYPE(_I32, _CTX, _U64, ctypes.POINTER(Vec3))),
        ("SetRotation", ctypes.CFUNCTYPE(_I32, _CTX, _U64, Vec3)),
        ("GetScale", ctypes.CFUNCTYPE(_I32, _CTX, _U64, ctypes.POINTER(Vec3))),
        ("SetScale", ctypes.CFUNCTYPE(_I32, _CTX, _U64, Vec3)),
        ("GetPropertyFloat", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, ctypes.POINTER(_F32))),
        ("SetPropertyFloat", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, _F32)),
        ("GetPropertyVec3", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, ctypes.POINTER(Vec3))),
        ("SetPropertyVec3", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, Vec3)),
        ("GetPropertyBool", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, ctypes.POINTER(_I32))),
        ("SetPropertyBool", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, _I32)),
        ("GetPropertyString", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, ctypes.c_char_p, _SIZE)),
        ("SetPropertyString", ctypes.CFUNCTYPE(_I32, _CTX, _U64, _CSTR, _CSTR)),
        ("ApplyForce", ctypes.CFUNCTYPE(_I32, _CTX, _U64, Vec3)),
        ("SetVelocity", ctypes.CFUNCTYPE(_I32, _CTX, _U64, Vec3)),
        ("GetVelocity", ctypes.CFUNCTYPE(_I32, _CTX, _U64, ctypes.POINTER(Vec3))),
        ("Raycast", ctypes.CFUNCTYPE(_I32, _CTX, Vec3, Vec3, _F32, ctypes.POINTER(RaycastHit))),
        ("IsKeyDown", ctypes.CFUNCTYPE(_I32, _CTX, _I32)),
        ("GetMouseDelta", ctypes.CFUNCTYPE(None, _CTX, ctypes.POINTER(_F32), ctypes.POINTER(_F32))),
        ("LogInfo", ctypes.CFUNCTYPE(None, _CTX, _CSTR)),
        ("LogWarn", ctypes.CFUNCTYPE(None, _CTX, _CSTR)),
        ("LogError", ctypes.CFUNCTYPE(None, _CTX, _CSTR)),
        ("NetGetRole", ctypes.CFUNCTYPE(_I32, _CTX)),
        ("NetGetLocalPeerId", ctypes.CFUNCTYPE(ctypes.c_uint32, _CTX)),
        ("NetFireServer", ctypes.CFUNCTYPE(_I32, _CTX, _CSTR, _CSTR)),
        ("NetFireClient", ctypes.CFUNCTYPE(_I32, _CTX, ctypes.c_uint32, _CSTR, _CSTR)),
        ("NetFireAllClients", ctypes.CFUNCTYPE(_I32, _CTX, _CSTR, _CSTR)),
        ("NetInvokeServer", ctypes.CFUNCTYPE(_I32, _CTX, _CSTR, _CSTR, ctypes.c_char_p, _SIZE)),
    ]


_api = None
_ctx = None
_modules = {}


def _bind_host(api_addr: int, ctx_addr: int) -> None:
    global _api, _ctx
    _api = ctypes.cast(ctypes.c_void_p(api_addr), ctypes.POINTER(_HostAPI)).contents
    _ctx = ctypes.c_void_p(ctx_addr)


def _ensure_bound():
    if _api is None or _ctx is None:
        raise RuntimeError("space_api host is not bound")


# ---------------- Public Python Script API ----------------

def find_entity(name: str) -> int:
    _ensure_bound()
    return int(_api.FindEntityByName(_ctx, name.encode("utf-8")))


def entity_exists(entity_id: int) -> bool:
    _ensure_bound()
    return bool(_api.EntityExists(_ctx, entity_id))


def create_entity(name: str, shape: str = "Cube") -> int:
    _ensure_bound()
    return int(_api.CreateEntity(_ctx, name.encode("utf-8"), shape.encode("utf-8")))


def destroy_entity(entity_id: int) -> bool:
    _ensure_bound()
    return bool(_api.DestroyEntity(_ctx, entity_id))


def get_position(entity_id: int) -> Vec3:
    _ensure_bound()
    v = Vec3()
    _api.GetPosition(_ctx, entity_id, ctypes.byref(v))
    return v


def set_position(entity_id: int, x: float, y: float, z: float) -> bool:
    _ensure_bound()
    return bool(_api.SetPosition(_ctx, entity_id, Vec3(float(x), float(y), float(z))))


def get_rotation(entity_id: int) -> Vec3:
    _ensure_bound()
    v = Vec3()
    _api.GetRotation(_ctx, entity_id, ctypes.byref(v))
    return v


def set_rotation(entity_id: int, x: float, y: float, z: float) -> bool:
    _ensure_bound()
    return bool(_api.SetRotation(_ctx, entity_id, Vec3(float(x), float(y), float(z))))


def get_scale(entity_id: int) -> Vec3:
    _ensure_bound()
    v = Vec3()
    _api.GetScale(_ctx, entity_id, ctypes.byref(v))
    return v


def set_scale(entity_id: int, x: float, y: float, z: float) -> bool:
    _ensure_bound()
    return bool(_api.SetScale(_ctx, entity_id, Vec3(float(x), float(y), float(z))))


def get_property_float(entity_id: int, prop_name: str) -> float:
    _ensure_bound()
    val = ctypes.c_float(0.0)
    _api.GetPropertyFloat(_ctx, entity_id, prop_name.encode("utf-8"), ctypes.byref(val))
    return float(val.value)


def set_property_float(entity_id: int, prop_name: str, value: float) -> bool:
    _ensure_bound()
    return bool(_api.SetPropertyFloat(_ctx, entity_id, prop_name.encode("utf-8"), float(value)))


def get_property_vec3(entity_id: int, prop_name: str) -> Vec3:
    _ensure_bound()
    v = Vec3()
    _api.GetPropertyVec3(_ctx, entity_id, prop_name.encode("utf-8"), ctypes.byref(v))
    return v


def set_property_vec3(entity_id: int, prop_name: str, x: float, y: float, z: float) -> bool:
    _ensure_bound()
    return bool(_api.SetPropertyVec3(_ctx, entity_id, prop_name.encode("utf-8"), Vec3(float(x), float(y), float(z))))


def get_property_bool(entity_id: int, prop_name: str) -> bool:
    _ensure_bound()
    val = ctypes.c_int32(0)
    _api.GetPropertyBool(_ctx, entity_id, prop_name.encode("utf-8"), ctypes.byref(val))
    return bool(val.value)


def set_property_bool(entity_id: int, prop_name: str, value: bool) -> bool:
    _ensure_bound()
    return bool(_api.SetPropertyBool(_ctx, entity_id, prop_name.encode("utf-8"), 1 if value else 0))


def apply_force(entity_id: int, fx: float, fy: float, fz: float) -> bool:
    _ensure_bound()
    return bool(_api.ApplyForce(_ctx, entity_id, Vec3(float(fx), float(fy), float(fz))))


def set_velocity(entity_id: int, vx: float, vy: float, vz: float) -> bool:
    _ensure_bound()
    return bool(_api.SetVelocity(_ctx, entity_id, Vec3(float(vx), float(vy), float(vz))))


def get_velocity(entity_id: int) -> Vec3:
    _ensure_bound()
    v = Vec3()
    _api.GetVelocity(_ctx, entity_id, ctypes.byref(v))
    return v


def raycast(ox: float, oy: float, oz: float, dx: float, dy: float, dz: float, max_dist: float = 100.0) -> RaycastHit:
    _ensure_bound()
    hit = RaycastHit()
    _api.Raycast(_ctx, Vec3(ox, oy, oz), Vec3(dx, dy, dz), float(max_dist), ctypes.byref(hit))
    return hit


def is_key_down(key_code: int) -> bool:
    _ensure_bound()
    return bool(_api.IsKeyDown(_ctx, int(key_code)))


def get_mouse_delta():
    _ensure_bound()
    dx = ctypes.c_float(0.0)
    dy = ctypes.c_float(0.0)
    _api.GetMouseDelta(_ctx, ctypes.byref(dx), ctypes.byref(dy))
    return (float(dx.value), float(dy.value))


def log_info(msg: str) -> None:
    if _api and _ctx:
        _api.LogInfo(_ctx, str(msg).encode("utf-8"))


def log_warn(msg: str) -> None:
    if _api and _ctx:
        _api.LogWarn(_ctx, str(msg).encode("utf-8"))


def log_error(msg: str) -> None:
    if _api and _ctx:
        _api.LogError(_ctx, str(msg).encode("utf-8"))


def net_get_role() -> int:
    _ensure_bound()
    return int(_api.NetGetRole(_ctx))


def net_get_local_peer_id() -> int:
    _ensure_bound()
    return int(_api.NetGetLocalPeerId(_ctx))


def fire_server(event_name: str, payload: str = "") -> bool:
    _ensure_bound()
    return bool(_api.NetFireServer(_ctx, event_name.encode("utf-8"), payload.encode("utf-8")))


def fire_client(peer_id: int, event_name: str, payload: str = "") -> bool:
    _ensure_bound()
    return bool(_api.NetFireClient(_ctx, int(peer_id), event_name.encode("utf-8"), payload.encode("utf-8")))


def fire_all_clients(event_name: str, payload: str = "") -> bool:
    _ensure_bound()
    return bool(_api.NetFireAllClients(_ctx, event_name.encode("utf-8"), payload.encode("utf-8")))


def invoke_server(func_name: str, payload: str = "") -> str:
    _ensure_bound()
    buf = ctypes.create_string_buffer(1024)
    ok = _api.NetInvokeServer(_ctx, func_name.encode("utf-8"), payload.encode("utf-8"), buf, 1024)
    return buf.value.decode("utf-8", errors="replace") if ok else ""


# ---------------- Engine Runtime Dispatch (Hot-Reload & Error Isolation) ----------------

def _load_script(script_path: str) -> int:
    try:
        norm = os.path.normpath(script_path)
        mod_name = f"space_user_script_{abs(hash(norm))}_{os.path.getmtime(norm):.0f}"
        spec = importlib.util.spec_from_file_location(mod_name, norm)
        if spec is None or spec.loader is None:
            log_error(f"[Python] Failed to create module spec for {norm}")
            return 0
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        _modules[norm] = mod
        return 1
    except Exception:
        log_error(f"[Python] Error loading {script_path}:\n{traceback.format_exc()}")
        return 0


def _unload_script(script_path: str) -> None:
    norm = os.path.normpath(script_path)
    _modules.pop(norm, None)


def _dispatch(script_path: str, hook_name: str, entity_id: int, arg2=None) -> int:
    try:
        norm = os.path.normpath(script_path)
        mod = _modules.get(norm)
        if mod is None:
            return 0
        fn = getattr(mod, hook_name, None)
        if fn is None:
            # Also support PascalCase aliases (OnStart / OnUpdate / etc.)
            pascal = "".join(p.capitalize() for p in hook_name.split("_"))
            fn = getattr(mod, pascal, None)
        if fn is None:
            return 1
        if arg2 is None:
            fn(entity_id)
        else:
            fn(entity_id, arg2)
        return 1
    except Exception:
        log_error(f"[Python] Runtime exception in {os.path.basename(script_path)}::{hook_name}:\n{traceback.format_exc()}")
        return 0


def _dispatch_server_event(script_path: str, sender_peer_id: int, event_name: str, payload: str) -> int:
    try:
        mod = _modules.get(os.path.normpath(script_path))
        if mod is None:
            return 0
        fn = getattr(mod, "on_server_event", None) or getattr(mod, "OnServerEvent", None)
        if fn:
            fn(int(sender_peer_id), str(event_name), str(payload))
        return 1
    except Exception:
        log_error(f"[Python] on_server_event exception:\n{traceback.format_exc()}")
        return 0


def _dispatch_client_event(script_path: str, event_name: str, payload: str) -> int:
    try:
        mod = _modules.get(os.path.normpath(script_path))
        if mod is None:
            return 0
        fn = getattr(mod, "on_client_event", None) or getattr(mod, "OnClientEvent", None)
        if fn:
            fn(str(event_name), str(payload))
        return 1
    except Exception:
        log_error(f"[Python] on_client_event exception:\n{traceback.format_exc()}")
        return 0
