"""Minimal ctypes wrapper for the OpenDLSS-NR CUDA SM30 backend.

Scope: device discovery, context lifecycle, memory, and the block-0 selftest
path on the target machine. This is deliberately smaller than the SM75 port's
package (upstream PR #6): the SM30 milestone needs a runnable selftest, not a
full graph runtime. Importing this module never loads the shared library; it
is found via OPENDLSS_SM30_LIBRARY or the default build path.
"""
from .backend import Sm30Backend, load_library, __all__ as _all
__all__ = ["Sm30Backend", "load_library"]
