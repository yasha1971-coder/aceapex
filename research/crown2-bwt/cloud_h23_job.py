#!/usr/bin/env python3
"""C4-only full H23 archive bytes, roundtrips and diagnostic retired instructions."""
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import struct
import subprocess
import tarfile

PIECES = ('d2_text_en', 'd2_text_src', 'd2_x86', 'd2_table_sdf',
          'd2_table_db', 'd2_image', 'd2_xml')
STEMS = ('bsc', 'own-v3', 'own-qf')
FAMILIES = ('own-v3', 'own-qf')
FILTER_NAMES = ('plain', 'e8e9', 'dict')
BUDGET = 64 * 1024 * 1024
COUNTER_ERRORS = {
    'h23_probe: cloud instructions counter unavailable',
    'h23_probe: start instructions counter',
    'h23_probe: stop instructions counter',
    'h23_probe: read instructions counter',
}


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
    info = Path('/proc/cpuinfo').read_text()
    return dict(hostname=platform.node(), kernel=platform.release(),
                cpu=next(line.split(':', 1)[1].strip() for line in info.splitlines()
                         if line.startswith('model name')),
                affinity=sorted(os.sched_getaffinity(0)), logical_cpus=os.cpu_count(),
                cpuinfo_sha256=hashlib.sha256(info.encode()).hexdigest())


def main(stage='h23'):
    need(stage in ('h23', 'h24'), 'unsupported complete-archive cloud stage')
    is_h24 = stage == 'h24'
    families = FAMILIES + ('own-qf4', 'own-qf6') if is_h24 else FAMILIES
    stems = ('bsc',) + families
    representation_count = len(PIECES) * len(stems)
    candidate_count = len(PIECES) * len(families) * len(FILTER_NAMES)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-sha', required=True)
    args = parser.parse_args()
    need(re.fullmatch('[0-9a-f]{40}', args.source_sha) is not None, 'full source SHA required')
    need(platform.node().startswith('crown2-bwt-') and os.name == 'posix', 'task cloud VM only')
    os.sched_setaffinity(0, {0})
    root = Path('/work/crown2')
    source, inputs, logs, build, prepared = (root / p for p in
        ('source/research/crown2-bwt', 'inputs', 'evidence', 'build', 'prepared'))
    logs.mkdir(exist_ok=False)
    commands = []
    result = dict(schema=f'crown2-{stage}-cloud-v1', stage=stage, source_sha=args.source_sha,
        utc_start=dt.datetime.now(dt.timezone.utc).isoformat(), cloud_host_start=metadata(),
        status='STARTED', phase='INPUTS', method_gate='PENDING', byte_gate='PENDING',
        no_cloud_speed_measurements=True, own_silesia_run=False)

    def run(label, argv, required=True, timeout=1800):
        need(re.fullmatch('[a-z0-9-]+', label) is not None, 'unsafe command label')
        try:
            completed = subprocess.run(argv, capture_output=True, timeout=timeout)
        except subprocess.TimeoutExpired as error:
            stdout, stderr = error.stdout or b'', error.stderr or b''
            (logs / (label + '.stdout')).write_bytes(stdout)
            (logs / (label + '.stderr')).write_bytes(stderr)
            commands.append(dict(label=label, argv=[str(x) for x in argv], returncode=None,
                status='TIMEOUT', timeout_seconds=timeout, stdout_sha256=hashlib.sha256(stdout).hexdigest(),
                stderr_sha256=hashlib.sha256(stderr).hexdigest()))
            raise
        (logs / (label + '.stdout')).write_bytes(completed.stdout)
        (logs / (label + '.stderr')).write_bytes(completed.stderr)
        commands.append(dict(label=label, argv=[str(x) for x in argv], returncode=completed.returncode,
            stdout_sha256=hashlib.sha256(completed.stdout).hexdigest(),
            stderr_sha256=hashlib.sha256(completed.stderr).hexdigest()))
        print(json.dumps(dict(event=label, returncode=completed.returncode)), flush=True)
        need(not required or completed.returncode == 0, 'command failed: ' + label)
        return completed

    try:
        manifest = json.loads((root / 'input-manifest.json').read_bytes())
        lock_data = (source / 'LOCK.json').read_bytes()
        locked = json.loads(lock_data)['selection_set']['inputs']
        ref_data = (source / 'H23_REFERENCE_LOCK.json').read_bytes()
        ref = json.loads(ref_data)
        need(manifest['stage'] == stage and manifest['source_sha'] == args.source_sha and
             re.fullmatch('[0-9a-f]{40}', manifest['calibration_commit']) is not None and
             manifest['source_archive_sha256'] == sha(root / 'source.tar'),
             'source/stage/calibration transport binding differs')
        need('H23 main preregistration' in (source / 'CALIBRATION.md').read_text(),
             'main H23 registration text absent')
        need(manifest['inputs'] == locked and set(locked) == set(PIECES) and
             set(p.name for p in inputs.iterdir()) == set(PIECES),
             'main H23 requires exactly seven DEV-2 inputs, no Silesia')
        need(ref['schema'] == 'crown2-h23-reference-lock-v1' and ref['inputs'] == locked and
             set(ref['pieces']) == set(PIECES) and
             ref['total_bsc_packet_bytes'] == sum(x['bytes'] for x in ref['pieces'].values()) and
             ref['reference_silesia']['bytes'] == 50266774 and
             ref['reference_silesia']['original_bytes'] == 211947520 and
             ref['reference_silesia']['original_sha256'] ==
             'a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2',
             'frozen complete bsc reference LOCK differs')
        for piece, row in locked.items():
            need(record(inputs / piece) == row and row['bytes'] in (4194304, 8388608) and
                 BUDGET % row['bytes'] == 0, 'frozen DEV-2 input differs: ' + piece)
        result.update(inputs=manifest, calibration_commit=manifest['calibration_commit'],
            lock_sha256=hashlib.sha256(lock_data).hexdigest(),
            reference_lock=ref, reference_lock_sha256=hashlib.sha256(ref_data).hexdigest(), phase='BUILD')
        run('compiler', ['g++', '--version'])
        run('configure', ['cmake', '-S', str(source), '-B', str(build), '-DCMAKE_BUILD_TYPE=Release',
                          '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'])
        run('build', ['cmake', '--build', str(build), '--target', 'crown2_h23_probe', '-j4'])
        probe, library = build / 'crown2_h23_probe', build / 'libcrown2_baseline.so'
        run('linked-libraries', ['ldd', str(probe)])
        run('probe-dynamic', ['readelf', '-d', str(probe)])
        exports = run('baseline-exports', ['nm', '-D', '--defined-only', str(library)]).stdout.decode()
        need('libsais' not in exports and 'bsc_' not in exports and
             all(s in exports for s in ('baseline_archive_encode', 'baseline_archive_decode')),
             'full baseline DSO isolation differs')
        result['phase'] = 'SMALL_METHOD'
        control = json.loads(run('selftest', [str(probe), 'selftest']).stdout)
        need(control['event'] == 'h23_selftest_pass' and control['fixtures'] == 13 and
             control['cases'] == 26 and control['forced_filter_attempts'] == 78 and
             type(control['forced_filter_encodes']) is int and
             type(control['forced_filter_skips']) is int and
             control['forced_filter_encodes'] >= 52 and 0 <= control['forced_filter_skips'] <= 26 and
             control['forced_filter_encodes'] + control['forced_filter_skips'] == 78 and
             control['baseline_cases'] == 3 and control['store_controls'] == 1 and
             control['full_ans_controls'] == 2 and control['full_raw_controls'] == 2 and
             control['qf_ans_controls'] == 2 and all(control[x] is True for x in
             ('preprocess_selftest', 'qf_model_selftest', 'v3_model_selftest',
              'bwt_known_answer', 'candidate_selection', 'negative_controls')),
             'main H23 native method contract differs')
        result['method_selftest'] = control
        legacy = None
        if is_h24:
            need('H2.4 — spend the DEV-2 byte budget' in (source / 'CALIBRATION.md').read_text(),
                 'H24 registration text absent')
            legacy_data = (source / 'H24_LEGACY_LOCK.json').read_bytes()
            legacy_lock = json.loads(legacy_data)
            legacy = legacy_lock['by_piece']
            need(legacy_lock['schema'] == 'crown2-h24-legacy-lock-v1' and set(legacy) == set(PIECES) and
                 all(set(rec) == set(STEMS) for rec in legacy.values()), 'H24 legacy packet grid differs')
            result['legacy_lock_sha256'] = hashlib.sha256(legacy_data).hexdigest()
            h24_control = json.loads(run('selftest-h24', [str(probe), 'selftest_h24']).stdout)
            need(h24_control['event'] == 'h24_selftest_pass', 'H24 method control did not pass')
            result['h24_selftest'] = h24_control
        result['phase'] = 'CORPUS'
        run('prepare', [str(probe), 'prepare_h24' if is_h24 else 'prepare',
                        str(inputs), str(prepared)], timeout=3000)
        representations, candidates = [], []
        for piece in PIECES:
            directory = prepared / piece
            original = locked[piece]
            need(record(directory / 'original.bin') == original, 'prepared original differs')
            for stem in stems:
                path = directory / (stem + '.packet')
                restored = directory / (stem + '.restored.bin')
                packet = record(path)
                if is_h24 and stem in STEMS:
                    need(packet == legacy[piece][stem], 'H24 legacy packet drift: ' + piece + '/' + stem)
                need(record(restored) == original, 'selected full-archive restoration differs')
                row = dict(piece=piece, stem=stem, reference=stem == 'bsc',
                    entropy_id=None if stem == 'bsc' else families.index(stem),
                    packet=str(path.relative_to(root)), **packet,
                    original_bytes=original['bytes'], original_sha256=original['sha256'],
                    original=str((directory / 'original.bin').relative_to(root)),
                    restored_original=str(restored.relative_to(root)),
                    restored_original_sha256=original['sha256'], byte_equal=True,
                    filter=None, transformed_bytes=None, choice=None, choice_path=None, choice_record=None)
                if stem == 'bsc':
                    need(packet == ref['pieces'][piece], 'main full bsc packet drifted from S0')
                else:
                    entropy = families.index(stem)
                    choice_path = directory / (stem + '.choice.json')
                    choice = json.loads(choice_path.read_bytes())
                    need(set(choice) == {'filter', 'entropy', 'orig_n', 'trans_n', 'packet_bytes', 'candidates'} and
                         choice['entropy'] == entropy and choice['orig_n'] == original['bytes'] and
                         choice['packet_bytes'] == packet['bytes'] and len(choice['candidates']) == 3 and
                         [x['filter'] for x in choice['candidates']] == [0, 1, 2],
                         'selected full-archive choice metadata differs')
                    encoded = []
                    for stats in choice['candidates']:
                        filt, state = stats['filter'], stats['state']
                        need(set(stats) == {'filter', 'state', 'trans_n', 'packet_bytes'} and
                             type(state) is int and state in (0, 1, 2), 'invalid candidate statistics')
                        prefix = directory / 'candidates' / (stem + '-' + FILTER_NAMES[filt])
                        cpath, skip = prefix.with_suffix('.packet'), prefix.with_suffix('.skipped.json')
                        candidate = dict(piece=piece, stem=stem, entropy_id=entropy, filter=filt, state=state,
                                         trans_n=stats['trans_n'], packet_bytes=stats['packet_bytes'],
                                         packet=None, packet_record=None, skip=None, skip_record=None)
                        if state == 0:
                            need(type(stats['trans_n']) is int and 0 <= stats['trans_n'] < 1 << 24 and
                                 type(stats['packet_bytes']) is int and stats['packet_bytes'] > 0 and
                                 not skip.exists(), 'encoded candidate has invalid statistics/skip')
                            crec = record(cpath)
                            need(crec['bytes'] == stats['packet_bytes'], 'candidate size differs from actual packet')
                            encoded.append((crec['bytes'], filt, crec))
                            candidate.update(packet=str(cpath.relative_to(root)), packet_record=crec)
                        else:
                            need(filt == 2 and stats['trans_n'] is None and stats['packet_bytes'] is None and
                                 not cpath.exists(), 'unregistered skipped candidate')
                            receipt = dict(filter=filt, entropy=entropy, state=state,
                                           trans_n=None, packet_bytes=None)
                            need(json.loads(skip.read_bytes()) == receipt, 'candidate skip receipt differs')
                            candidate.update(skip=str(skip.relative_to(root)), skip_record=record(skip))
                        candidates.append(candidate)
                    need(bool(encoded), 'no encoded own candidates')
                    best = min(encoded, key=lambda x: (x[0], x[1]))
                    need(choice['filter'] == best[1] and packet == best[2] and
                         choice['trans_n'] == choice['candidates'][best[1]]['trans_n'],
                         'native full-byte minimum/tie selection differs')
                    row.update(filter=choice['filter'], transformed_bytes=choice['trans_n'],
                               choice=choice, choice_path=str(choice_path.relative_to(root)),
                               choice_record=record(choice_path))
                representations.append(row)
        need(len(representations) == representation_count and len(candidates) == candidate_count, 'main H23 grid differs')
        reference_bytes = sum(x['bytes'] for x in representations if x['reference'])
        need(reference_bytes == ref['total_bsc_packet_bytes'], 'complete bsc aggregate drifted from S0')
        comparisons = []
        for stem in families:
            total = sum(x['bytes'] for x in representations if x['stem'] == stem)
            comparisons.append(dict(stem=stem, own_packet_bytes=total,
                reference_packet_bytes=reference_bytes,
                within_plus_0_5_percent_total_packet_bytes=200 * total <= 201 * reference_bytes))
        result.update(method_gate='PASS', byte_gate='PASS' if any(x[
            'within_plus_0_5_percent_total_packet_bytes'] for x in comparisons) else 'MISS',
            representations=representations, candidate_records=candidates, byte_comparison=comparisons,
            reference_packet_bytes=reference_bytes,
            archive_scope='Complete frames including all preprocessing metadata, indexes, entropy and checksums')
        if is_h24:
            # A portfolio may spend the strict complete-byte headroom unevenly.
            own = {(r['piece'], r['stem']): r['bytes'] for r in representations if not r['reference']}
            minima = {p: min(own[p, s] for s in families) for p in PIECES}
            floor = sum(minima.values())
            admitted = [dict(piece=p, stem=s, minimum_portfolio_bytes=floor-minima[p]+own[p,s])
                        for p in PIECES for s in families if floor-minima[p]+own[p,s] <= reference_bytes]
            result.update(byte_gate='PASS' if floor <= reference_bytes else 'MISS',
                          strict_portfolio_cap=reference_bytes, minimum_portfolio_bytes=floor,
                          feasible_options=admitted, novel_feasible=any(
                              r['stem'] in ('own-qf4', 'own-qf6') for r in admitted))
        result['phase'] = 'INSTRUCTIONS'
        process = run('counter-positive-control',
            ['sudo', '-n', 'taskset', '-c', '0', str(probe), 'counter_positive_control', 'cloud'], required=False)
        positive = dict(status='UNAVAILABLE', command_label='counter-positive-control', native=None,
                        reason='positive control did not return a valid positive instructions count')
        if process.returncode:
            diagnostic = process.stderr.decode(errors='replace').strip()
            need(diagnostic in COUNTER_ERRORS and not process.stdout.strip(),
                 'positive control failed outside counter setup/read')
            positive['reason'] = diagnostic
        else:
            try:
                native = json.loads(process.stdout)
            except (ValueError, UnicodeError):
                native = None
            positive['native'] = native
            if isinstance(native, dict):
                need(native.get('event') == 'counter_positive_control' and native.get('known_answer') is True and
                     type(native.get('iterations')) is int and native['iterations'] == 1048576 and
                     type(native.get('checksum')) is int and native['checksum'] == 549755289600,
                     'counter known-answer metadata differs')
                if type(native.get('instructions')) is int and native['instructions'] > 0:
                    positive.update(status='AVAILABLE', reason=None)
        result['counter_positive_control'] = positive
        instruction_rows = []
        for rec in representations:
            repeats = BUDGET // rec['original_bytes']
            row = dict(piece=rec['piece'], stem=rec['stem'], reference=rec['reference'],
                       packet=rec['packet'], packet_sha256=rec['sha256'], repeats=repeats,
                       planned_decoded_bytes=BUDGET)
            if positive['status'] != 'AVAILABLE':
                row.update(status='SKIPPED', instructions=None, instructions_per_decode=None,
                    instructions_per_decoded_byte=None, decoded_bytes=None, command_label=None,
                    output_bytes_checked_each_decode=None,
                    reason='positive counter control unavailable; instruction command not executed')
                instruction_rows.append(row)
                continue
            label = 'instructions-' + rec['piece'].replace('_', '-') + '-' + rec['stem']
            process = run(label, ['sudo', '-n', 'taskset', '-c', '0', str(probe), 'instructions',
                str(root / rec['packet']), str(root / rec['original']), str(repeats), rec['stem'], 'cloud'],
                required=False)
            row.update(command_label=label, output_bytes_checked_each_decode=None)
            if process.returncode:
                diagnostic = process.stderr.decode(errors='replace').strip()
                need(diagnostic in COUNTER_ERRORS and not process.stdout.strip(),
                     'archive instruction command failed outside counter setup/read')
                row.update(status='UNAVAILABLE', instructions=None, instructions_per_decode=None,
                    instructions_per_decoded_byte=None, decoded_bytes=None, reason=diagnostic)
            else:
                counted = json.loads(process.stdout)
                need(counted['event'] == 'archive_instructions_complete' and counted['codec'] == rec['stem'] and
                     counted['original_bytes'] == rec['original_bytes'] and counted['repeats'] == repeats and
                     counted['decoded_bytes'] == BUDGET and counted['archive_bytes'] == rec['bytes'] and
                     counted['untimed_warmups'] == 1 and counted['roundtrip'] is True and
                     type(counted['instructions']) is int and counted['instructions'] > 0 and
                     'archive_ns' not in counted, 'native whole-archive instruction scope differs')
                row.update(status='AVAILABLE', instructions=counted['instructions'], native=counted,
                    decoded_bytes=BUDGET, output_bytes_checked_each_decode=True,
                    instructions_per_decode=dict(numerator=str(counted['instructions']), denominator=str(repeats)),
                    instructions_per_decoded_byte=dict(numerator=str(counted['instructions']), denominator=str(BUDGET)))
            instruction_rows.append(row)
        available = sum(x['status'] == 'AVAILABLE' for x in instruction_rows)
        skipped = sum(x['status'] == 'SKIPPED' for x in instruction_rows)
        result.update(status='PASS', phase='COMPLETE', instruction_rows=instruction_rows,
            available_instruction_cells=available, skipped_instruction_cells=skipped,
            instruction_counter='AVAILABLE' if available == representation_count else 'UNAVAILABLE' if available == 0 else 'PARTIAL',
            instruction_grid_status='SKIPPED' if skipped == representation_count else 'COMPLETE',
            binaries={p.name: record(p) for p in (probe, library)})
    except BaseException as error:
        result.update(status='FAIL', failure_kind='METHOD' if result['phase'] in
            ('SMALL_METHOD', 'CORPUS', 'INSTRUCTIONS') else result['phase'] + '_ENVIRONMENT',
            method_gate='FAIL' if result['phase'] in ('SMALL_METHOD', 'CORPUS', 'INSTRUCTIONS') else 'NOT RUN',
            error=repr(error))
        raise
    finally:
        result.update(utc_end=dt.datetime.now(dt.timezone.utc).isoformat(),
                      cloud_host_end=metadata(), commands=commands)
        (logs / 'cloud-result.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n')
        with tarfile.open(root / 'artifacts.tar.gz', 'w:gz') as archive:
            archive.add(logs, arcname='evidence')
            if prepared.exists():
                archive.add(prepared, arcname='prepared')
            for path in (build / 'crown2_h23_probe', build / 'libcrown2_baseline.so',
                         build / 'compile_commands.json'):
                if path.is_file():
                    archive.add(path, arcname='bin/' + path.name)
        print(json.dumps(dict(event='artifacts_saved', stage=stage, status=result['status'],
            archive_sha256=sha(root / 'artifacts.tar.gz'), archive_bytes=(root / 'artifacts.tar.gz').stat().st_size)),
            flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
