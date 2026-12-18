#!/usr/bin/env python3
"""Host tests for the day rules: device/app/day.c and device/app/logic.c, built natively and run.

    python device/tests/run.py            # build, run every test
    python device/tests/run.py NAME ...   # only these tests
    python device/tests/run.py -v         # show what the passing tests print too

Uses the Zig C compiler the simulator build uses (python device/tools/setup.py installs it). The two
files under test are compiled with the undefined-behaviour checks on, so an index past the end of a
fixed array or a number that doesn't fit stops the test. Every test runs in a process of its own: one
that crashes is one failure. Exit code 0 only when every test did what is expected of it.

A test marked XFAIL in test_day.c shows a known fault in the app's code: failing is what is expected
of it. When it starts passing the fault is fixed, and the run fails until the mark is taken off.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEVICE = os.path.abspath(os.path.join(HERE, '..'))
APP = os.path.join(DEVICE, 'app')
CJSON = os.path.join(APP, 'vendor', 'cjson')
DEMO = os.path.join(DEVICE, 'platform', 'sim', 'web', 'demo')
OBJ = os.path.join(DEVICE, 'build', 'tests')
EXE = os.path.join(OBJ, 'tests.exe' if os.name == 'nt' else 'tests')

CHECKED = ['-fsanitize=undefined', '-fsanitize-trap=undefined', '-fno-sanitize-recover=undefined']
SOURCES = [
    # (file, checked for undefined behaviour)
    (os.path.join(APP, 'day.c'), True),
    (os.path.join(APP, 'logic.c'), True),
    (os.path.join(HERE, 'test_day.c'), True),
    (os.path.join(CJSON, 'cJSON.c'), False),   # third-party: not what is under test
]


def zig():
    venv = os.path.join(DEVICE, '.tools', 'venv')
    py = os.path.join(venv, 'Scripts', 'python.exe') if os.name == 'nt' else os.path.join(venv, 'bin', 'python')
    if os.path.exists(py):
        return [py, '-m', 'ziglang']
    if shutil.which('zig'):
        return ['zig']
    sys.exit('No Zig compiler found. Run: python device/tools/setup.py')


def build():
    os.makedirs(OBJ, exist_ok=True)
    cc = zig() + ['cc']
    common = ['-O1', '-g', '-std=c11', '-Wall', '-Wextra', '-I', APP, '-I', CJSON]
    objs = []
    for src, checked in SOURCES:
        obj = os.path.join(OBJ, os.path.splitext(os.path.basename(src))[0] + '.o')
        flags = common + (CHECKED if checked else ['-fno-sanitize=undefined', '-w'])
        r = subprocess.run(cc + flags + ['-c', src, '-o', obj], capture_output=True, text=True)
        if r.returncode or r.stderr.strip():
            sys.stderr.write(r.stderr)
        if r.returncode:
            sys.exit('could not compile ' + os.path.relpath(src, DEVICE))
        objs.append(obj)
    r = subprocess.run(cc + objs + ['-o', EXE], capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stderr)
        sys.exit('could not link the tests')


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    verbose = '-v' in sys.argv
    build()
    listed = subprocess.run([EXE, '--list'], capture_output=True, text=True)
    if listed.returncode:
        sys.exit('the tests do not start')
    tests = [line.split('\t', 1) for line in listed.stdout.splitlines() if line.strip()]
    unknown = [a for a in args if a not in [t[0] for t in tests]]
    if unknown:
        sys.exit('no test called ' + ', '.join(unknown))

    passed, failed, expected, surprise = [], [], [], []
    for name, note in tests:
        if args and name not in args:
            continue
        try:
            r = subprocess.run([EXE, name, DEMO], capture_output=True, text=True, timeout=120)
            code, out = r.returncode, (r.stdout + r.stderr).rstrip()
        except subprocess.TimeoutExpired as e:
            code, out = -1, ((e.stdout or '') if isinstance(e.stdout, str) else '') + '\n    (still running after 120 s: stopped)'
        ok = code == 0
        how = '' if code in (0, 1) else '    (stopped with exit code %d: a crash, or an undefined-behaviour check)' % code
        if note:
            if ok:
                surprise.append(name)
                print('PASSES?  %s\n    marked XFAIL but it passes now: fixed? Take the mark off in test_day.c.\n    the mark said: %s' % (name, note))
            else:
                expected.append(name)
                print('xfail    %s\n    %s' % (name, note))
                if verbose:
                    print(out + ('\n' + how if how else ''))
        elif ok:
            passed.append(name)
            print('ok       %s' % name)
            if verbose and out:
                print(out)
        else:
            failed.append(name)
            print('FAILED   %s' % name)
            if out:
                print(out)
            if how:
                print(how)

    total = len(passed) + len(failed) + len(expected) + len(surprise)
    print('\n%d tests: %d passed, %d failed, %d expected failures (known bugs in the app, see the notes above)%s'
          % (total, len(passed), len(failed), len(expected), ', %d marked XFAIL but passing' % len(surprise) if surprise else ''))
    sys.exit(1 if failed or surprise else 0)


if __name__ == '__main__':
    main()
