#!/usr/bin/env python3
"""Offline test runner for EOS M mlv_play fixes.

Runs all Python unittest suites (test_*.py) and compiles + executes all
host C unit tests (test_*.c) in contrib/mlv_play_test/.
"""
import glob
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
MLV_PLAY_DIR = os.path.join(REPO, "modules", "mlv_play")


def find_vcvars64():
    candidates = [
        r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
        r"C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
        r"C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
        r"C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    ]
    vswhere = os.path.join(
        os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
        "Microsoft Visual Studio",
        "Installer",
        "vswhere.exe",
    )
    if os.path.isfile(vswhere):
        try:
            out = subprocess.check_output(
                [vswhere, "-products", "*", "-property", "installationPath"],
                text=True,
                stderr=subprocess.DEVNULL,
            ).strip()
            for line in out.splitlines():
                p = os.path.join(line.strip(), "VC", "Auxiliary", "Build", "vcvars64.bat")
                if p not in candidates:
                    candidates.insert(0, p)
        except Exception:
            pass
    for path in candidates:
        if os.path.isfile(path):
            return path
    return None


def get_msvc_env(vcvars_path):
    cmd = f'call "{vcvars_path}" >nul && set'
    out = subprocess.check_output(cmd, shell=True, text=True)
    env = {}
    for line in out.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            env[k] = v
    return env


def run_c_tests():
    c_files = sorted(glob.glob(os.path.join(HERE, "test_*.c")))
    if not c_files:
        return 0, 0

    compiler = shutil.which("gcc") or shutil.which("clang")
    msvc_env = None
    if not compiler and os.name == "nt":
        vcvars = find_vcvars64()
        if vcvars:
            msvc_env = get_msvc_env(vcvars)
            path_val = msvc_env.get("Path") or msvc_env.get("PATH") or ""
            compiler = shutil.which("cl.exe", path=path_val)
            is_msvc = bool(compiler)
        else:
            is_msvc = False
    else:
        is_msvc = False

    if not compiler:
        print("ERROR: No C compiler found (gcc, clang, or MSVC cl.exe).", file=sys.stderr)
        return 0, len(c_files)

    passed = 0
    failed = 0
    with tempfile.TemporaryDirectory(prefix="mlv_play_test_") as tmpdir:
        for src in c_files:
            name = os.path.basename(src)
            exe_name = os.path.splitext(name)[0] + (".exe" if os.name == "nt" else "")
            exe_path = os.path.join(tmpdir, exe_name)
            obj_path = os.path.join(tmpdir, os.path.splitext(name)[0] + ".obj")

            if is_msvc:
                compile_cmd = [
                    compiler,
                    "/nologo",
                    "/W4",
                    "/WX",
                    "/TC",
                    "/D_CRT_SECURE_NO_WARNINGS",
                    f"/I{MLV_PLAY_DIR}",
                    src,
                    f"/Fo:{obj_path}",
                    f"/Fe:{exe_path}",
                ]
                res = subprocess.run(compile_cmd, env=msvc_env, capture_output=True, text=True)
            else:
                compile_cmd = [
                    compiler,
                    "-std=c99",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    f"-I{MLV_PLAY_DIR}",
                    src,
                    "-o",
                    exe_path,
                ]
                res = subprocess.run(compile_cmd, capture_output=True, text=True)

            if res.returncode != 0:
                print(f"FAIL [compile] {name}")
                if res.stdout:
                    print(res.stdout)
                if res.stderr:
                    print(res.stderr, file=sys.stderr)
                failed += 1
                continue

            run_res = subprocess.run([exe_path], capture_output=True, text=True)
            if run_res.returncode != 0:
                print(f"FAIL [run] {name} (exit {run_res.returncode})")
                if run_res.stdout:
                    print(run_res.stdout)
                if run_res.stderr:
                    print(run_res.stderr, file=sys.stderr)
                failed += 1
            else:
                print(f"PASS [C] {name}: {run_res.stdout.strip()}")
                passed += 1

    return passed, failed


def run_py_tests():
    loader = unittest.TestLoader()
    suite = loader.discover(HERE, pattern="test_*.py")
    runner = unittest.TextTestRunner(verbosity=2)
    result = runner.run(suite)
    failed = len(result.failures) + len(result.errors)
    passed = result.testsRun - failed
    return passed, failed


def main():
    py_pass, py_fail = run_py_tests()
    c_pass, c_fail = run_c_tests()
    total_pass = py_pass + c_pass
    total_fail = py_fail + c_fail
    print(f"\nSUMMARY: {total_pass} passed, {total_fail} failed (python={py_pass}/{py_pass + py_fail}, c_binaries={c_pass}/{c_pass + c_fail})")
    return 0 if total_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
