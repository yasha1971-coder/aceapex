#!/usr/bin/env python3
"""Optional post-HIT H24 confirmation against the exact retained H23 QF binary.

Import is inert. Saved primary receipts, full archives and historical binary
identities are audited before host admission or native execution. The frozen
decision is a >=21/20 original-volume throughput gain over historical H23 QF;
this does not change the separately registered primary H24 verdict.
"""
import argparse
from fractions import Fraction
import hashlib
import os
from pathlib import Path
import platform
import statistics
import subprocess

import analyze_h23_cloud as old_cloud
import analyze_h23_host as receipt_audit
import analyze_h24_cloud as cloud
import run_entropy_host as legacy
import run_h23_host as common
import run_h24_host as primary
import run_host as host


HERE = Path(__file__).resolve().parent
CALIBRATION = 'd50433b134c8b3d3789381bd533233329fd97ab5'
OLD_SOURCE = '41c9dea60f9fd8046467b6346411e17392a37a7e'
OLD_CAL = '2adc227bf3381ffc6f48a1bdfc6f341c5c5625eb'
OLD_HOST = '63487dfade159733e0d142fd00ca168548d9fa69'
OLD_ARTIFACT = '9f8953dcd30b89631fe233392be1939c80bb290ffc7b6cfd47345a5cd2b6f3b8'
OLD_BINARIES = {
    'crown2_h23_probe': dict(bytes=455248,
        sha256='3fafe1c38d320465d6e3bb29a47759406241cd8c52b8d479974f386161cc1e68'),
    'libcrown2_baseline.so': dict(bytes=348152,
        sha256='5528efaf358a807db43e626dc8ca52fb4db8481ca275a49a9e50fca60046cbbd')}
OLD_PUBLIC_FILES = {
    'host-01/artifact-validation.json': '27d75991415674fbe68952e74a66c04f5f4b6623042568c717f93809f44411a0',
    'host-01/status.json': '98a9933a6499777c88710dcc673d91ab9984bf9d0f0acabc927ea6bbcc40e3a9'}
GAIN = Fraction(21, 20)


def path_in(root, path):
    value = Path(path)
    if not value.is_absolute():
        value = root / value
    host.need(value.is_file() and not value.is_symlink() and value.resolve() == value and
              value.is_relative_to(root), 'saved evidence path is not a canonical regular file')
    return value


def read(root, name):
    return host.load(path_in(root, name))


def canonical_work(path):
    value = path.absolute()
    host.need(value.is_dir() and not value.is_symlink() and value.resolve() == value,
              'saved work directory must be canonical')
    return value


def context_for(root, analysis):
    bins = analysis['binary_hashes']
    host.need(set(bins) == set(OLD_BINARIES), 'unexpected whole-reader binary set')
    for name, rec in bins.items():
        path = path_in(root, 'bin/' + name)
        host.need(path.stat().st_size == rec['bytes'] and host.sha(path) == rec['sha256'],
                  'whole-reader binary/DSO identity changed')
        with path.open('rb') as stream:
            host.need(stream.read(4) == b'\x7fELF', 'whole-reader binary lacks ELF signature')
    return dict(extracted=str(root), probe=str(root / 'bin/crown2_h23_probe'),
                inputs=analysis['inputs'], binaries=bins, native_probe_execution_enabled=False)


def frozen_cell(context, records, piece, role, identifier, lane):
    # common.cell rehashes both ELF/DSO and all packet/original bytes. This
    # temporary flag admits construction only; no chmod or subprocess occurs.
    checked = dict(context, native_probe_execution_enabled=True)
    value = common.cell(checked, records, piece, role, identifier)
    value['lane'] = lane
    return value


def saved_pair(root, identifier, context, records, baseline, controller_sha,
               piece, reference_role, candidate_role, aa=False):
    folder = root / 'pairs' / identifier
    request = read(root, folder / 'request.json')
    result_path = path_in(root, folder / 'result.json')
    result = host.load(result_path)
    names = ('a', 'b') if aa else ('reference', 'candidate')
    expected = {names[0]: frozen_cell(context, records, piece, reference_role, names[0], 'reference'),
                names[1]: frozen_cell(context, records, piece, candidate_role, names[1],
                                     'reference' if aa else 'candidate')}
    host.need(request['id'] == result['id'] == identifier and request['work'] == str(root) and
              request['lock'] == host.OVH_LOCK and request['controller_sha256'] == controller_sha and
              len(request['cells']) == len(result['selected']) == 2 and
              {c['id'] for c in request['cells']} == set(names) and result['status'] == 'CLEAN' and
              [c['id'] for c in request['cells']] == [v['cell']['id'] for v in result['selected']],
              'saved primary pair/request identity differs')
    times = {}
    for selected, cell in zip(result['selected'], request['cells']):
        host.need(cell == expected[cell['id']] == selected['cell'], 'saved primary frozen cell differs')
        receipt_path = path_in(root, selected['receipt'])
        host.need(receipt_path.parent.parent == folder / cell['id'] and
                  host.sha(receipt_path) == selected['receipt_sha256'], 'selected primary receipt SHA/path differs')
        rec = host.load(receipt_path)
        host.need(rec['status'] == 'CLEAN' and rec['cell'] == cell and rec['command'] == cell['command'] and
                  rec['command_started'] is True and rec['returncode'] == 0 and rec['loaded'] is False and
                  receipt_audit.admission(rec['admission'], baseline), 'primary selected receipt is not CLEAN')
        start = receipt_audit.check_boundary(rec['start'], baseline)
        end = receipt_audit.check_boundary(rec['end'], baseline)
        host.need(start <= 1 and end <= 2, 'primary selected timing violates load thresholds')
        receipt_audit.other_cpu(rec)
        for suffix in ('stdout', 'stderr'):
            raw = path_in(root, receipt_path.parent / suffix)
            host.need(host.sha(raw) == rec[suffix + '_sha256'], 'primary native stream SHA differs')
        native = host.parse_native_archive(receipt_path.parent / 'stdout', cell)
        host.need(native == rec['result'] == selected['result'], 'primary native result differs')
        begin, finish = receipt_audit.instant(rec['start_utc']), receipt_audit.instant(rec['end_utc'])
        started = read(root, receipt_path.parent / 'started.json')
        host.need(started['pid'] == rec['worker_pid'] and started['command'] == cell['command'] and
                  begin <= receipt_audit.instant(rec['start']['utc']) <= receipt_audit.instant(started['utc']) <=
                  receipt_audit.instant(rec['end']['utc']) <= finish,
                  'primary native clock/boundary proof differs')
        times[cell['id']] = native['archive_ns']
    return times, host.sha(result_path)


def audit_primary(root):
    status, selection, summary = (read(root, n) for n in ('status.json', 'SELECTION.json', 'RESULTS.json'))
    host.need(status['schema'] == 'crown2-h24-host-status-v1' and status['status'] == 'COMPLETE' and
              status['verdict'] == summary['verdict'] == 'HIT' and status['retain_qf'] is False and
              status['confirmation_complete'] is True and status['aa_performed'] is True and
              summary['confirmed_5_percent_gain'] is True and summary['retain_qf'] is False,
              'optional legacy confirmation requires primary H24 COMPLETE/HIT')
    identity = status['identity']
    host.need(identity['calibration_commit'] == primary.CALIBRATION, 'primary H24 CAL differs')
    common.full_sha(identity['harness_source_sha'], 40, 'invalid primary controller source SHA')
    common.full_sha(identity['cloud_source_sha'], 40, 'invalid primary cloud source SHA')
    for name in ('run_host.py', 'run_h24_host.py'):
        committed = subprocess.check_output(['git', '-C', str(host.ROOT), 'show',
            identity['harness_source_sha'] + ':research/crown2-bwt/' + name])
        host.need(hashlib.sha256(committed).hexdigest() == identity['source_sha256'][name] == host.sha(HERE / name),
                  'primary saved controller blob differs from committed/current interpreter')
    artifact = read(root, 'artifact-validation.json')
    host.need(artifact['status'] == 'PASS' and artifact['artifact_sha256'] == identity['artifacts_sha256'] and
              artifact['cloud_source_sha'] == identity['cloud_source_sha'], 'primary artifact receipt differs')
    extracted = canonical_work(root / 'artifacts')
    host.need(artifact['extracted'] == str(extracted), 'primary artifact root differs')
    analysis = cloud.analyze(cloud.Artifacts(extracted), identity['cloud_source_sha'], primary.CALIBRATION)
    host.need(analysis['status'] == analysis['method_gate'] == 'PASS' and
              analysis['reference_packet_bytes'] == primary.CAP, 'primary saved cloud gate differs')
    context = context_for(extracted, analysis)
    host.need(context['binaries'] == artifact['binaries'], 'primary admitted binary receipt differs')
    records = {(r['piece'], r['stem']): r for r in analysis['rows']}
    host.need(len(records) == 35 and set(records) == {(p, r) for p in host.PIECES for r in primary.ROLES},
              'primary full archive grid differs')
    gates = primary.feasible_options(records)
    host.need(read(root, 'byte-gates.json') == gates and gates['byte_gate'] == 'PASS', 'primary byte gate differs')
    baseline = read(root, 'host-start.json')
    receipt_audit.check_boundary(baseline)
    receipt_audit.check_boundary(read(root, 'host-end.json'), baseline)
    controller_sha = identity['source_sha256']['run_host.py']
    aa = read(root, 'archive-aa-control.json')
    host.need(aa['status'] == 'PASS' and len(aa['pieces']) == 7 and
              {r['piece'] for r in aa['pieces']} == set(host.PIECES), 'primary A/A grid differs')
    for piece in host.PIECES:
        lanes = {'a': [], 'b': []}
        for number in (1, 2, 3):
            times, unused = saved_pair(root, 'archive-aa-%s-p%d' % (piece.replace('_', '-'), number),
                context, records, baseline, controller_sha, piece, 'bsc', 'bsc', aa=True)
            for lane in lanes:
                lanes[lane].append(times[lane])
        medians = {lane: statistics.median(v) for lane, v in lanes.items()}
        saved = next(v for v in aa['pieces'] if v['piece'] == piece)
        host.need(saved['lane_ns'] == lanes and saved['medians_ns'] == medians and saved['passed'] is True and
                  100 * max(medians.values()) < 105 * min(medians.values()), 'primary A/A >=5% or receipt differs')
    observations = read(root, 'selection-progress.json')['observations']
    fallback = read(root, 'selection-qf-only.json')['observations'] if (root / 'selection-qf-only.json').exists() else []
    confirmations = read(root, 'confirmation-progress.json')['observations']
    admitted = {(v['piece'], v['stem']) for v in gates['feasible_options']}
    grid = [(p, r) for p in host.PIECES for r in primary.CHALLENGERS if (p, r) in admitted]
    expected = {
        'selection': {(p, 'own-qf', r, n, 'h24-select-p%d-%s-%s' % (n, p.replace('_', '-'), r))
                      for p, r in grid for n in (1, 2, 3)},
        'fallback': {(p, 'own-qf', 'own-qf', n, 'h24-select-qf-only-p%d-%s' % (n, p.replace('_', '-')))
                     for p in host.PIECES if not any(v[0] == p for v in grid) for n in (1, 2, 3)},
        'confirmation': {(p, ref, selection['roles_by_piece'][p], n,
            'h24-confirm-%s-p%d-%s' % (ref, n, p.replace('_', '-')))
            for p in host.PIECES for ref in ('own-qf', 'bsc') for n in (1, 2, 3)}}
    for name, rows in (('selection', observations), ('fallback', fallback), ('confirmation', confirmations)):
        actual = {(v['piece'], v['reference_role'], v['candidate_role'], v['pass_number'], v['pair_id']) for v in rows}
        host.need(len(actual) == len(rows) == len(expected[name]) and actual == expected[name],
                  'primary saved progress does not match its complete fixed grid')
    seen = set()
    for rows in (observations, fallback, confirmations):
        for row in rows:
            host.need(row['pair_id'] not in seen and row['pass_number'] in (1, 2, 3),
                      'primary progress has duplicate/unknown pair')
            seen.add(row['pair_id'])
            times, digest = saved_pair(root, row['pair_id'], context, records, baseline, controller_sha,
                row['piece'], row['reference_role'], row['candidate_role'])
            host.need(row['reference_ns'] == times['reference'] and row['own_ns'] == times['candidate'] and
                      row['result_sha256'] == digest and row['result_path'] == str(root / 'pairs' / row['pair_id'] / 'result.json'),
                      'primary progress differs from selected native receipts')
    host.need(primary.select_portfolio(records, gates, observations, fallback) == selection,
              'primary selected portfolio does not reproduce from saved timings')
    host.need(primary.confirmation_summary(records, selection, confirmations) == summary and
              selection['novel_portfolio'] is True and selection['packet_bytes'] <= primary.CAP and
              status['selected_roles'] == selection['roles_by_piece'] and
              status['selected_packet_bytes'] == selection['packet_bytes'], 'primary confirmation/strict winner differs')
    return status, context, records, selection, baseline


def audit_historical(root, archive):
    host.need(archive.is_file() and not archive.is_symlink() and archive.resolve() == archive and
              host.sha(archive) == OLD_ARTIFACT, 'historical H23 artifact transport SHA differs')
    manifest = host.load(HERE / 'evidence/h23/MANIFEST.json')
    public = {r['path']: r for r in manifest['files']}
    for name, digest in OLD_PUBLIC_FILES.items():
        path = path_in(root, Path(name).name)
        host.need(public[name]['sha256'] == digest and host.sha(path) == digest and
                  path.stat().st_size == public[name]['bytes'], 'historical host proof differs from public manifest')
    status, admitted = read(root, 'status.json'), read(root, 'artifact-validation.json')
    host.need(status['status'] == 'COMPLETE' and status['identity']['harness_source_sha'] == OLD_HOST and
              status['identity']['cloud_source_sha'] == OLD_SOURCE and
              status['identity']['calibration_commit'] == OLD_CAL and
              status['identity']['artifacts_sha256'] == admitted['artifact_sha256'] == OLD_ARTIFACT and
              admitted['status'] == 'PASS' and admitted['binaries'] == OLD_BINARIES,
              'historical H23 host/binary identity differs')
    extracted = canonical_work(root / 'artifacts')
    host.need(admitted['extracted'] == str(extracted), 'historical retained artifact root differs')
    analysis = old_cloud.analyze(old_cloud.Artifacts(extracted), OLD_SOURCE, OLD_CAL)
    host.need(analysis['status'] == analysis['method_gate'] == 'PASS' and
              analysis['binary_hashes'] == OLD_BINARIES, 'historical saved cloud/binary audit differs')
    context = context_for(extracted, analysis)
    records = {(r['piece'], r['stem']): r for r in analysis['rows']}
    locked = host.load(HERE / 'H24_LEGACY_LOCK.json')['by_piece']
    for piece in host.PIECES:
        rec = records[piece, 'own-qf']
        host.need(dict(bytes=rec['packet_bytes'], sha256=rec['packet_sha256']) == locked[piece]['own-qf'],
                  'historical QF packet differs from public retained-byte lock')
    return context, records


def summarize(records, selection, rows):
    original_ns = legacy_ns = Fraction(0)
    pieces = []
    for piece in host.PIECES:
        values = [r for r in rows if r['piece'] == piece]
        host.need(len(values) == 3 and {r['pass_number'] for r in values} == {1, 2, 3},
                  'historical confirmation lacks three original-piece passes')
        old = statistics.median(v['reference_ns'] for v in values)
        new = statistics.median(v['own_ns'] for v in values)
        n = records[piece, selection['roles_by_piece'][piece]]['original_bytes']
        repeats = host.BYTE_BUDGET // n
        legacy_ns += Fraction(old, repeats)
        original_ns += Fraction(new, repeats)
        pieces.append(dict(piece=piece, selected_role=selection['roles_by_piece'][piece], original_bytes=n,
            repeats=repeats, legacy_median_batch_ns=old, own_median_batch_ns=new,
            throughput_ratio=primary.exact(Fraction(old, new)), passes=values))
    ratio = legacy_ns / original_ns
    volume = sum(records[p, selection['roles_by_piece'][p]]['original_bytes'] for p in host.PIECES)
    passed = ratio >= GAIN
    return dict(status='COMPLETE', scope='independent fresh H24 winner vs exact historical H23 binary and DSO',
        pieces=pieces, original_bytes=volume, own_original_volume_ns=primary.exact(original_ns),
        legacy_qf_original_volume_ns=primary.exact(legacy_ns), throughput_ratio=primary.exact(ratio),
        own_MBps=primary.exact(Fraction(volume * 1000) / original_ns),
        legacy_qf_MBps=primary.exact(Fraction(volume * 1000) / legacy_ns),
        strict_packet_bytes=selection['packet_bytes'], strict_cap=primary.CAP,
        gain_threshold=primary.exact(GAIN), decision_formula='sum(old H23 QF median_ns/repeats) / sum(H24 winner median_ns/repeats) >=21/20',
        historical_5_percent_gain=passed, verdict='HIT' if passed else 'MISS',
        primary_h24_verdict_unchanged='HIT', no_whole_silesia_claim=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--h24-work', type=Path, required=True)
    parser.add_argument('--legacy-h23-work', type=Path, required=True)
    parser.add_argument('--legacy-artifacts', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--calibration-commit', required=True)
    parser.add_argument('--max-admission-wait-seconds', type=int, default=7200)
    args = parser.parse_args()
    common.full_sha(args.calibration_commit, 40, 'full supplemental CAL commit required')
    host.need(args.calibration_commit == CALIBRATION, 'supplemental CAL is not the frozen sole-file forecast')
    host.need(300 <= args.max_admission_wait_seconds <= 86400, 'invalid bounded quiet wait')
    old_work, primary_work = canonical_work(args.legacy_h23_work), canonical_work(args.h24_work)
    work = args.work.absolute()
    host.validate_fresh_work(work)
    host.need(not work.is_relative_to(old_work) and not work.is_relative_to(primary_work),
              'supplemental work cannot overlap retained evidence')
    git = lambda *a: subprocess.check_output(['git', '-C', str(host.ROOT), *a], text=True).strip()
    source = git('rev-parse', 'HEAD')
    host.need(not git('status', '--porcelain'), 'supplemental controller must be committed and clean')
    files = git('diff-tree', '--no-commit-id', '--name-only', '-r', args.calibration_commit).splitlines()
    host.need(files == ['research/crown2-bwt/CALIBRATION.md'], 'supplemental CAL must be a sole-file commit')
    for earlier, later in ((primary.CALIBRATION, args.calibration_commit), (args.calibration_commit, source)):
        subprocess.run(['git', '-C', str(host.ROOT), 'merge-base', '--is-ancestor', earlier, later], check=True)
    work.mkdir()
    status = dict(schema='crown2-h24-legacy-qf-host-status-v1', status='STARTED', utc_start=host.utc(),
        own_work=str(work), timing_started=False, calibration_commit=args.calibration_commit,
        harness_source_sha=source, gain_threshold=primary.exact(GAIN), primary_h24_verdict_unchanged=True,
        no_silesia_read_or_retiming=True, benchmark_lock=host.OVH_LOCK,
        source_sha256={p.name: host.sha(p) for p in HERE.iterdir() if p.is_file() and
            (p.suffix in ('.py', '.cpp', '.hpp', '.json', '.md') or p.name == 'CMakeLists.txt')})
    host.save(work / 'status.json', status)
    try:
        primary_status, current, records, selection, baseline = audit_primary(primary_work)
        old, old_records = audit_historical(old_work, args.legacy_artifacts.absolute())
        subprocess.run(['git', '-C', str(host.ROOT), 'merge-base', '--is-ancestor',
            primary_status['identity']['harness_source_sha'], args.calibration_commit], check=True)
        host.need(current['inputs'] == old['inputs'] == common.reference_lock()['inputs'],
                  'historical/current original inputs differ')
        bindings = dict(primary_work=str(primary_work), historical_work=str(old_work),
            primary_status_sha256=host.sha(primary_work / 'status.json'),
            primary_selection_sha256=host.sha(primary_work / 'SELECTION.json'),
            primary_results_sha256=host.sha(primary_work / 'RESULTS.json'),
            primary_aa_sha256=host.sha(primary_work / 'archive-aa-control.json'),
            historical_status_sha256=host.sha(old_work / 'status.json'),
            historical_artifact_sha256=OLD_ARTIFACT, historical_binaries=OLD_BINARIES,
            current_binaries=current['binaries'], selected_roles=selection['roles_by_piece'],
            strict_packet_bytes=selection['packet_bytes'], strict_cap=primary.CAP,
            reused_primary_aa=True, new_aa_timed_commands=0)
        host.save(work / 'saved-evidence-validation.json', dict(status='PASS', **bindings))
        host.need(platform.node() == 'ace-core' and os.name == 'posix', 'supplemental speed judge is ace-core only')
        host.need(not os.environ.get('OVH_BENCH_LOCK_HELD') and not any(os.environ.get(k) for k in
            ('LD_PRELOAD', 'LD_AUDIT', 'LD_LIBRARY_PATH')), 'clean outside-lock loader environment required')
        os.sched_setaffinity(0, {15})
        host.need(os.getpriority(os.PRIO_PROCESS, 0) == 0, 'supplemental timings require nice0')
        os.environ['CROWN2_COMPACT_EVENTS'] = '1'
        boundary = host.boundary()
        receipt_audit.check_boundary(boundary, baseline)
        host.save(work / 'host-start.json', boundary)
        if boundary['disk_available_bytes'] < 30000000000:
            raise host.Blocked('supplemental free disk below 30,000,000,000 bytes')
        reused = read(primary_work, 'reused-known-answer.json')
        host.need(reused['status'] == 'PASS' and reused['source_commit'] == common.LEGACY_KNOWN_SOURCE,
                  'primary independent known-answer proof is not approved')
        known = legacy.validate_known_answer(Path(reused['source_work']), boundary, args.calibration_commit,
            approved_legacy_source=common.LEGACY_KNOWN_SOURCE)
        host.save(work / 'reused-known-answer.json', known)
        common.enable_validated_probe(old)
        common.enable_validated_probe(current)
        host.save(work / 'native-probe-admission.json', dict(status='PASS', historical=old, current=current))
        status['timing_started'] = True
        host.save(work / 'status.json', status, replace=True)
        rows = []
        grid = list(host.PIECES)
        for number in (1, 2, 3):
            order = grid if number == 1 else list(reversed(grid)) if number == 2 else grid[len(grid)//2:] + grid[:len(grid)//2]
            for index, piece in enumerate(order):
                reference = frozen_cell(old, old_records, piece, 'own-qf', 'reference', 'reference')
                candidate = frozen_cell(current, records, piece, selection['roles_by_piece'][piece],
                                        'candidate', 'candidate')
                identifier = 'h24-legacy-confirm-p%d-%s' % (number, piece.replace('_', '-'))
                cells = [reference, candidate] if (number + index) % 2 else [candidate, reference]
                pair = host.run_pair(work, identifier, cells, args.max_admission_wait_seconds)
                chosen = {v['cell']['id']: v for v in pair['selected']}
                result = work / 'pairs' / identifier / 'result.json'
                rows.append(dict(pair_id=identifier, piece=piece, pass_number=number,
                    reference_ns=chosen['reference']['result']['archive_ns'],
                    own_ns=chosen['candidate']['result']['archive_ns'], interruptions=pair['interruptions'],
                    reference_binary_sha256=OLD_BINARIES['crown2_h23_probe']['sha256'],
                    candidate_binary_sha256=current['binaries']['crown2_h23_probe']['sha256'],
                    selected_role=selection['roles_by_piece'][piece], result_path=str(result), result_sha256=host.sha(result)))
                host.save(work / 'confirmation-progress.json', dict(observations=rows), replace=True)
        summary = summarize(records, selection, rows)
        host.save(work / 'RESULTS.json', summary)
        end = host.boundary()
        receipt_audit.check_boundary(end, baseline)
        host.save(work / 'host-end.json', end)
        status.update(status='COMPLETE', verdict=summary['verdict'], historical_5_percent_gain=summary['historical_5_percent_gain'],
            timed_pairs=21, timed_commands=42, reused_primary_aa=True, new_aa_timed_commands=0,
            timed_commands_scope='selected CLEAN commands; all WAITING/LOADED attempts retained')
    except host.Blocked as error:
        status.update(status='BLOCKED', reason=str(error))
    except BaseException as error:
        status.update(status='ERROR', reason=repr(error))
    finally:
        status['utc_end'] = host.utc()
        host.save(work / 'status.json', status, replace=True)
        host.emit(work, 'h24_legacy_qf_finished', status=status['status'], reason=status.get('reason'))
    return 0 if status['status'] == 'COMPLETE' else 77 if status['status'] == 'BLOCKED' else 1


if __name__ == '__main__':
    raise SystemExit(main())
