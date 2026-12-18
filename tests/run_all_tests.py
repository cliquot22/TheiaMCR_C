"""
Run the TheiaMCR_C unit tests (testing only: no report is written).

The tests use a mock MCR board, so no hardware is needed.  Each build configuration runs the full test
program (TheiaMCR_tests); the results (JUnit XML and logs) stay in the build folders (build-tests, build-asan,
build-linux, build-ssh) and the script prints a summary.  The CRA test report (CRA-TR-003) is written after a
release by tests/generate_CRA_evidence.py, which takes the same test options.

Usage (from the repository folder):
    python tests/run_all_tests.py                    Windows Debug + Release
    python tests/run_all_tests.py --asan             + Windows AddressSanitizer build
    python tests/run_all_tests.py --asan --linux     + Linux GCC, GCC ASan/UBSan and libFuzzer (Docker)
    python tests/run_all_tests.py --asan --linux --hardware COM10 --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
                                                     everything, with real MCR boards on Windows and Linux
    python tests/run_all_tests.py --hardware-only --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
                                                     only the Linux hardware check (ex. after moving the board),
                                                     added to the results of the last run

Options:
    --asan                also run the Windows AddressSanitizer build
    --linux               run the Linux builds in Docker (needs Docker Desktop running)
    --ssh USER@HOST       run the Linux builds on a Linux machine over SSH (needs cmake and g++ there; key login)
    --hardware PORT       run the hardware check with a real MCR board on this computer (ex. COM10)
    --ssh-hardware PORT   run the hardware check on the --ssh machine (ex. /dev/ttyUSB0)
    --lens TYPE           lens for the hardware checks: TL1250 (default) or TL410
    --unplug              hardware checks also test a lost USB connection (unplug and reconnect the cable when asked)
    --hardware-only       run only the hardware checks named; keep every other result of the last run
    --fuzz-seconds N      libFuzzer run time for --linux (default 300, 0 = no fuzzing)
    --no-windows          keep the Windows results of the last run (e.g. to repeat only --linux)

The script returns 0 if every test passed, 1 otherwise.
"""
import argparse
import datetime
import json
import os
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PRODUCT = 'TheiaMCR_C'
LINUX_IMAGE = 'theiamcr-c-tests'
# the command(s) that made the current results, and the commit they were made from for the CRA evidence
# (generate_CRA_evidence.py --report-only / --hardware-only only use results of an evidence run of the same commit)
RUN_RECORD = os.path.join(ROOT, 'build-tests', 'last-run.json')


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


# ---------------------------------------------------------------------------------------------- options and runs
def add_test_options(parser):
    """The test options (shared with generate_CRA_evidence.py)."""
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


def check_test_options(parser, args):
    if args.ssh_hardware:     # Git Bash turns /dev/ttyUSB0 into C:/Program Files/Git/dev/ttyUSB0: undo that
        m = re.match(r'^[A-Za-z]:[/\\].*?([/\\]dev[/\\].*)$', args.ssh_hardware)
        if m:
            args.ssh_hardware = m.group(1).replace('\\', '/')
    if args.ssh_hardware and not args.ssh:
        parser.error('--ssh-hardware needs --ssh USER@HOST')
    if args.hardware_only and not (args.hardware or args.ssh_hardware):
        parser.error('--hardware-only needs --hardware PORT and/or --ssh-hardware PORT')


def command_line(script, args):
    """The command as typed (with the Git Bash path change undone), for the report."""
    argv = [args.ssh_hardware if re.match(r'^[A-Za-z]:[/\\].*[/\\]dev[/\\]', a) else a for a in sys.argv[1:]]
    return ' '.join(['python', f'tests/{script}'] + argv)


def read_run_record():
    try:
        with open(RUN_RECORD, encoding='utf-8') as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def write_run_record(record):
    os.makedirs(os.path.dirname(RUN_RECORD), exist_ok=True)
    with open(RUN_RECORD, 'w', encoding='utf-8') as f:
        json.dump(record, f, indent=2)


def run_tests(args, command, evidence_commit=None):
    """
    Run the tests the options ask for.  Return the JUnit result files (with the kept results of the last run for
    --hardware-only / --no-windows).  evidence_commit: the commit of a CRA evidence run (generate_CRA_evidence.py);
    None for a test run, which marks the results as not usable for the evidence.
    """
    record = read_run_record()
    if args.hardware_only:
        junit_files = existing_results()
        if args.ssh_hardware:
            run_ssh_hardware(args.ssh, args.ssh_hardware, args.lens, args.unplug)
        if args.hardware:
            run_local_hardware(args.hardware, args.lens, args.unplug)
        # the report shows every command since the full run
        commands = record.get('commands', []) + [command]
        same = evidence_commit and record.get('evidence_commit') == evidence_commit
        write_run_record({'commands': commands, 'evidence_commit': evidence_commit if same else None})
        return junit_files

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
    same = evidence_commit and record.get('evidence_commit') == evidence_commit
    write_run_record({'commands': [command],
                      'evidence_commit': evidence_commit if (not args.no_windows or same) else None})
    return junit_files


def read_results(junit_files, with_fuzz):
    """(runs, fuzz log info or None, hardware logs) of the result files."""
    runs = [read_junit(f) for f in junit_files if os.path.exists(f)]
    if not runs:
        sys.exit('no test results found')
    return runs, (read_fuzz_log() if with_fuzz else None), read_hardware_logs()


def test_status(runs, fuzz, hardware):
    """Count the results.  Returns a dict; 'ok' is True only if every test, the fuzzing and the hardware checks passed."""
    total = sum(len(r['tests']) for r in runs)
    failed = sum(1 for r in runs for s in r['tests'].values() if s[0] == 'failed')
    skipped = sum(1 for r in runs for s in r['tests'].values() if s[0] == 'skipped')
    fuzz_failed = bool(fuzz and (fuzz['crash'] or (fuzz['exit'] not in (0, None))))
    hw_results = []
    for name, platform, text, mtime in hardware:
        m = re.search(r'(\d+) passed, (\d+) failed', text)
        hw_results.append((name, platform, text, mtime, int(m.group(1)) if m else 0, int(m.group(2)) if m else 1))
    hw_failed = any(r[5] for r in hw_results)
    problems = ([f'{failed} test results failed'] if failed else []) + \
               (['fuzzing found a problem'] if fuzz_failed else []) + \
               ([f'hardware check failed ({", ".join(r[1] for r in hw_results if r[5])})'] if hw_failed else [])
    return {'total': total, 'failed': failed, 'skipped': skipped, 'passed': total - failed - skipped,
            'fuzz_failed': fuzz_failed, 'hw_results': hw_results, 'hw_failed': hw_failed,
            'ok': bool(runs) and not problems, 'problems': problems or ([] if runs else ['no test results'])}


def print_summary(runs, fuzz, status):
    print('\n' + '=' * 70 + '\nTEST SUMMARY\n' + '=' * 70)
    for r in runs:
        st = [s[0] for s in r['tests'].values()]
        print(f'{r["name"]:32} {r["platform"]:8} {len(st):4} tests  {st.count("passed"):4} passed  '
              f'{st.count("failed"):3} failed  {st.count("skipped"):3} skipped')
    if fuzz:
        print(f'libFuzzer: {fuzz.get("seconds", "?")} s, {fuzz["executions"]} inputs, '
              + ('problem found' if status['fuzz_failed'] else 'no crash or sanitizer report'))
    for name, platform, text, mtime, hp, hf in status['hw_results']:
        print(f'hardware check ({platform}): {hp} passed, {hf} failed')
    print(f'Total: {status["total"]} results, {status["passed"]} passed, {status["failed"]} failed, '
          f'{status["skipped"]} skipped')
    print('ALL TESTS PASSED' if status['ok'] else 'SOME TESTS FAILED: ' + '; '.join(status['problems']))


def main():
    parser = argparse.ArgumentParser(description='Run the TheiaMCR_C unit tests (no report is written; the CRA test '
                                                 'report is made after a release by generate_CRA_evidence.py).')
    add_test_options(parser)
    args = parser.parse_args()
    check_test_options(parser, args)
    junit_files = run_tests(args, command_line('run_all_tests.py', args))
    runs, fuzz, hardware = read_results(junit_files, args.linux or args.hardware_only)
    status = test_status(runs, fuzz, hardware)
    print_summary(runs, fuzz, status)
    return 0 if status['ok'] else 1


if __name__ == '__main__':
    sys.exit(main())
