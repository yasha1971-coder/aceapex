#!/usr/bin/env python3
"""C4-only H23-S0 complete bsc bytes and reversible preprocessing; no timers."""
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import tarfile

PIECES = ('d2_text_en', 'd2_text_src', 'd2_x86', 'd2_table_sdf',
          'd2_table_db', 'd2_image', 'd2_xml')
FILTERS = ('plain', 'e8e9', 'dict')
SILESIA_N = 211947520
SILESIA_SHA = 'a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2'
KNOWN_BYTES = 50266774


def need(condition, reason):
    if not condition:
        raise ValueError(reason)


def sha(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(4 * 1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def record(path):
    need(path.is_file() and not path.is_symlink(), 'regular saved file required')
    return dict(bytes=path.stat().st_size, sha256=sha(path))


def metadata():
    cpuinfo = Path('/proc/cpuinfo').read_text()
    return dict(hostname=platform.node(), kernel=platform.release(),
                cpu=next(line.split(':', 1)[1].strip() for line in cpuinfo.splitlines()
                         if line.startswith('model name')), affinity=sorted(os.sched_getaffinity(0)),
                logical_cpus=os.cpu_count(), cpuinfo_sha256=hashlib.sha256(cpuinfo.encode()).hexdigest())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source-sha', required=True)
    args = parser.parse_args()
    need(re.fullmatch('[0-9a-f]{40}', args.source_sha) is not None, 'full source SHA required')
    need(platform.node() != 'ace-core' and os.name == 'posix', 'cloud-only probe')
    os.sched_setaffinity(0, {0})
    root = Path('/work/crown2')
    source = root / 'source/research/crown2-bwt'
    inputs = root / 'inputs'
    logs = root / 'evidence'
    logs.mkdir(exist_ok=False)
    build = root / 'build'
    prepared = root / 'prepared'
    manifest = json.loads((root / 'input-manifest.json').read_text())
    lock = json.loads((source / 'LOCK.json').read_text())
    commands = []
    result = dict(schema='crown2-h23-s0-cloud-v1', source_sha=args.source_sha,
                  calibration_commit=manifest.get('calibration_commit'),
                  utc_start=dt.datetime.now(dt.timezone.utc).isoformat(),
                  cloud_host_start=metadata(), status='STARTED', method_gate='PENDING',
                  stage='h23-s0', phase='INPUTS', no_speed_measurements=True,
                  own_archive_candidates_run=False, inputs={}, pieces=[])

    def run(label, argv, timeout=1200):
        try:
            completed = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
        except subprocess.TimeoutExpired as error:
            stdout, stderr = error.stdout or b'', error.stderr or b''
            (logs / (label + '.stdout')).write_bytes(stdout)
            (logs / (label + '.stderr')).write_bytes(stderr)
            commands.append(dict(label=label, argv=[str(v) for v in argv], returncode=None,
                                 status='TIMEOUT', timeout_seconds=timeout,
                                 stdout_sha256=hashlib.sha256(stdout).hexdigest(),
                                 stderr_sha256=hashlib.sha256(stderr).hexdigest()))
            raise
        (logs / (label + '.stdout')).write_bytes(completed.stdout)
        (logs / (label + '.stderr')).write_bytes(completed.stderr)
        commands.append(dict(label=label, argv=[str(v) for v in argv], returncode=completed.returncode,
                             stdout_sha256=hashlib.sha256(completed.stdout).hexdigest(),
                             stderr_sha256=hashlib.sha256(completed.stderr).hexdigest()))
        need(completed.returncode == 0, 'command failed: ' + label)
        return completed.stdout

    try:
        need(manifest['source_sha'] == args.source_sha and manifest['stage'] == 'h23-s0', 'source/stage differs')
        need(re.fullmatch('[0-9a-f]{40}', manifest['calibration_commit']) is not None, 'registration required')
        need(manifest['source_archive_sha256'] == sha(root / 'source.tar'), 'source transport SHA differs')
        need('H23-S0 preregistration' in (source / 'CALIBRATION.md').read_text(), 'registration text absent')
        expected = dict(lock['selection_set']['inputs'])
        expected['reference_silesia'] = dict(bytes=SILESIA_N, sha256=SILESIA_SHA)
        need(manifest['inputs'] == expected and set(p.name for p in inputs.iterdir()) == set(expected),
             'frozen input manifest/set differs')
        for name, rec in expected.items():
            need(record(inputs / name) == rec, 'frozen input bytes differ: ' + name)
        result.update(inputs=expected, lock_sha256=sha(source / 'LOCK.json'),
                      source_archive_sha256=manifest['source_archive_sha256'], phase='BUILD')
        run('compiler', ['g++', '--version'])
        run('configure', ['cmake', '-S', str(source), '-B', str(build), '-DCMAKE_BUILD_TYPE=Release',
                          '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'])
        run('build', ['cmake', '--build', str(build), '--target', 'crown2_h23_s0_probe', '-j4'])
        probe = build / 'crown2_h23_s0_probe'
        library = build / 'libcrown2_baseline.so'
        run('linked-libraries', ['ldd', str(probe)])
        run('probe-dynamic', ['readelf', '-d', str(probe)])
        run('baseline-exports', ['nm', '-D', '--defined-only', str(library)])
        result['phase'] = 'SMALL_METHOD'
        control = json.loads(run('selftest', [str(probe), 'selftest']).decode())
        need(control['event'] == 'h23_s0_selftest_pass' and control['bwt_cases'] == 40 and
             control['baseline_cases'] == 3 and control['store_controls'] == 1 and
             control['filter_cases'] == 39 and control['negative_controls'] is True and
             control['bwt_known_answer'] is True and control['preprocess_selftest'] is True and
             type(control['filter_roundtrips']) is int and type(control['dictionary_skips']) is int and
             0 <= control['dictionary_skips'] <= 13 and control['filter_roundtrips'] >= 26 and
             control['filter_roundtrips'] + control['dictionary_skips'] == 39,
             'native method contract did not PASS')
        result['method_selftest'] = control
        result['phase'] = 'CORPUS'
        run('prepare', [str(probe), 'prepare', str(inputs), str(prepared)], timeout=2400)
        baseline_total, minimum_total = 0, 0
        for name in PIECES:
            directory = prepared / name
            rec = dict(piece=name, original_bytes=expected[name]['bytes'],
                       original_sha256=expected[name]['sha256'])
            packet = record(directory / 'bsc.packet')
            need(record(directory / 'bsc.restored.bin') == expected[name], 'bsc original roundtrip differs')
            rec['bsc_packet'] = packet
            baseline_total += packet['bytes']
            rows = []
            for filt in FILTERS:
                path = directory / (filt + '.transformed.bin')
                skipped = directory / (filt + '.skipped.json')
                if not path.exists():
                    need(filt == 'dict' and skipped.is_file(), 'unregistered missing transform')
                    reason = json.loads(skipped.read_text())
                    need(reason == dict(applicable=False, reason='dictionary inapplicable'),
                         'unknown transform skip reason')
                    rows.append(dict(filter=filt, applicable=False, reason=reason, receipt=record(skipped)))
                    continue
                need(not skipped.exists(), 'both transform and skip exist')
                transformed = record(path)
                need(transformed['bytes'] < 1 << 24, 'usable transform exceeds entropy bound')
                need(record(directory / (filt + '.restored.bin')) == expected[name],
                     'preprocessing roundtrip differs: ' + filt)
                if filt in ('plain', 'e8e9'):
                    need(transformed['bytes'] == expected[name]['bytes'], 'size-preserving filter differs')
                if filt == 'plain':
                    need(transformed == expected[name], 'plain control is not identical')
                rows.append(dict(filter=filt, applicable=True, transformed=transformed, roundtrip=True))
            minimum_total += min(r['transformed']['bytes'] for r in rows if r['applicable'])
            rec['filters'] = rows
            result['pieces'].append(rec)
        directory = prepared / 'reference_silesia'
        known = record(directory / 'bsc.packet')
        need(known['bytes'] == KNOWN_BYTES and record(directory / 'bsc.restored.bin') == expected['reference_silesia'],
             'reference-only Silesia known answer differs')
        result.update(status='PASS', method_gate='PASS', phase='COMPLETE', total_bsc_packet_bytes=baseline_total,
                      diagnostic_min_transformed_total=minimum_total,
                      known_answer=dict(expected_bytes=KNOWN_BYTES, packet=known, roundtrip=True,
                                        original=expected['reference_silesia'],
                                        restored_original=record(directory / 'bsc.restored.bin')),
                      binaries={p.name: record(p) for p in (probe, library)})
    except BaseException as error:
        method_started = result['phase'] in ('SMALL_METHOD', 'CORPUS')
        result.update(status='FAIL', method_gate='FAIL' if method_started else 'NOT RUN',
                      failure_kind='METHOD' if method_started else result['phase'] + '_ENVIRONMENT',
                      error=repr(error))
        raise
    finally:
        result.update(utc_end=dt.datetime.now(dt.timezone.utc).isoformat(),
                      cloud_host_end=metadata(), commands=commands)
        (logs / 'cloud-result.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n')
        with tarfile.open(root / 'artifacts.tar.gz', 'w:gz') as tar:
            tar.add(logs, arcname='evidence')
            if prepared.exists():
                # Preserve the complete known-answer packet and SHA receipt;
                # frozen reference-only Silesia restoration is deliberately not transported.
                for path in sorted(prepared.rglob('*')):
                    if path.is_file() and path.relative_to(prepared).as_posix() != 'reference_silesia/bsc.restored.bin':
                        tar.add(path, arcname='prepared/' + path.relative_to(prepared).as_posix(), recursive=False)
            for path in (build / 'crown2_h23_s0_probe', build / 'libcrown2_baseline.so',
                         build / 'compile_commands.json'):
                if path.is_file():
                    tar.add(path, arcname='bin/' + path.name)
        print(json.dumps(dict(event='artifacts_saved', stage='h23-s0', status=result['status'],
                              archive_sha256=sha(root / 'artifacts.tar.gz'),
                              archive_bytes=(root / 'artifacts.tar.gz').stat().st_size)), flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
