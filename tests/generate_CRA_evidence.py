"""
CRA release evidence for TheiaMCR_C.  Run it after the GitHub release is published (scripts/sign_release.ps1) and
the CRA Security Evidence Report workflow has finished, from a copy checked out at the release tag:

    git fetch --tags
    git checkout v<VERSION>
    python tests/generate_CRA_evidence.py --asan --linux --hardware COM10 --ssh theia@mint-linux-machine --out "<evidence folder>"
    git checkout main

1. Checks the GitHub token, that the GitHub release for this version (MCR_REVISION in include/TheiaMCR.h,
   e.g. v.3.5.3 -> release v3.5.3) exists, and that this copy is exactly the released code (at the release tag's
   commit, no uncommitted changes).  It stops here with a message if any check fails, before the tests run.
2. Runs the tests (the same options as run_all_tests.py) and writes the CRA-TR-003 test report
   CRA-TR-003_TheiaMCR_C_<version>_UnitTests_<date>.md.
3. Collects the repository controls evidence folder CRA-GHS-003_TheiaMCR_C_<tag>_RepoControls_<date>
   (.github/scripts/collect_repo_controls.py).
4. Attaches the test report to the GitHub release (replacing a file with the same name), if all tests passed.

Moving one board between the computers: run the full command with the board on one computer (ex. --hardware COM10),
then move the board and run it again with --hardware-only (ex. --hardware-only --ssh theia@mint-linux-machine
--ssh-hardware /dev/ttyUSB0).  The report then has both hardware checks.  --report-only writes the report from the
results of the last run.  --hardware-only, --report-only and --no-windows only use results of an earlier
generate_CRA_evidence.py run of the same release commit (not of a run_all_tests.py run).

Needs a GitHub token (classic, scopes repo and read:user): see "Repository controls check and the GitHub token" in
tests/README.md.  For testing during development use run_all_tests.py instead (no files written).
Returns 0 only if all tests passed, the repository controls have no FAIL and the report was attached.
"""

import argparse
import datetime
import os
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request

from run_all_tests import (ROOT, PRODUCT, add_test_options, check_test_options, command_line, existing_results,
                           git_state, library_version, read_results, read_run_record, run_tests, test_status,
                           version_for_filename)

sys.path.insert(0, os.path.join(ROOT, '.github', 'scripts'))
import collect_repo_controls as repo_controls     # noqa: E402

REPOSITORY = 'cliquot22/TheiaMCR_C'
# collect_repo_controls.py is copied unchanged from TheiaMCR: point its token help to this repository's README
repo_controls.TOKEN_HELP = ('Create a new classic token (scopes repo and read:user) as described in tests/README.md, '
                            '"Repository controls check and the GitHub token".')
REVISION_CODE = 'TR-003'


def git(*args):
    """Run a git command in the project folder and return its output."""
    return subprocess.run(['git', *args], cwd=ROOT, capture_output=True, text=True).stdout.rstrip()


def evidence_checks(gh):
    """
    Checks before the evidence run, so it stops at once instead of after the tests.
    ### return:
    [(release tag, release data, HEAD commit) | exits with a message]
    """
    problem = repo_controls.tokenProblem(gh)
    if problem:
        sys.exit(f'The CRA evidence needs a working GitHub token.  {problem}')

    tag = version_for_filename(library_version())                      # 'v.3.5.3' -> 'v3.5.3' (release.yml tag)
    status, release = gh.get(f'/repos/{REPOSITORY}/releases/tags/{tag}')
    if status == 404:
        sys.exit(f'Release {tag} not found on GitHub (or it is still a draft).  Publish the release with '
                 f'scripts/sign_release.ps1 first, then make the evidence (tests/README.md, release steps).')
    if status != 200:
        sys.exit(f'Release {tag} could not be read ({status} {release.get("message")}).')

    # the evidence must come from the released code: this copy must be at the tag's commit, with no changes
    status, ref = gh.get(f'/repos/{REPOSITORY}/git/ref/tags/{tag}')
    if status != 200:
        sys.exit(f'Tag {tag} could not be read ({status} {ref.get("message")}).')
    tag_commit = ref['object']['sha']
    if ref['object']['type'] == 'tag':                                  # annotated tag: follow it to the commit
        tag_commit = gh.get(f'/repos/{REPOSITORY}/git/tags/{tag_commit}')[1]['object']['sha']
    head = git('rev-parse', 'HEAD')
    if head != tag_commit:
        sys.exit(f'This copy is at commit {head[:7]}, but release {tag} is commit {tag_commit[:7]}.  '
                 f'Check out the released code first: git fetch --tags, then git checkout {tag}')
    changes = git('status', '--porcelain')
    if changes:
        sys.exit(f'This copy has uncommitted changes, so it is not exactly the released code:\n{changes}\n'
                 f'Commit or stash them first.')
    return tag, release, head


def check_kept_results(args, head):
    """--report-only, --hardware-only and --no-windows use results of the last run: it must be an evidence run of
    this commit (a run_all_tests.py run or a run of other code is not evidence for the release)."""
    if not (args.report_only or args.hardware_only or args.no_windows):
        return
    record = read_run_record()
    if record.get('evidence_commit') != head or not existing_results():
        option = '--report-only' if args.report_only else '--hardware-only' if args.hardware_only else '--no-windows'
        sys.exit(f'{option} uses the results of the last run, but they are not from a generate_CRA_evidence.py run '
                 f'of this commit ({head[:7]}).  Run generate_CRA_evidence.py without {option} first.')


def attach_to_release(gh, release, path):
    """Attach the file to the GitHub release (replacing a file with the same name).  Return True if it worked."""
    name = os.path.basename(path)
    headers = {'Authorization': f'Bearer {gh.token}', 'Accept': 'application/vnd.github+json',
               'X-GitHub-Api-Version': '2022-11-28', 'User-Agent': 'TheiaMCR_C-evidence'}
    try:
        for asset in release.get('assets', []):
            if asset['name'] == name:
                urllib.request.urlopen(urllib.request.Request(asset['url'], method='DELETE', headers=headers), timeout=30)
        upload_url = release['upload_url'].split('{')[0] + '?name=' + urllib.parse.quote(name)
        with open(path, 'rb') as f:
            data = f.read()
        request = urllib.request.Request(upload_url, data=data, method='POST',
                                         headers={**headers, 'Content-Type': 'text/markdown'})
        with urllib.request.urlopen(request, timeout=60) as response:
            return response.status == 201
    except (urllib.error.HTTPError, urllib.error.URLError) as e:
        print(f'Could not attach {name} to the release ({getattr(e, "code", "")} {getattr(e, "reason", e)})')
        return False


def generate_evidence(args):
    """Checks, tests, test report, repository controls, and the test report attached to the release."""
    gh = repo_controls.GitHub(repo_controls.findToken())
    tag, release, head = evidence_checks(gh)
    check_kept_results(args, head)
    print(f'CRA evidence for release {tag}: token OK, release found, this copy is the released code.\n')

    command = command_line('generate_CRA_evidence.py', args)
    if args.report_only:
        junit_files = existing_results()
    else:
        junit_files = run_tests(args, command, evidence_commit=head)
    record = read_run_record()
    runs, fuzz, hardware = read_results(junit_files, args.linux or args.report_only or args.hardware_only)
    commands = record.get('commands') or [command]
    report, ok = write_report(runs, fuzz, args.out, '` then `'.join(c.strip() for c in commands), hardware)
    print(f'\nReport: {report}')
    print('ALL TESTS PASSED' if ok else 'SOME TESTS FAILED: ' + '; '.join(test_status(runs, fuzz, hardware)['problems']))

    print('\n' + '=' * 70 + '\nREPOSITORY CONTROLS\n' + '=' * 70)
    controls = repo_controls.checkRepository(gh, REPOSITORY, tag, args.out)

    attached = False
    if ok:
        attached = attach_to_release(gh, release, report)
        print(f'Test report {"attached to" if attached else "NOT attached to"} release {tag}: {release["html_url"]}')
    else:
        print(f'Some tests failed: the test report was not attached to release {tag}.')

    print('=' * 70 + '\nCRA EVIDENCE SUMMARY\n' + '=' * 70)
    print(f'Unit tests          : {"PASS" if ok else "FAIL"} ({report})')
    print(f'Repository controls : {controls} (SUMMARY.md in the CRA-GHS-003 folder in {args.out})')
    print(f'Report on release   : {"yes" if attached else "no"}')
    if controls == 'INCOMPLETE':
        print('Still needed: the items in the "Still needed" list of the repository controls SUMMARY.md.')
    return 0 if ok and controls != 'FAIL' and attached else 1


# ---------------------------------------------------------------------------------------------- report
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


def write_report(runs, fuzz, out_dir, command, hardware=()):
    version = runs[0]['version'] if runs else library_version()
    today = datetime.date.today().isoformat()
    report_name = f'CRA-{REVISION_CODE}_{PRODUCT}_{version_for_filename(version)}_UnitTests_{today}.md'
    path = os.path.join(out_dir, report_name)

    all_keys = sorted({k for r in runs for k in r['tests']})
    st = test_status(runs, fuzz, hardware)
    total, failed, skipped, passed = st['total'], st['failed'], st['skipped'], st['passed']
    fuzz_failed, hw_results, ok, problems = st['fuzz_failed'], st['hw_results'], st['ok'], st['problems']
    icon = {'passed': '✅', 'failed': '❌', 'skipped': '⏭️', None: '—'}

    L = []
    L.append(f'# {PRODUCT} Test Report\n')
    L.append('## ✅ ALL TESTS PASSED\n' if ok else '## ⚠️ ' + '; '.join(problems) + '\n')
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
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    add_test_options(parser)
    parser.add_argument('--report-only', action='store_true',
                        help='only write the report (and the rest of the evidence) from the results of the last '
                             'evidence run')
    parser.add_argument('--out', default=os.path.join(ROOT, 'tests'),
                        help='folder for the evidence files (default: the tests folder)')
    args = parser.parse_args()
    check_test_options(parser, args)
    if args.report_only and args.hardware_only:
        parser.error('use --report-only or --hardware-only, not both')
    args.out = os.path.abspath(args.out)
    os.makedirs(args.out, exist_ok=True)
    if hasattr(sys.stdout, 'reconfigure'):              # the report has non-ASCII characters (Windows console)
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    return generate_evidence(args)


if __name__ == '__main__':
    sys.exit(main())
