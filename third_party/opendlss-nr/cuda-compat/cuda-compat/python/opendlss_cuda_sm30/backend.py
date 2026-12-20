"""ctypes binding for include/nr_cuda_sm30.h (ABI version 1)."""
from __future__ import annotations

import ctypes
import os
from pathlib import Path

NR_SM30_ABI_VERSION = 1

OK = 0
CONTRACT_CANONICAL = 0
CONTRACT_BROWSER_V1 = 1

_STATUS_NAMES = {
    0: "ok", -1: "invalid argument", -2: "no CUDA device",
    -3: "unsupported device (need compute capability 3.0)", -4: "CUDA runtime error",
    -5: "out of memory", -6: "not implemented in this build",
    -7: "ABI version mismatch", -8: "model load or layout failure",
}


def _default_library() -> Path:
    env = os.environ.get("OPENDLSS_SM30_LIBRARY")
    if env:
        return Path(env)
    here = Path(__file__).resolve()
    for base in (here.parents[3] / "build", here.parents[2] / "build"):
        candidate = base / "libnr_cuda_sm30.so"
        if candidate.exists():
            return candidate
    raise FileNotFoundError(
        "libnr_cuda_sm30.so not found; build with -DDLSS5VK_BUILD_CUDA_SM30=ON "
        "and set OPENDLSS_SM30_LIBRARY if it lives elsewhere")


def load_library(path: str | os.PathLike | None = None) -> ctypes.CDLL:
    lib = ctypes.CDLL(str(path or _default_library()))
    lib.nr_sm30_abi_version.restype = ctypes.c_uint32
    lib.nr_sm30_abi_version.argtypes = []
    lib.nr_sm30_status_name.restype = ctypes.c_char_p
    lib.nr_sm30_status_name.argtypes = [ctypes.c_int]
    lib.nr_sm30_context_create.restype = ctypes.c_int
    lib.nr_sm30_context_create.argtypes = [ctypes.POINTER(ctypes.c_void_p), ctypes.c_int]
    lib.nr_sm30_context_destroy.restype = ctypes.c_int
    lib.nr_sm30_context_destroy.argtypes = [ctypes.c_void_p]
    lib.nr_sm30_device_count.restype = ctypes.c_int
    lib.nr_sm30_device_count.argtypes = [ctypes.POINTER(ctypes.c_int)]
    lib.nr_sm30_device_info.restype = ctypes.c_int
    lib.nr_sm30_device_info.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_int),
                                        ctypes.POINTER(ctypes.c_int), ctypes.c_char_p,
                                        ctypes.c_size_t]
    lib.nr_sm30_last_error.restype = ctypes.c_char_p
    lib.nr_sm30_last_error.argtypes = [ctypes.c_void_p]
    lib.nr_sm30_model_load.restype = ctypes.c_int
    lib.nr_sm30_model_load.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p),
                                       ctypes.c_char_p, ctypes.c_int]
    lib.nr_sm30_model_unload.restype = ctypes.c_int
    lib.nr_sm30_model_unload.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    abi = lib.nr_sm30_abi_version()
    if abi != NR_SM30_ABI_VERSION:
        raise RuntimeError(f"ABI mismatch: library {abi}, wrapper {NR_SM30_ABI_VERSION}")
    return lib


class Sm30Backend:
    """Owns a context; `with` or explicit close(). Device-gated (needs a GT 650M-class GPU)."""

    def __init__(self, ordinal: int = 0, library: str | os.PathLike | None = None):
        self.lib = load_library(library)
        self.ctx = ctypes.c_void_p()
        status = self.lib.nr_sm30_context_create(ctypes.byref(self.ctx), ordinal)
        if status != OK:
            raise RuntimeError(f"context_create failed: {self._name(status)}")
        major, minor = ctypes.c_int(), ctypes.c_int()
        name = ctypes.create_string_buffer(256)
        if self.lib.nr_sm30_device_info(ordinal, ctypes.byref(major), ctypes.byref(minor),
                                        name, len(name)) == OK:
            self.device_name = name.value.decode()
            self.compute_capability = (major.value, minor.value)

    @staticmethod
    def _name(status: int) -> str:
        return _STATUS_NAMES.get(status, f"status {status}")

    def device_count(self) -> int:
        count = ctypes.c_int()
        if self.lib.nr_sm30_device_count(ctypes.byref(count)) != OK:
            return 0
        return count.value

    def model_load(self, directory: str, verify_hashes: bool = True) -> None:
        self.model = ctypes.c_void_p()
        status = self.lib.nr_sm30_model_load(self.ctx, ctypes.byref(self.model),
                                             directory.encode(), 1 if verify_hashes else 0)
        if status != OK:
            raise RuntimeError(f"model_load failed: {self.lib.nr_sm30_last_error(self.ctx)}")

    def close(self) -> None:
        if self.ctx:
            self.lib.nr_sm30_context_destroy(self.ctx)
            self.ctx = ctypes.c_void_p()

    def __enter__(self) -> "Sm30Backend":
        return self

    def __exit__(self, *exc) -> None:
        self.close()
