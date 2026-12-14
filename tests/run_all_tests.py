"""
Run the TheiaMCR_C unit tests and write the CRA test report (CRA-TR-003).

The tests use a mock MCR board, so no hardware is needed.  Each build configuration runs the full test
program (TheiaMCR_tests) and writes a JUnit XML file; the report combines all of them.

Usage (from the repository folder):
    python tests/run_all_tests.py                    Windows Debug + Release
    python tests/run_all_tests.py --asan             + Windows AddressSanitizer build
    python tests/run_all_tests.py --asan --linux     + Linux GCC, GCC ASan/UBSan and libFuzzer (Docker)
    python tests/run_all_tests.py --report-only      report from the results of the last run
    python tests/run_all_tests.py --asan --linux --hardware COM10 --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
                                                     everything, with real MCR boards on Windows and Linux
    python tests/run_all_tests.py --hardware-only --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
                                                     only the Linux hardware check (ex. after moving the board),
                                                     added to the results of the last run

Moving one board between the computers: run the full command with the board on one computer (ex. --hardware COM10),
then move the board and run --hardware-only for the other computer.  The report then has both hardware checks.

Options:
    --linux               run the Linux builds in Docker (needs Docker Desktop running)
    --ssh USER@HOST       run the Linux builds on a Linux machine over SSH (needs cmake and g++ there; key login)
    --hardware PORT       run the hardware check with a real MCR board on this computer (ex. COM10)
    --ssh-hardware PORT   run the hardware check on the --ssh machine (ex. /dev/ttyUSB0)
    --lens TYPE           lens for the hardware checks: TL1250 (default) or TL410
    --unplug              hardware checks also test a lost USB connection (unplug and reconnect the cable when asked)
    --hardware-only       run only the hardware checks named; keep every other result of the last run
    --fuzz-seconds N      libFuzzer run time for --linux (default 300, 0 = no fuzzing)
    --no-windows          keep the Windows results of the last run (e.g. to repeat only --linux)
    --out FOLDER          report folder (default: tests/)

The report is written as CRA-TR-003_TheiaMCR_C_<version>_UnitTests_<date>.md.  Copy it to the CRA evidence
folder (003_TheiaMCR_C).  The script returns 0 if every test passed, 1 otherwise.
"""
import argparse
import datetime
import os
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PRODUCT = 'TheiaMCR_C'
REVISION_CODE = 'TR-003'
LINUX_IMAGE = 'theiamcr-c-tests'

# Test categories (TEST(category, name) in tests/cpp) and the CRA-RA-002 security requirements they cover
CATEGORIES = {
    'input_validation':      ('SW-01', 'API input validation / boundary testing',
                              'min, max, out-of-range, negative and INT_MIN/INT_MAX values for every public function; '
                              'nothing is written to the port for an invalid value'),
    'c_api':                 ('SW-01, SW-02', 'C interface input validation and error handling',
                              'NULL handles and buffers, buffer sizes, string truncation, no exception crosses the C interface'),
    'fuzz_sendCmd':          ('SW-02, SW-03', 'Command path robustness and reply parser fuzzing',
                              'malformed and random 0-500 byte commands through sendCmd; malformed, truncated, oversized, '
                              'delayed, endless and random board replies'),
    'fuzz_target':           ('SW-03', 'Board reply fuzz target (also run by libFuzzer)',
                              'random conversations with the board: API calls and every reply byte from the fuzz input'),
    'error_handling':        ('SW-02, SW-03', 'Error propagation',
                              'error replies, no reply and serial port failures for every board command; '
                              'position unchanged and the move not repeated after a failed move'),
    'no_unintended_motion':  ('SW-11', 'Unintended actuation / safe state',
                              'no motion command on creation, init without homing, close or any error path'),
    'device_identification': ('SW-16', 'Device identification before command',
                              'only the firmware request is sent until a valid MCR firmware reply (FW 5 or later) is received'),
    'logging':               ('SW-13', 'Logging and error output',
                              'own logger only, events logged at the right level, no user folder above DEBUG, '
                              'command bytes only at TRACE, log file set-up in a fresh process'),
    'robustness':            ('SW-10', 'Resource exhaustion / robustness',
                              'rapid repeated calls, memory growth, bounded time-outs, unplug / reconnect, '
                              'separate instances on separate threads'),
    'serial_port':           ('SW-10, SW-16', 'Serial port (SimpleSerial)',
                              'missing port, non-serial device, exclusive port use and a pseudo-terminal board on Linux'),
}

# Python TheiaMCR tests that have no C++ equivalent, and why
NOT_APPLICABLE = [
    ('test_input_validation: wrong-type arguments (str, None, float, NaN, list, dict)',
     'The C++ and C functions take int / bool / const char* arguments: other types are rejected by the compiler.'),
    ('test_input_validation: moveAbs_rounds_float_step, moveRel_rejects_invalid_correctForBL',
     'Same reason: the step count is an int and correctForBL a bool.'),
    ('test_input_validation: setCommunicationPath',
     'The C++ library has no setCommunicationPath function (USB only).'),
    ('test_logging: import_adds_no_handlers, no_root_handler_added',
     'C++ equivalent: own_logger_with_console_sink_only and default_logger_not_changed (spdlog default logger).'),
    ('test_fuzz_sendCmd: serial_port_string_instead_of_object, attribute_error',
     'Python-only object type errors; the C++ port is a typed ISerialPort object.'),
]


def run(cmd, cwd=ROOT, **kw):
    print('>', ' '.join(cmd))
    return subprocess.run(cmd, cwd=cwd, **kw)


def library_version():
    with open(os.path.join(ROOT, 'include', 'TheiaMCR.h'), encoding='utf-8') as f:
        m = re.search(r'MCR_REVISION\s*=\s*"([^"]+)"', f.read())
    return m.group(1) if m else 'unknown'


def version_for_filename(version):
    return 'v' + version[2:] if version.lower().startswith('v.') else version


def git_state():
    try:
        commit = subprocess.run(['git', 'rev-parse', '--short', 'HEAD'], cwd=ROOT, capture_output=True,
                                text=True).stdout.strip()
        dirty = subprocess.run(['git', 'status', '--porcelain'], cwd=ROOT, capture_output=True,
                               text=True).stdout.strip()
        return commit + (' (with uncommitted changes)' if dirty else '')
    except OSError:
        return 'unknown'


# ---------------------------------------------------------------------------------------------- runs
def run_windows(build_dir, configs, extra_cmake, label_prefix):
    """Configure/build build_dir and run the test program for each configuration.  Returns JUnit files."""
    if not os.path.exists(os.path.join(build_dir, 'CMakeCache.txt')):
        r = run(['cmake', '-S', ROOT, '-B', build_dir, '-DBUILD_TESTS=ON'] + extra_cmake)
        if r.returncode != 0:
            sys.exit('CMake configure failed')
    results = []
    for config in configs:
        r = run(['cmake', '--build', build_dir, '--config', config, '--target', 'TheiaMCR_tests'],
                stdout=subprocess.DEVNULL)
        if r.returncode != 0:
            sys.exit(f'build failed ({config})')
        exe = os.path.join(build_dir, config, 'TheiaMCR_tests.exe')
        junit = os.path.join(build_dir, f'junit-{label_prefix}-{config.lower()}.xml')
        r = run([exe, '--junit', junit], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        lines = r.stdout.splitlines()
        for line in lines:
            if 'FAIL' in line:
                print('   ', line)
        print('   ', lines[-1] if lines else '(no output)')
        results.append(junit)
    return results


def run_linux(fuzz_seconds):
    """Build the Docker image if needed and run tests/linux/run_linux_tests.sh.  Returns JUnit files."""
    out = os.path.join(ROOT, 'build-linux')
    os.makedirs(out, exist_ok=True)
    # remove the results of an earlier run (files only: folders made by Docker can be locked on Windows)
    for folder, _, files in os.walk(out):
        for name in files:
            try:
                os.remove(os.path.join(folder, name))
            except OSError:
                pass
    if run(['docker', 'version'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0:
        sys.exit('Docker is not running (start Docker Desktop)')
    r = run(['docker', 'build', '-q', '-t', LINUX_IMAGE, os.path.join(ROOT, 'tests', 'linux')],
            stdout=subprocess.DEVNULL)
    if r.returncode != 0:
        sys.exit('docker build failed')
    env = dict(os.environ, MSYS_NO_PATHCONV='1')
    run(['docker', 'run', '--rm', '-v', f'{ROOT}:/src:ro', '-v', f'{out}:/out', LINUX_IMAGE,
         'sh', '/src/tests/linux/run_linux_tests.sh', str(fuzz_seconds)], env=env)
    return [os.path.join(out, f) for f in sorted(os.listdir(out)) if f.startswith('junit-')]


def project_files():
    """The files git tracks or would add (no build folders or virtual environments)."""
    out = subprocess.run(['git', 'ls-files', '-co', '--exclude-standard'], cwd=ROOT, capture_output=True,
                         text=True).stdout.split('\n')
    return [f for f in out if f and os.path.exists(os.path.join(ROOT, f)) and '.venv/' not in f
            and not f.endswith('.lnk')]


def run_ssh(host, hardware_port, lens, unplug):
    """Copy the working copy to a Linux machine, build and run the tests there, and fetch the results."""
    out = os.path.join(ROOT, 'build-ssh')
    os.makedirs(out, exist_ok=True)
    for name in os.listdir(out):
        try:
            os.remove(os.path.join(out, name))
        except OSError:
            pass
    remote = 'TheiaMCR_C_test'
    ssh = ['ssh', '-o', 'BatchMode=yes', host]
    copy_to_ssh(host, remote)
    script = (f'rm -rf ~/{remote} && mkdir -p ~/{remote}/results && tar -xzf /tmp/theiamcr_c_src.tgz -C ~/{remote} && '
              f'cd ~/{remote} && SRC=$PWD OUT=$PWD/results WORK=$PWD/work RUN_NAME=linux-ssh '
              f'sh tests/linux/run_linux_tests.sh 0')
    run(ssh + [script])
    run(['scp', '-q', '-o', 'BatchMode=yes', f'{host}:{remote}/results/*.xml', f'{host}:{remote}/results/*.log', out])
    write_host_info(host)
    if hardware_port:
        run_ssh_hardware(host, hardware_port, lens, unplug, copy=False)
    return [os.path.join(out, f) for f in sorted(os.listdir(out)) if f.startswith('junit-')]


def write_host_info(host):
    out = os.path.join(ROOT, 'build-ssh')
    os.makedirs(out, exist_ok=True)
    host_info = subprocess.run(['ssh', '-o', 'BatchMode=yes', host,
                                'grep PRETTY_NAME /etc/os-release | cut -d= -f2 | tr -d \'"\''],
                               capture_output=True, text=True).stdout.strip()
    with open(os.path.join(out, 'host.txt'), 'w', encoding='utf-8') as f:
        f.write(f'{host_info}\n')


def copy_to_ssh(host, remote):
    import tarfile
    out = os.path.join(ROOT, 'build-ssh')
    os.makedirs(out, exist_ok=True)
    archive = os.path.join(out, 'src.tgz')
    with tarfile.open(archive, 'w:gz') as tar:
        for f in project_files():
            tar.add(os.path.join(ROOT, f), arcname=f)
    if run(['scp', '-q', '-o', 'BatchMode=yes', archive, f'{host}:/tmp/theiamcr_c_src.tgz']).returncode != 0:
        sys.exit(f'could not copy the files to {host} (SSH key login needed)')
    os.remove(archive)


def hardware_args(port, lens, unplug):
    return [port, lens] + (['--unplug'] if unplug else [])


def run_ssh_hardware(host, port, lens, unplug, copy=True):
    """Build and run the hardware check on the --ssh machine.  The output is shown as it runs (for --unplug)."""
    remote = 'TheiaMCR_C_test_hw' if copy else 'TheiaMCR_C_test'
    build = 'work/hw' if copy else 'work/gcc'
    if copy:          # --hardware-only: a separate copy, so the unit test results of the last run stay as they are
        copy_to_ssh(host, remote)
        write_host_info(host)
    prepare = (f'rm -rf ~/{remote} && mkdir -p ~/{remote} && tar -xzf /tmp/theiamcr_c_src.tgz -C ~/{remote} && '
               f'cmake -S ~/{remote} -B ~/{remote}/{build} -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON '
               f'-DBUILD_EXAMPLES=OFF > /dev/null && ' if copy else '')
    cmd = ' '.join(hardware_args(port, lens, unplug))
    hw = (f'{prepare}cmake --build ~/{remote}/{build} --target TheiaMCR_hardware_check -j4 > /dev/null 2>&1 && '
          f'stdbuf -oL ~/{remote}/{build}/TheiaMCR_hardware_check {cmd} 2>&1')
    print(f'--- hardware check on {host} {port}', flush=True)
    text = stream(['ssh', '-o', 'BatchMode=yes', host, hw])
    save_hardware_log(os.path.join(ROOT, 'build-ssh', 'hardware-linux-ssh.log'), host + ' ' + cmd, text)


def stream(cmd):
    """Run a command, show its output as it comes and return it."""
    p = subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         encoding='utf-8', errors='replace', bufsize=1)
    lines = []
    for line in p.stdout:
        print('   ', line.rstrip(), flush=True)
        lines.append(line)
    p.wait()
    return ''.join(lines)


def save_hardware_log(path, command, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(f'# TheiaMCR_hardware_check {command}\n{text}')


def run_local_hardware(port, lens, unplug):
    """Run the hardware check with a board on this computer (Windows: the Release build in build-tests)."""
    build = os.path.join(ROOT, 'build-tests')
    if not os.path.isdir(build):
        run(['cmake', '--preset', 'tests'], stdout=subprocess.DEVNULL)
    if run(['cmake', '--build', build, '--config', 'Release', '--target', 'TheiaMCR_hardware_check'],
           stdout=subprocess.DEVNULL).returncode != 0:
        sys.exit('hardware check build failed')
    exe = os.path.join(build, 'Release', 'TheiaMCR_hardware_check.exe')
    print(f'--- hardware check on this computer {port}', flush=True)
    text = stream([exe] + hardware_args(port, lens, unplug))
    save_hardware_log(os.path.join(build, 'hardware-windows.log'), ' '.join(hardware_args(port, lens, unplug)), text)


def read_hardware_logs():
    """Hardware check results: [(name, platform, log lines)]"""
    found = []
    for folder, name, platform in (('build-tests', 'hardware-windows.log', 'Windows'),
                                   ('build-ssh', 'hardware-linux-ssh.log', 'Linux')):
        path = os.path.join(ROOT, folder, name)
        if os.path.exists(path):
            text = open(path, encoding='utf-8', errors='replace').read()
            if platform == 'Linux' and os.path.exists(os.path.join(ROOT, 'build-ssh', 'host.txt')):
                platform += ' (' + open(os.path.join(ROOT, 'build-ssh', 'host.txt'), encoding='utf-8').read().strip() + ')'
            found.append((name, platform, text, datetime.datetime.fromtimestamp(os.path.getmtime(path))))
    return found


def existing_results():
    found = []
    for folder in ('build-tests', 'build-asan', 'build-linux', 'build-ssh'):
        path = os.path.join(ROOT, folder)
        if os.path.isdir(path):
            # only the result files this script writes (junit-windows-* / junit-linux-*)
            found += [os.path.join(path, f) for f in sorted(os.listdir(path))
                      if re.match(r'junit-(windows|linux)-.*\.xml$', f)]
    return found


# ---------------------------------------------------------------------------------------------- results
def read_junit(path):
    root = ET.parse(path).getroot()
    props = {p.get('name'): p.get('value') for p in root.iter('property')}
    tests = {}
    for case in root.iter('testcase'):
        key = (case.get('classname'), case.get('name'))
        status, message = 'passed', ''
        if case.find('failure') is not None:
            status, message = 'failed', case.find('failure').text or ''
        elif case.find('skipped') is not None:
            status, message = 'skipped', case.find('skipped').get('message', '')
        tests[key] = (status, message, float(case.get('time', 0)))
    name = os.path.splitext(os.path.basename(path))[0].replace('junit-', '')
    return {
        'name': name,
        'platform': props.get('platform', '?'),
        'build': props.get('build', '?'),
        'version': props.get('version', '?'),
        'time': float(root.get('time', 0)),
        'mtime': datetime.datetime.fromtimestamp(os.path.getmtime(path)),
        'tests': tests,
    }


def read_fuzz_log():
    path = os.path.join(ROOT, 'build-linux', 'fuzz.log')
    if not os.path.exists(path):
        return None
    text = open(path, encoding='utf-8', errors='replace').read()
    info = {'log': path}
    m = re.search(r'stat::number_of_executed_units:\s*(\d+)', text)
    info['executions'] = int(m.group(1)) if m else None
    m = re.search(r'Done (\d+) runs in (\d+) second', text)
    if m:
        info['executions'] = info['executions'] or int(m.group(1))
        info['seconds'] = int(m.group(2))
    cov = re.findall(r'cov: (\d+) ft: (\d+)', text)
    info['coverage'] = cov[-1] if cov else None
    m = re.search(r'fuzz exit code (\d+)', text)
    info['exit'] = int(m.group(1)) if m else None
    info['crash'] = bool(re.search(r'ERROR: (AddressSanitizer|libFuzzer|UndefinedBehaviorSanitizer)|runtime error', text))
    m = re.search(r'stat::peak_rss_mb:\s*(\d+)', text)
    info['rss'] = int(m.group(1)) if m else None
    return info


def write_report(runs, fuzz, out_dir, command, hardware=()):
    version = runs[0]['version'] if runs else library_version()
    today = datetime.date.today().isoformat()
    report_name = f'CRA-{REVISION_CODE}_{PRODUCT}_{version_for_filename(version)}_UnitTests_{today}.md'
    path = os.path.join(out_dir, report_name)

    all_keys = sorted({k for r in runs for k in r['tests']})
    total = sum(len(r['tests']) for r in runs)
    failed = sum(1 for r in runs for s in r['tests'].values() if s[0] == 'failed')
    skipped = sum(1 for r in runs for s in r['tests'].values() if s[0] == 'skipped')
    passed = total - failed - skipped
    fuzz_failed = bool(fuzz and (fuzz['crash'] or (fuzz['exit'] not in (0, None))))
    hw_results = []
    for name, platform, text, mtime in hardware:
        m = re.search(r'(\d+) passed, (\d+) failed', text)
        hw_results.append((name, platform, text, mtime, int(m.group(1)) if m else 0, int(m.group(2)) if m else 1))
    hw_failed = any(r[5] for r in hw_results)
    ok = failed == 0 and not fuzz_failed and not hw_failed and runs
    icon = {'passed': '✅', 'failed': '❌', 'skipped': '⏭️', None: '—'}

    L = []
    L.append(f'# {PRODUCT} Test Report\n')
    problems = ([f'{failed} test results failed'] if failed else []) + \
               (['fuzzing found a problem'] if fuzz_failed else []) + \
               ([f'hardware check failed ({", ".join(r[1] for r in hw_results if r[5])})'] if hw_failed else [])
    L.append('## ✅ ALL TESTS PASSED\n' if ok else '## ⚠️ ' + '; '.join(problems or ['no test results']) + '\n')
    L.append('## 📊 Executive Summary\n')
    L.append(f'- **Report Name**: `{report_name}`')
    L.append(f'- **Date**: {datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")}')
    L.append(f'- **Product**: {PRODUCT} (C++ / C library for the Theia MCR motor control board)')
    L.append(f'- **Revision**: {REVISION_CODE}')
    L.append(f'- **MCR C++ Version**: {version}')
    L.append(f'- **Source**: git commit {git_state()}')
    L.append(f'- **Test Runs**: {len(runs)} build configurations ({", ".join(sorted({r["platform"] for r in runs}))})')
    partial = [k for k in all_keys if any(k not in r['tests'] for r in runs)]
    L.append(f'- **Test Cases**: {len(all_keys)} in {len({k[0] for k in all_keys})} categories'
             + (f' ({len(partial)} run on one platform only: '
                + ', '.join(f'`{k[0]}.{k[1]}`' for k in partial) + ')' if partial else ''))
    L.append(f'- **Total Test Results**: {total}')
    L.append(f'- **Passed**: {passed} ✅')
    L.append(f'- **Failed**: {failed} ❌')
    L.append(f'- **Skipped**: {skipped} ⏭️ (see Skipped Tests)')
    rate = 100.0 * passed / (total - skipped) if total - skipped else 0
    L.append(f'- **Pass Rate**: {rate:.1f}% (of the tests that ran)')
    L.append(f'- **Runtime**: {sum(r["time"] for r in runs):.1f} seconds (all runs)')
    if fuzz:
        L.append(f'- **Fuzzing**: libFuzzer, {fuzz.get("seconds", "?")} s, '
                 f'{fuzz["executions"] if fuzz["executions"] is not None else "?"} inputs, '
                 + ('no crash or sanitizer report ✅' if not fuzz_failed else 'problem found ❌'))
    L.append('- **Unit tests**: no hardware needed: every test uses a byte-level mock MCR board '
             '(tests/cpp/MockMCRBoard.h); the Linux serial port tests use a pseudo terminal')
    for name, platform, text, mtime, hp, hf in hw_results:
        L.append(f'- **Hardware check ({platform})**: {hp} passed, {hf} failed ' + ('✅' if hf == 0 else '❌'))
    L.append('')

    L.append('## 🧰 Test Runs\n')
    L.append('| Run | Platform | Compiler, build | Tests | Passed | Failed | Skipped | Time (s) | Run at |')
    L.append('|-----|----------|-----------------|-------|--------|--------|---------|----------|--------|')
    for r in runs:
        st = [s[0] for s in r['tests'].values()]
        L.append(f'| {r["name"]} | {r["platform"]} | {r["build"]} | {len(st)} | {st.count("passed")} | '
                 f'{st.count("failed")} | {st.count("skipped")} | {r["time"]:.1f} | {r["mtime"]:%Y-%m-%d %H:%M} |')
    L.append('')
    L.append('Build hardening flags (all runs): MSVC `/GS /sdl /guard:cf`, `/DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA '
             '/CETCOMPAT`; GCC/Clang `-fstack-protector-strong -fstack-clash-protection -fcf-protection=full`, '
             '`-D_FORTIFY_SOURCE=3` (Release), `-z relro -z now -z noexecstack`.  Sanitizer runs: AddressSanitizer '
             '(+ UndefinedBehaviorSanitizer and LeakSanitizer on Linux).  MSVC Debug runs use the checked STL '
             'iterators.\n')

    L.append('## 🛡️ CRA Requirement Coverage\n')
    L.append('| Requirement | Category | What is tested | Tests | Result |')
    L.append('|-------------|----------|----------------|-------|--------|')
    for cat, (req, title, what) in CATEGORIES.items():
        keys = [k for k in all_keys if k[0] == cat]
        if not keys:
            continue
        states = [r['tests'].get(k, (None,))[0] for r in runs for k in keys]
        res = '❌' if 'failed' in states else '✅'
        L.append(f'| {req} | {title} (`{cat}`) | {what} | {len(keys)} | {res} |')
    if fuzz:
        L.append(f'| SW-03 | libFuzzer board reply fuzzing | coverage-guided fuzzing of the reply parsing with '
                 f'AddressSanitizer + UBSan | 1 run | {"❌" if fuzz_failed else "✅"} |')
    extra = sorted({k[0] for k in all_keys} - set(CATEGORIES))
    for cat in extra:
        L.append(f'| — | `{cat}` | | {len([k for k in all_keys if k[0] == cat])} | |')
    L.append('')

    if fuzz:
        L.append('## 🔀 Fuzzing (libFuzzer)\n')
        L.append('- **Target**: `tests/fuzz/fuzz_mcr_replies.cpp` → `tests/cpp/FuzzTarget.h` (the fuzz input chooses '
                 'the API calls and supplies every board reply byte)')
        L.append('- **Build**: clang, `-fsanitize=fuzzer,address,undefined`, Linux (Docker)')
        L.append(f'- **Run time**: {fuzz.get("seconds", "?")} s')
        L.append(f'- **Inputs executed**: {fuzz["executions"] if fuzz["executions"] is not None else "?"}')
        if fuzz['coverage']:
            L.append(f'- **Coverage**: {fuzz["coverage"][0]} edges, {fuzz["coverage"][1]} features')
        if fuzz['rss']:
            L.append(f'- **Peak memory**: {fuzz["rss"]} MB')
        L.append(f'- **Result**: ' + ('no crash, hang, memory error or undefined behaviour found ✅' if not fuzz_failed
                                      else 'problem found ❌ (see build-linux/fuzz.log and build-linux/fuzz-artifacts)'))
        L.append('')

    if hw_results:
        L.append('## 🔌 Hardware Checks (real MCR board)\n')
        L.append('`tests/cpp/hardware_check.cpp` runs the library with a real MCR board: board identification, a refused '
                 'second connection to the same port, firmware / serial number / motor setup reads, homing, moves with '
                 'the 74 00 0D reply check, IRC switching, rejected inputs and repeated queries.  Nothing is written to '
                 'the board EEPROM.\n')
        for name, platform, text, mtime, hp, hf in hw_results:
            L.append(f'### {platform} ({mtime:%Y-%m-%d %H:%M})\n')
            lines = [ln for ln in text.splitlines() if ' TheiaMCR: ' not in ln]
            L.append('```\n' + '\n'.join(lines).strip() + '\n```\n')

    failures = [(r['name'], k, r['tests'][k][1]) for r in runs for k in all_keys
                if r['tests'].get(k, ('',))[0] == 'failed']
    if failures:
        L.append('## ❌ Failed Tests\n')
        for run_name, k, msg in failures:
            L.append(f'### `{k[0]}.{k[1]}` ({run_name})\n')
            L.append('```\n' + msg.strip() + '\n```\n')
    else:
        L.append('## ✅ No Bugs Detected\n')
        L.append('All tests passed in every build configuration.\n')

    skips = [(r['name'], k, r['tests'][k][1]) for r in runs for k in all_keys
             if r['tests'].get(k, ('',))[0] == 'skipped']
    if skips:
        L.append('## ⏭️ Skipped Tests\n')
        L.append('| Run | Test | Reason |')
        L.append('|-----|------|--------|')
        for run_name, k, msg in skips:
            L.append(f'| {run_name} | `{k[0]}.{k[1]}` | {msg} |')
        L.append('')

    L.append('## 🧪 Tests Executed\n')
    L.append('Result of each test in each run: ' + ', '.join(f'**{i + 1}** = {r["name"]}' for i, r in enumerate(runs))
             + '.\n')
    for cat in list(CATEGORIES) + extra:
        keys = [k for k in all_keys if k[0] == cat]
        if not keys:
            continue
        req = CATEGORIES.get(cat, ('',))[0]
        L.append(f'### {cat}' + (f' ({req})' if req else '') + '\n')
        L.append('| Test | ' + ' | '.join(str(i + 1) for i in range(len(runs))) + ' |')
        L.append('|------|' + '|'.join('---' for _ in runs) + '|')
        for k in keys:
            L.append(f'| `{k[1]}` | ' + ' | '.join(icon[r['tests'].get(k, (None,))[0]] for r in runs) + ' |')
        L.append('')

    L.append('## ℹ️ Python TheiaMCR Tests Without a C++ Equivalent\n')
    L.append('| Python test | Reason |')
    L.append('|-------------|--------|')
    for test, reason in NOT_APPLICABLE:
        L.append(f'| {test} | {reason} |')
    L.append('')

    L.append('---\n')
    L.append(f'**Report Generated**: {datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")}\n')
    L.append(f'**MCR C++ Version**: {version}\n')
    L.append(f'**Test Command**: `{command}`')

    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(L) + '\n')
    return path, ok


def main():
    parser = argparse.ArgumentParser(description='Run the TheiaMCR_C unit tests and write the CRA test report.')
    parser.add_argument('--asan', action='store_true', help='also run the Windows AddressSanitizer build')
    parser.add_argument('--linux', action='store_true', help='also run the Linux builds and libFuzzer in Docker')
    parser.add_argument('--fuzz-seconds', type=int, default=300, help='libFuzzer run time for --linux (s)')
    parser.add_argument('--ssh', metavar='USER@HOST', help='also run the Linux builds on this machine over SSH')
    parser.add_argument('--hardware', metavar='PORT', help='run the hardware check with a board on this computer')
    parser.add_argument('--ssh-hardware', metavar='PORT', help='run the hardware check on the --ssh machine')
    parser.add_argument('--lens', default='TL1250', choices=['TL1250', 'TL410'], help='lens for the hardware checks')
    parser.add_argument('--unplug', action='store_true', help='hardware checks also test unplugging the USB cable')
    parser.add_argument('--hardware-only', action='store_true',
                        help='run only the hardware checks named and keep every other result of the last run')
    parser.add_argument('--no-windows', action='store_true',
                        help='do not run the Windows builds again; use their results from the last run')
    parser.add_argument('--report-only', action='store_true', help='only write the report from existing results')
    parser.add_argument('--out', default=os.path.join(ROOT, 'tests'), help='report folder')
    parser.add_argument('--command', help=argparse.SUPPRESS)   # test command shown in a --report-only report
    args = parser.parse_args()

    if args.ssh_hardware:     # Git Bash turns /dev/ttyUSB0 into C:/Program Files/Git/dev/ttyUSB0: undo that
        m = re.match(r'^[A-Za-z]:[/\\].*?([/\\]dev[/\\].*)$', args.ssh_hardware)
        if m:
            args.ssh_hardware = m.group(1).replace('\\', '/')
    if args.ssh_hardware and not args.ssh:
        parser.error('--ssh-hardware needs --ssh USER@HOST')
    last_command = os.path.join(ROOT, 'build-tests', 'last-command.txt')
    if args.report_only:
        junit_files = existing_results()
    elif args.hardware_only:
        if not (args.hardware or args.ssh_hardware):
            parser.error('--hardware-only needs --hardware PORT and/or --ssh-hardware PORT')
        junit_files = existing_results()
        if args.ssh_hardware:
            run_ssh_hardware(args.ssh, args.ssh_hardware, args.lens, args.unplug)
        if args.hardware:
            run_local_hardware(args.hardware, args.lens, args.unplug)
    else:
        junit_files = []
        if args.no_windows:
            junit_files += [f for f in existing_results()
                            if os.path.basename(os.path.dirname(f)) in ('build-tests', 'build-asan')]
        elif sys.platform == 'win32':
            for stale in ('build-asan', 'build-linux', 'build-ssh'):     # results of an earlier run are not mixed in
                for f in existing_results():
                    if os.path.basename(os.path.dirname(f)) == stale:
                        os.remove(f)
            junit_files += run_windows(os.path.join(ROOT, 'build-tests'), ['Debug', 'Release'], [], 'windows-msvc')
            if args.asan:
                junit_files += run_windows(os.path.join(ROOT, 'build-asan'), ['Debug'],
                                           ['-DTHEIAMCR_SANITIZE=ON'], 'windows-msvc-asan')
        if args.linux:
            junit_files += run_linux(args.fuzz_seconds)
        if args.ssh:
            junit_files += run_ssh(args.ssh, args.ssh_hardware, args.lens, args.unplug)
        else:
            stale = os.path.join(ROOT, 'build-ssh', 'hardware-linux-ssh.log')
            if os.path.exists(stale):
                os.remove(stale)
        if args.hardware:
            run_local_hardware(args.hardware, args.lens, args.unplug)
        else:
            stale = os.path.join(ROOT, 'build-tests', 'hardware-windows.log')
            if os.path.exists(stale):
                os.remove(stale)

    runs = [read_junit(f) for f in junit_files if os.path.exists(f)]
    if not runs:
        sys.exit('no test results found')
    fuzz = read_fuzz_log() if (args.linux or args.report_only or args.hardware_only) else None
    argv = [args.ssh_hardware if re.match(r'^[A-Za-z]:[/\\].*[/\\]dev[/\\]', a) else a for a in sys.argv[1:]]
    command = args.command or 'python tests/run_all_tests.py ' + ' '.join(argv)
    if args.hardware_only and os.path.exists(last_command):     # the report shows every command since the full run
        command = open(last_command, encoding='utf-8').read().strip() + '` then `' + command
        with open(last_command, 'w', encoding='utf-8') as f:
            f.write(command)
    elif not args.report_only:
        os.makedirs(os.path.dirname(last_command), exist_ok=True)
        with open(last_command, 'w', encoding='utf-8') as f:
            f.write(command)
    path, ok = write_report(runs, fuzz, args.out, command.strip(), read_hardware_logs())
    print(f'\nReport: {path}')
    print('ALL TESTS PASSED' if ok else 'SOME TESTS FAILED')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
