"""Validate the deployed D3DCompiler's cold Shader Model 5.1 compilation on CPU.

The AMD NR codec compiles cs_5_1 on first use. An old Qt donor can carry the
Windows 8.1 compiler, which loads successfully but rejects that profile.
"""
from pathlib import Path
import ctypes
import hashlib
import json
import os


def validate_shader_compiler(path):
    path = Path(path).resolve(strict=True)
    if os.name != "nt":
        raise RuntimeError("Deployed D3DCompiler admission requires Windows")
    library = ctypes.WinDLL(str(path))
    compile_shader = library.D3DCompile
    compile_shader.restype = ctypes.c_long
    compile_shader.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_char_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
        ctypes.c_uint, ctypes.c_uint, ctypes.POINTER(ctypes.c_void_p),
        ctypes.POINTER(ctypes.c_void_p)]
    source = b"RWStructuredBuffer<float4> Output : register(u0); [numthreads(1,1,1)] void main(uint3 id : SV_DispatchThreadID) { Output[id.x] = float4(1,2,3,4); }"
    code, errors = ctypes.c_void_p(), ctypes.c_void_p()

    def blob_bytes(blob):
        table = ctypes.cast(blob, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
        pointer = ctypes.WINFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p)(table[3])(blob)
        size = ctypes.WINFUNCTYPE(ctypes.c_size_t, ctypes.c_void_p)(table[4])(blob)
        return ctypes.string_at(pointer, size)

    def release(blob):
        if blob:
            table = ctypes.cast(blob, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
            ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(table[2])(blob)

    try:
        result = compile_shader(source, len(source), b"cold-compiler-admission.hlsl",
            None, None, b"main", b"cs_5_1", 0, 0, ctypes.byref(code), ctypes.byref(errors))
        message = blob_bytes(errors).decode("utf-8", errors="replace") if errors else ""
        if result < 0 or not code:
            raise ValueError(f"{path} cannot compile the required cs_5_1 profile: {message}")
        bytecode = blob_bytes(code)
        if not bytecode.startswith(b"DXBC"):
            raise ValueError("D3DCompiler produced no DXBC container")
        loaded = ctypes.create_unicode_buffer(32768)
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.GetModuleFileNameW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_uint]
        kernel.GetModuleFileNameW.restype = ctypes.c_uint
        if not kernel.GetModuleFileNameW(library._handle, loaded, len(loaded)):
            raise ctypes.WinError(ctypes.get_last_error())
        if Path(loaded.value).resolve() != path:
            raise ValueError("D3DCompiler resolved to an unexpected library")
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        return {"path": str(path), "loadedPath": loaded.value, "sha256": digest,
                "profile": "cs_5_1", "coldCompilePassed": True,
                "bytecodeBytes": len(bytecode), "gpuExecuted": False}
    finally:
        release(code)
        release(errors)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path)
    args = parser.parse_args()
    print(json.dumps(validate_shader_compiler(args.compiler), indent=2))
