#!/usr/bin/env python3
"""H24 strict-byte portfolio selection and independent whole-reader confirmation.

Import executes no codec, timer or host metadata probe. The finite portfolio
score is the registered sum of raw three-pass median batch times divided by
fixed original-byte repeats. Paired reference times are retained as diagnostics;
they do not introduce an unregistered temporal normalization of that score.
"""
import argparse
from fractions import Fraction
import itertools
import os
from pathlib import Path
import platform
import statistics
import subprocess

import analyze_h24_cloud as audit
import run_h23_host as previous
import run_entropy_host as legacy
import run_host as host


HERE = Path(__file__).resolve().parent
CALIBRATION = '5e20c16b59c0612a13d8496e43625a199ee3926a'
CAP = 12266900
ROLES = ('bsc', 'own-v3', 'own-qf', 'own-qf4', 'own-qf6')
OWN_ROLES = ROLES[1:]
CHALLENGERS = ('own-v3', 'own-qf4', 'own-qf6')
NEW_ROLES = ('own-qf4', 'own-qf6')


def exact(value):
    value = Fraction(value)
    return dict(numerator=str(value.numerator), denominator=str(value.denominator))


def validate_cloud(archive, work, source, calibration, digest):
    host.need(host.sha(archive) == digest, 'H24 retained artifact SHA differs')
    extracted = work / 'artifacts'
    host.safe_extract(archive, extracted, allowed_bin_names=(
        'crown2_h23_probe', 'libcrown2_baseline.so', 'compile_commands.json'))
    host.need(host.sha(archive) == digest, 'H24 artifact changed during extraction')
    inventory = audit.Artifacts(extracted)
    analysis = audit.analyze(inventory, expected_source=source, expected_calibration=calibration)
    frozen = previous.reference_lock()
    retained = host.load(HERE / 'H24_LEGACY_LOCK.json')
    host.need(analysis['status'] == 'PASS' and analysis['method_gate'] == 'PASS' and
              analysis['inputs'] == frozen['inputs'] and analysis['reference_packet_bytes'] == CAP and
              frozen['total_bsc_packet_bytes'] == CAP and
              retained['schema'] == 'crown2-h24-legacy-lock-v1' and
              set(retained['by_piece']) == set(host.PIECES), 'H24 saved method/reference/input gate differs')
    records = {(r['piece'], r['stem']): r for r in analysis['rows']}
    host.need(len(analysis['rows']) == len(records) == 35 and set(records) ==
              {(piece, role) for piece in host.PIECES for role in ROLES}, 'H24 selected packet grid differs')
    for piece in host.PIECES:
        for role in ROLES:
            rec = records[piece, role]
            original = frozen['inputs'][piece]
            host.need(rec['original_bytes'] == original['bytes'] and
                      rec['original_sha256'] == rec['restored_original_sha256'] == original['sha256'] and
                      rec['packet'] == 'prepared/' + piece + '/' + role + '.packet',
                      'H24 selected packet/input identity differs')
            if role in ('bsc', 'own-v3', 'own-qf'):
                host.need(dict(bytes=rec['packet_bytes'], sha256=rec['packet_sha256']) ==
                          retained['by_piece'][piece][role], 'H24 legacy packet changed from H23')
            if role == 'bsc':
                host.need(retained['by_piece'][piece][role] == frozen['pieces'][piece],
                          'H24 full bsc reference changed from S0')
    binaries = analysis['binary_hashes']
    host.need(set(binaries) == {'crown2_h23_probe', 'libcrown2_baseline.so'}, 'H24 binary set differs')
    for name, rec in binaries.items():
        path = extracted / 'bin' / name
        host.need(path.is_file() and not path.is_symlink() and path.stat().st_size == rec['bytes'] and
                  host.sha(path) == rec['sha256'], 'H24 binary differs after independent audit')
        with path.open('rb') as stream:
            host.need(stream.read(4) == b'\x7fELF', 'H24 native artifact is not ELF')
    host.save(work / 'cloud-audit.json', dict(**analysis, artifact_sha256=digest,
        analyzer_sha256=host.sha(HERE / 'analyze_h24_cloud.py'), saved_file_inventory=inventory.records))
    context = dict(extracted=str(extracted), probe=str(extracted / 'bin/crown2_h23_probe'),
        inputs=frozen['inputs'], binaries=binaries, artifact_sha256=digest, cloud_source_sha=source,
        calibration_commit=calibration, native_probe_execution_enabled=False)
    return context, records, analysis


def feasible_options(records):
    minimum = {p: min(records[p, r]['packet_bytes'] for r in OWN_ROLES) for p in host.PIECES}
    total = sum(minimum.values())
    options = []
    for piece in host.PIECES:
        for role in OWN_ROLES:
            possible = total - minimum[piece] + records[piece, role]['packet_bytes']
            if possible <= CAP:
                options.append(dict(piece=piece, stem=role, minimum_portfolio_bytes=possible))
    return dict(strict_portfolio_cap=CAP, minimum_portfolio_bytes=total, feasible_options=options,
                novel_feasible=any(r['stem'] in NEW_ROLES for r in options),
                byte_gate='PASS' if total <= CAP else 'MISS')


def make_cell(context, records, piece, role, identifier):
    value = previous.cell(context, records, piece, role, identifier)
    value['lane'] = 'reference' if identifier in ('reference', 'a') else 'candidate'
    return value


def run_pair(context, records, work, identifier, piece, reference, candidate, order, wait):
    a = make_cell(context, records, piece, reference, 'reference')
    b = make_cell(context, records, piece, candidate, 'candidate')
    result = host.run_pair(work, identifier, [a, b] if order else [b, a], wait)
    selected = {v['cell']['id']: v for v in result['selected']}
    return dict(pair_id=identifier, piece=piece, reference_role=reference, candidate_role=candidate,
        reference_ns=selected['reference']['result']['archive_ns'],
        own_ns=selected['candidate']['result']['archive_ns'], interruptions=result['interruptions'],
        result_path=str(work / 'pairs' / identifier / 'result.json'),
        result_sha256=host.sha(work / 'pairs' / identifier / 'result.json'))


def select_portfolio(records, gates, observations, qf_only):
    admitted = {(r['piece'], r['stem']) for r in gates['feasible_options']}
    estimates, options = {}, {}
    for piece in host.PIECES:
        challengers = [r for r in CHALLENGERS if (piece, r) in admitted]
        # The first feasible challenger is fixed before timings are read. Its
        # paired QF reference lane provides the canonical fresh QF estimate.
        if challengers:
            reference_rows = [r for r in observations if r['piece'] == piece and
                              r['candidate_role'] == challengers[0]]
            host.need(len(reference_rows) == 3 and {r['pass_number'] for r in reference_rows} == {1, 2, 3},
                      'H24 canonical QF reference grid is incomplete')
            qf_times = [r['reference_ns'] for r in reference_rows]
            qf_source = dict(kind='first-feasible-challenger reference lane', challenger=challengers[0])
        else:
            reference_rows = [r for r in qf_only if r['piece'] == piece]
            host.need(len(reference_rows) == 3, 'H24 per-piece QF/QF fallback grid is incomplete')
            qf_times = [r['reference_ns'] for r in reference_rows]
            qf_source = dict(kind='fresh QF/QF reference lane')
        n = records[piece, 'own-qf']['original_bytes']
        repeats = host.BYTE_BUDGET // n
        choices = []
        for role in OWN_ROLES:
            if (piece, role) not in admitted:
                continue
            times = qf_times if role == 'own-qf' else [r['own_ns'] for r in observations if
                    r['piece'] == piece and r['candidate_role'] == role]
            host.need(len(times) == 3 and all(type(v) is int and v > 0 for v in times),
                      'H24 option lacks three positive native batch times')
            median = statistics.median(times)
            score = Fraction(median, repeats)
            estimate = dict(piece=piece, stem=role, original_bytes=n, repeats=repeats,
                packet_bytes=records[piece, role]['packet_bytes'], native_batch_ns=times,
                median_batch_ns=median, original_volume_ns=exact(score))
            if role == 'own-qf':
                estimate['reference_source'] = qf_source
            estimates[piece, role] = estimate
            choices.append(role)
        host.need('own-qf' in choices, 'retained QF is not a feasible per-piece fallback')
        options[piece] = choices
    best = None
    examined = admissible = 0
    for roles in itertools.product(*(options[p] for p in host.PIECES)):
        examined += 1
        size = sum(records[p, r]['packet_bytes'] for p, r in zip(host.PIECES, roles))
        if size > CAP:
            continue
        admissible += 1
        score = sum((Fraction(estimates[p, r]['original_volume_ns']['numerator']) /
                     Fraction(estimates[p, r]['original_volume_ns']['denominator'])
                     for p, r in zip(host.PIECES, roles)), Fraction(0))
        key = (score, size, tuple(roles))
        if best is None or key < best[0]:
            best = (key, roles)
    host.need(best is not None, 'H24 has no strict-byte-feasible portfolio')
    key, roles = best
    return dict(status='SELECTED', score='sum(raw three-pass median batch_ns / fixed repeats)',
        no_temporal_reference_normalization=True, strict_portfolio_cap=CAP,
        examined_portfolios=examined, feasible_portfolios=admissible,
        roles_by_piece={p: r for p, r in zip(host.PIECES, roles)}, packet_bytes=key[1],
        original_volume_ns=exact(key[0]), novel_portfolio=any(r != 'own-qf' for r in roles),
        uses_new_entropy=any(r in NEW_ROLES for r in roles),
        tie_rule='fewer complete bytes, then lexicographic role-name tuple in fixed piece order',
        estimates=[estimates[p, r] for p in host.PIECES for r in options[p]])


def confirmation_summary(records, selection, observations):
    comparisons = []
    for reference in ('own-qf', 'bsc'):
        own_sum = reference_sum = Fraction(0)
        pieces = []
        for piece in host.PIECES:
            values = [r for r in observations if r['piece'] == piece and r['reference_role'] == reference]
            host.need(len(values) == 3 and {r['pass_number'] for r in values} == {1, 2, 3},
                      'H24 independent confirmation grid is incomplete')
            own = statistics.median(r['own_ns'] for r in values)
            ref = statistics.median(r['reference_ns'] for r in values)
            n = records[piece, reference]['original_bytes']
            repeats = host.BYTE_BUDGET // n
            own_sum += Fraction(own, repeats)
            reference_sum += Fraction(ref, repeats)
            pieces.append(dict(piece=piece, selected_role=selection['roles_by_piece'][piece],
                reference_role=reference, passes=values, original_bytes=n, repeats=repeats,
                own_median_ns=own, reference_median_ns=ref, throughput_ratio=exact(Fraction(ref, own))))
        ratio = reference_sum / own_sum
        volume = sum(records[p, reference]['original_bytes'] for p in host.PIECES)
        comparisons.append(dict(reference_role=reference, pieces=pieces, original_bytes=volume,
            own_original_volume_ns=exact(own_sum), reference_original_volume_ns=exact(reference_sum),
            throughput_ratio=exact(ratio), own_MBps=exact(Fraction(volume * 1000) / own_sum),
            reference_MBps=exact(Fraction(volume * 1000) / reference_sum)))
    qf = comparisons[0]
    gain = Fraction(qf['throughput_ratio']['numerator']) / Fraction(qf['throughput_ratio']['denominator'])
    passed = selection['novel_portfolio'] and gain >= Fraction(21, 20)
    return dict(status='COMPLETE', comparisons=comparisons, gain_over_qf=exact(gain),
        decision_formula='selected is not all QF and sum(QF median_ns/repeats) / sum(selected median_ns/repeats) >=21/20',
        confirmed_5_percent_gain=passed, verdict='HIT' if passed else 'MISS',
        retain_qf=not passed, strict_packet_bytes=selection['packet_bytes'], strict_cap=CAP)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--known-answer-work', type=Path, required=True)
    parser.add_argument('--cloud-source-sha', required=True)
    parser.add_argument('--calibration-commit', required=True)
    parser.add_argument('--artifacts-sha256', required=True)
    parser.add_argument('--max-admission-wait-seconds', type=int, default=7200)
    args = parser.parse_args()
    for value in (args.cloud_source_sha, args.calibration_commit):
        previous.full_sha(value, 40, 'full H24 source/calibration SHA required')
    host.need(args.calibration_commit == CALIBRATION, 'H24 registration is not the frozen sole-file forecast')
    previous.full_sha(args.artifacts_sha256, 64, 'full H24 artifact SHA required')
    host.need(300 <= args.max_admission_wait_seconds <= 86400, 'invalid bounded quiet wait')
    archive, work = args.artifacts.absolute(), args.work.absolute()
    host.need(archive.is_file() and not archive.is_symlink() and archive.resolve() == archive and
              host.sha(archive) == args.artifacts_sha256, 'canonical retained H24 artifact/hash required')
    host.validate_fresh_work(work)
    git = lambda *a: subprocess.check_output(['git', '-C', str(host.ROOT), *a], text=True).strip()
    source = git('rev-parse', 'HEAD')
    host.need(not git('status', '--porcelain'), 'H24 host sources must be committed and clean')
    for earlier, later in ((previous.PUBLIC_BASE, CALIBRATION), (CALIBRATION, args.cloud_source_sha),
                           (args.cloud_source_sha, source)):
        subprocess.run(['git', '-C', str(host.ROOT), 'merge-base', '--is-ancestor', earlier, later], check=True)
    work.mkdir()
    identity = dict(harness_source_sha=source, cloud_source_sha=args.cloud_source_sha,
        calibration_commit=CALIBRATION, public_base=previous.PUBLIC_BASE,
        legacy_known_answer_source=previous.LEGACY_KNOWN_SOURCE,
        legacy_known_answer_controller_sha256=previous.LEGACY_KNOWN_CONTROLLER_SHA,
        artifacts_sha256=args.artifacts_sha256,
        source_sha256={p.name: host.sha(p) for p in HERE.iterdir() if p.is_file() and
            (p.suffix in ('.py', '.cpp', '.hpp', '.h', '.json', '.md', '.sh') or p.name == 'CMakeLists.txt')})
    status = dict(schema='crown2-h24-host-status-v1', status='STARTED', utc_start=host.utc(),
        identity=identity, own_work=str(work), no_silesia_read_or_retiming=True, benchmark_lock=host.OVH_LOCK,
        timing_started=False, aa_started=False, aa_performed=False, selection_complete=False,
        confirmation_started=False, confirmation_complete=False)
    host.save(work / 'status.json', status)
    try:
        context, records, analysis = validate_cloud(archive, work, args.cloud_source_sha,
            CALIBRATION, args.artifacts_sha256)
        gates = feasible_options(records)
        host.need(all(analysis[k] == gates[k] for k in
            ('strict_portfolio_cap', 'minimum_portfolio_bytes', 'feasible_options', 'novel_feasible', 'byte_gate')),
            'independent H24 strict-byte feasibility differs from cloud audit')
        host.save(work / 'artifact-validation.json', dict(status='PASS', **context))
        host.save(work / 'byte-gates.json', gates)
        status.update(byte_gate=gates['byte_gate'], new_entropy_admitted=gates['novel_feasible'])
        admitted = {(r['piece'], r['stem']) for r in gates['feasible_options']}
        grid = [(p, r) for p in host.PIECES for r in CHALLENGERS if (p, r) in admitted]
        if gates['byte_gate'] != 'PASS' or not grid:
            status.update(status='BYTE_GATE_MISS', verdict='MISS', retain_qf=True, timed_commands=0)
            return 0
        host.need(platform.node() == 'ace-core' and os.name == 'posix', 'H24 speed judge is ace-core only')
        host.need(not os.environ.get('OVH_BENCH_LOCK_HELD') and not any(os.environ.get(k) for k in
            ('LD_PRELOAD', 'LD_AUDIT', 'LD_LIBRARY_PATH')), 'clean outside-lock loader environment required')
        os.sched_setaffinity(0, {15})
        host.need(os.getpriority(os.PRIO_PROCESS, 0) == 0, 'H24 timings require inherited nice0')
        os.environ['CROWN2_COMPACT_EVENTS'] = '1'
        current = host.boundary()
        host.save(work / 'host-start.json', current)
        if current['disk_available_bytes'] < 30000000000:
            raise host.Blocked('H24 free disk is below 30,000,000,000 bytes')
        known = legacy.validate_known_answer(args.known_answer_work, current, CALIBRATION,
            approved_legacy_source=previous.LEGACY_KNOWN_SOURCE)
        host.save(work / 'reused-known-answer.json', known)
        previous.enable_validated_probe(context)
        host.save(work / 'native-probe-admission.json', dict(status='PASS', **context))
        status.update(timing_started=True, aa_started=True)
        host.save(work / 'status.json', status, replace=True)
        previous.aa(context, records, work, args.max_admission_wait_seconds)
        status['aa_performed'] = True
        observations, qf_only = [], []
        for number in (1, 2, 3):
            order = grid if number == 1 else list(reversed(grid)) if number == 2 else grid[len(grid)//2:] + grid[:len(grid)//2]
            for index, (piece, role) in enumerate(order):
                row = run_pair(context, records, work, 'h24-select-p%d-%s-%s' %
                    (number, piece.replace('_', '-'), role), piece, 'own-qf', role,
                    bool((number + index) % 2), args.max_admission_wait_seconds)
                observations.append(dict(row, pass_number=number))
                host.save(work / 'selection-progress.json', dict(status='IN_PROGRESS', observations=observations), replace=True)
        for piece in host.PIECES:
            if any(p == piece for p, unused in grid):
                continue
            for number in (1, 2, 3):
                row = run_pair(context, records, work, 'h24-select-qf-only-p%d-%s' %
                    (number, piece.replace('_', '-')), piece, 'own-qf', 'own-qf', bool(number % 2),
                    args.max_admission_wait_seconds)
                qf_only.append(dict(row, pass_number=number))
            host.save(work / 'selection-qf-only.json', dict(observations=qf_only), replace=True)
        selection = select_portfolio(records, gates, observations, qf_only)
        host.save(work / 'SELECTION.json', selection)
        status.update(selection_complete=True, selected_roles=selection['roles_by_piece'],
            selected_packet_bytes=selection['packet_bytes'], selection_pairs=len(observations) + len(qf_only))
        if selection['novel_portfolio']:
            status['confirmation_started'] = True
            host.save(work / 'status.json', status, replace=True)
            confirmations = []
            confirm_grid = [(p, ref) for p in host.PIECES for ref in ('own-qf', 'bsc')]
            for number in (1, 2, 3):
                order = confirm_grid if number == 1 else list(reversed(confirm_grid)) if number == 2 else \
                    confirm_grid[len(confirm_grid)//2:] + confirm_grid[:len(confirm_grid)//2]
                for index, (piece, reference) in enumerate(order):
                    row = run_pair(context, records, work, 'h24-confirm-%s-p%d-%s' %
                        (reference, number, piece.replace('_', '-')), piece, reference,
                        selection['roles_by_piece'][piece], bool((number + index) % 2),
                        args.max_admission_wait_seconds)
                    confirmations.append(dict(row, pass_number=number))
                    host.save(work / 'confirmation-progress.json', dict(status='IN_PROGRESS', observations=confirmations), replace=True)
            summary = confirmation_summary(records, selection, confirmations)
            status.update(confirmation_complete=True, confirmation_pairs=len(confirmations))
        else:
            summary = dict(status='NOT RUN', reason='selection is all retained QF', verdict='MISS',
                retain_qf=True, confirmed_5_percent_gain=False, comparisons=[])
            status['confirmation_pairs'] = 0
        host.save(work / 'RESULTS.json', summary)
        host.save(work / 'host-end.json', host.boundary())
        pairs = 21 + len(observations) + len(qf_only) + status['confirmation_pairs']
        status.update(status='COMPLETE', verdict=summary['verdict'], retain_qf=summary['retain_qf'],
            aa_pairs=21, timed_pairs=pairs, timed_commands=2*pairs,
            timed_commands_scope='selected CLEAN commands; all WAITING/LOADED attempts remain in receipts')
    except host.Blocked as error:
        status.update(status='BLOCKED', reason=str(error))
    except BaseException as error:
        status.update(status='ERROR', reason=repr(error))
    finally:
        status['utc_end'] = host.utc()
        host.save(work / 'status.json', status, replace=True)
        host.emit(work, 'h24_host_finished', status=status['status'], reason=status.get('reason'))
    return 0 if status['status'] in ('COMPLETE', 'BYTE_GATE_MISS') else 77 if status['status'] == 'BLOCKED' else 1


if __name__ == '__main__':
    raise SystemExit(main())
