"""nplus-nx (2026-11-29): `import xxhash` for the tools on a PC without the Python package (no download): the XXH3
subset of tools/xxhash_compat.py (burnout-nx's, backed by out/python/xxhash.dll, built from sdk/thirdparty/xxHash by
burnout-nx's tools/build_python_xxhash.bat). Remove this file where the real package is installed."""
from xxhash_compat import xxh3_64_intdigest, xxh3_64_hexdigest  # noqa: F401
