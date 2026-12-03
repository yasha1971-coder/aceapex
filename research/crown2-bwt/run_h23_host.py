#!/usr/bin/env python3
"""Audit retained whole H23 archives, then conditionally judge on ace-core.

Import is inert. Exact aggregate packet-byte admission precedes host metadata,
ELF execution permission, known-answer checks and every speed timer. Full native
decodes use the existing external OVH flock/admission/LOADED retry framework.
"""
import argparse
from decimal import Decimal, localcontext
from fractions import Fraction
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess

import analyze_h23_cloud as audit
import run_entropy_host as previous
import run_host as host


HERE = Path(__file__).resolve().parent
PUBLIC_BASE = 'c06876eeeda95a969ddc68026583448c24541072'
LEGACY_KNOWN_SOURCE = '18ee35e35528b8dd476fee6ef654f83463528b12'
LEGACY_KNOWN_CONTROLLER_SHA = 'e77c9feade4e27bc6eaf634cd1b89c54a93dedf2379100d47fd33d8d11e9e312'
ROLES = ('bsc', 'own-v3', 'own-qf')
FAMILIES = ('own-v3', 'own-qf')


def decimal_fraction(value):
    value = Fraction(value)
    with localcontext() as context:
        context.prec = 50
        return str(Decimal(value.numerator) / Decimal(value.denominator))


def full_sha(value, length, reason):
    host.need(isinstance(value, str) and re.fullmatch('[0-9a-f]{%d}' % length, value) is not None,
              reason)
    return value


def reference_lock():
    frozen = host.load(HERE / 'H23_REFERENCE_LOCK.json')
    inputs = host.load(HERE / 'LOCK.json')['selection_set']['inputs']
    host.need(frozen['schema'] == 'crown2-h23-reference-lock-v1' and frozen['inputs'] == inputs and
              set(inputs) == set(host.PIECES) and sum(r['bytes'] for r in inputs.values()) == 41943040,
              'full H23 reference/input lock differs')
    for key in ('s0_source_sha', 's0_calibration_commit'):
        full_sha(frozen[key], 40, 'invalid S0 reference source/registration SHA')
    full_sha(frozen['s0_artifact_sha256'], 64, 'invalid retained S0 artifact SHA')
    host.need(set(frozen['pieces']) == set(host.PIECES), 'full bsc reference piece set differs')
    for piece, rec in frozen['pieces'].items():
        host.need(set(rec) == {'bytes', 'sha256'} and type(rec['bytes']) is int and
                  28 <= rec['bytes'] <= inputs[piece]['bytes'] + 28,
                  'invalid full bsc reference packet byte accounting')
        full_sha(rec['sha256'], 64, 'invalid full bsc reference packet SHA')
    host.need(type(frozen['total_bsc_packet_bytes']) is int and frozen['total_bsc_packet_bytes'] ==
              sum(r['bytes'] for r in frozen['pieces'].values()), 'full bsc reference total differs')
    known = frozen['reference_silesia']
    host.need(known['bytes'] == host.KNOWN_BYTES and known['original_bytes'] == host.SILESIA_N and
              known['original_sha256'] == host.SILESIA_SHA,
              'reference-only Silesia SHA/byte known answer differs')
    full_sha(known['sha256'], 64, 'invalid full bsc reference-only known packet SHA')
    return frozen


def validate_cloud(archive, work, cloud_source, calibration, artifact_sha):
    """Only saved-byte audits and hashing; no host metadata or native execution."""
    host.need(host.sha(archive) == artifact_sha, 'artifact changed before extraction')
    extracted = work / 'artifacts'
    host.safe_extract(archive, extracted, allowed_bin_names=(
        'crown2_h23_probe', 'libcrown2_baseline.so', 'compile_commands.json'))
    host.need(host.sha(archive) == artifact_sha, 'artifact changed during extraction')
    inventory = audit.Artifacts(extracted)
    analysis = audit.analyze(inventory, expected_source=cloud_source, expected_calibration=calibration)
    host.need(analysis['status'] == 'PASS' and analysis['method_gate'] == 'PASS',
              'saved H23 method/artifact audit did not PASS')
    frozen = reference_lock()
    host.need(analysis['inputs'] == frozen['inputs'] and len(analysis['rows']) == 21 and
              analysis['reference_packet_bytes'] == frozen['total_bsc_packet_bytes'],
              'saved H23 full reference/grid/input accounting differs')
    expected = {(piece, role) for piece in host.PIECES for role in ROLES}
    records = {}
    for rec in analysis['rows']:
        key = (rec['piece'], rec['stem'])
        host.need(key in expected and key not in records, 'unknown/duplicate H23 selected representation')
        piece, role = key
        n = frozen['inputs'][piece]['bytes']
        digest = frozen['inputs'][piece]['sha256']
        host.need(rec['original_bytes'] == n and rec['original_sha256'] == digest and
                  rec['restored_original_sha256'] == digest and rec['reference'] is (role == 'bsc') and
                  rec['packet'] == 'prepared/' + piece + '/' + role + '.packet' and
                  rec['restored_original'] == 'prepared/' + piece + '/' + role + '.restored.bin',
                  'H23 selected whole-archive identity differs')
        if role == 'bsc':
            host.need(dict(bytes=rec['packet_bytes'], sha256=rec['packet_sha256']) == frozen['pieces'][piece],
                      'current full bsc packet differs from frozen S0 bytes/SHA')
        else:
            host.need(rec['entropy_id'] == FAMILIES.index(role) and rec['filter'] in (0, 1, 2),
                      'selected H23 own filter/entropy differs')
        records[key] = rec
    host.need(set(records) == expected and len(records) == 21, 'incomplete H23 selected whole-archive grid')
    binaries = analysis['binary_hashes']
    host.need(set(binaries) == {'crown2_h23_probe', 'libcrown2_baseline.so'},
              'unexpected H23 native binary set')
    for name, rec in binaries.items():
        path = extracted / 'bin' / name
        host.need(path.is_file() and not path.is_symlink() and path.stat().st_size == rec['bytes'] and
                  host.sha(path) == rec['sha256'], 'native H23 file differs after saved-data audit')
        with path.open('rb') as stream:
            host.need(stream.read(4) == b'\x7fELF', 'H23 native file is not ELF')
    host.save(work / 'cloud-audit.json', dict(
        **analysis, analyzer_sha256=host.sha(HERE / 'analyze_h23_cloud.py'),
        artifact_sha256=artifact_sha, saved_file_inventory=inventory.records))
    context = dict(extracted=str(extracted), probe=str(extracted / 'bin/crown2_h23_probe'),
                   inputs=frozen['inputs'], binaries=binaries, artifact_sha256=artifact_sha,
                   cloud_source_sha=cloud_source, calibration_commit=calibration,
                   cloud_byte_gate=analysis['byte_gate'], cloud_eligible_families=analysis['eligible_families'],
                   reference_lock_sha256=host.sha(HERE / 'H23_REFERENCE_LOCK.json'),
                   full_bsc_packet_bytes=frozen['total_bsc_packet_bytes'],
                   validated_selected_representations=21, native_probe_execution_enabled=False)
    return context, records


def byte_gates(records, reference_total):
    actual_reference = sum(records[(piece, 'bsc')]['packet_bytes'] for piece in host.PIECES)
    host.need(actual_reference == reference_total, 'full selected reference packet total differs')
    gates = []
    for entropy_id, role in enumerate(FAMILIES):
        own = sum(records[(piece, role)]['packet_bytes'] for piece in host.PIECES)
        pieces = [dict(piece=piece, original_bytes=records[(piece, role)]['original_bytes'],
                       own_packet_bytes=records[(piece, role)]['packet_bytes'],
                       bsc_packet_bytes=records[(piece, 'bsc')]['packet_bytes'],
                       selected_filter=records[(piece, role)]['filter'],
                       transformed_bytes=records[(piece, role)]['transformed_bytes']) for piece in host.PIECES]
        gates.append(dict(stem=role, entropy_id=entropy_id, own_packet_bytes=own,
                          bsc_packet_bytes=reference_total, passed=200 * own <= 201 * reference_total,
                          decision_formula='200*sum(complete_own_bytes)<=201*sum(complete_bsc_bytes)',
                          pieces=pieces))
    return dict(status='PASS' if any(g['passed'] for g in gates) else 'MISS',
                scope='Complete original DEV-2 block archives including every actual frame/header/index byte',
                families=gates)


def enable_validated_probe(context):
    path = Path(context['probe'])
    rec = context['binaries']['crown2_h23_probe']
    host.need(path.is_file() and not path.is_symlink() and path.stat().st_size == rec['bytes'] and
              host.sha(path) == rec['sha256'], 'H23 probe changed before execution admission')
    with path.open('rb') as stream:
        host.need(stream.read(4) == b'\x7fELF', 'H23 probe lacks ELF signature')
    path.chmod(0o755)
    context['native_probe_execution_enabled'] = True


def cell(context, records, piece, role, identifier):
    host.need(context['native_probe_execution_enabled'] is True, 'whole-archive native probe is not admitted')
    rec = records[(piece, role)]
    root = Path(context['extracted'])
    for name, identity in context['binaries'].items():
        binary = root / 'bin' / name
        host.need(binary.is_file() and not binary.is_symlink() and
                  binary.stat().st_size == identity['bytes'] and host.sha(binary) == identity['sha256'],
                  'H23 native binary/library changed before building a frozen cell')
    packet = root / rec['packet']
    original = root / 'prepared' / piece / 'original.bin'
    n = rec['original_bytes']
    host.need(n in (4194304, 8388608) and host.BYTE_BUDGET % n == 0,
              'original H23 piece does not divide fixed batch')
    for path, size, digest in ((packet, rec['packet_bytes'], rec['packet_sha256']),
                               (original, n, rec['original_sha256'])):
        host.need(path.is_file() and not path.is_symlink() and path.resolve().is_relative_to(root) and
                  path.stat().st_size == size and host.sha(path) == digest,
                  'full archive/original changed before building a frozen cell')
    probe = context['probe']
    repeats = host.BYTE_BUDGET // n
    return dict(id=identifier, kind='archive', piece=piece, codec=role,
                lane='reference' if role == 'bsc' else 'candidate', bytes=n, repeats=repeats,
                decoded_bytes=host.BYTE_BUDGET, representation_bytes=rec['packet_bytes'],
                probe=probe, packet=str(packet), original=str(original),
                probe_sha256=context['binaries']['crown2_h23_probe']['sha256'],
                packet_sha256=rec['packet_sha256'], original_sha256=rec['original_sha256'],
                command=['taskset', '-c', '0', probe, 'bench', str(packet), str(original), str(repeats),
                         role, 'ace-core'])


def aa(context, records, work, wait):
    rows = []
    for piece in host.PIECES:
        lanes = {'a': [], 'b': []}
        for number in (1, 2, 3):
            cells = [cell(context, records, piece, 'bsc', lane) for lane in ('a', 'b')]
            if number % 2 == 0:
                cells.reverse()
            pair = host.run_pair(work, 'archive-aa-%s-p%d' % (piece.replace('_', '-'), number), cells, wait)
            for selected in pair['selected']:
                lanes[selected['cell']['id']].append(selected['result']['archive_ns'])
        medians = {lane: statistics.median(values) for lane, values in lanes.items()}
        high, low = max(medians.values()), min(medians.values())
        host.need(type(high) is int and type(low) is int and low > 0, 'invalid full archive A/A medians')
        row = dict(piece=piece, lane_ns=lanes, medians_ns=medians, passed=100 * high < 105 * low,
                   relative_difference=decimal_fraction(Fraction(high, low) - 1),
                   decision_formula='100*max(medianA,medianB)<105*min(medianA,medianB)')
        rows.append(row)
        host.save(work / ('archive-aa-' + piece + '.json'), row)
        host.need(row['passed'], 'full bsc A/A >=5%; method invalid; no main timings')
    host.save(work / 'archive-aa-control.json', dict(status='PASS', pieces=rows))


def summarize(gates, observations):
    results, eligible = [], []
    for gate in gates['families']:
        if not gate['passed']:
            continue
        role = gate['stem']
        pieces, product, minimum = [], Fraction(1), None
        own_total_ns = reference_total_ns = 0
        own_original_ns = reference_original_ns = Fraction(0)
        original_total = 0
        for piece in host.PIECES:
            values = [row for row in observations if row['stem'] == role and row['piece'] == piece]
            host.need(len(values) == 3 and {v['pass_number'] for v in values} == {1, 2, 3},
                      'incomplete H23 three-pass original-block grid')
            reference = statistics.median(v['reference_ns'] for v in values)
            own = statistics.median(v['own_ns'] for v in values)
            host.need(type(reference) is int and type(own) is int and reference > 0 and own > 0,
                      'H23 median full-archive batch is not a positive integer')
            n = next(p['original_bytes'] for p in gate['pieces'] if p['piece'] == piece)
            repeats = host.BYTE_BUDGET // n
            ratio = Fraction(reference, own)
            product *= ratio
            minimum = ratio if minimum is None else min(minimum, ratio)
            original_total += n
            own_total_ns += own
            reference_total_ns += reference
            own_original_ns += Fraction(own, repeats)
            reference_original_ns += Fraction(reference, repeats)
            pieces.append(dict(piece=piece, passes=values, original_bytes=n, repeats=repeats,
                               median_batch_decoded_bytes=host.BYTE_BUDGET,
                               reference_median_ns=reference, own_median_ns=own,
                               ratio=decimal_fraction(ratio), ratio_numerator=ratio.numerator,
                               ratio_denominator=ratio.denominator,
                               reference_MBps=decimal_fraction(Fraction(host.BYTE_BUDGET * 1000, reference)),
                               own_MBps=decimal_fraction(Fraction(host.BYTE_BUDGET * 1000, own))))
        host.need(original_total == 41943040, 'full archive original-volume total differs')
        with localcontext() as context:
            context.prec = 50
            geometric = str((Decimal(product.numerator) / Decimal(product.denominator)) **
                            (Decimal(1) / len(host.PIECES)))
        floor_pass = minimum >= Fraction(19, 20)
        aggregate = dict(
            original_volume=dict(decoded_bytes=original_total,
                scope='41943040 original bytes / sum(each three-pass median batch ns / fixed repeats)',
                own_ns_exact=dict(numerator=own_original_ns.numerator, denominator=own_original_ns.denominator),
                reference_ns_exact=dict(numerator=reference_original_ns.numerator,
                                        denominator=reference_original_ns.denominator),
                own_MBps=decimal_fraction(Fraction(original_total * 1000) / own_original_ns),
                reference_MBps=decimal_fraction(Fraction(original_total * 1000) / reference_original_ns)),
            fixed_batches=dict(decoded_bytes=len(host.PIECES) * host.BYTE_BUDGET,
                scope='seven equal 64MiB original-byte batches / sum(seven three-pass median batch times)',
                own_ns=own_total_ns, reference_ns=reference_total_ns,
                own_MBps=decimal_fraction(Fraction(len(host.PIECES) * host.BYTE_BUDGET * 1000, own_total_ns)),
                reference_MBps=decimal_fraction(Fraction(len(host.PIECES) * host.BYTE_BUDGET * 1000,
                                                        reference_total_ns))))
        row = dict(stem=role, entropy_id=gate['entropy_id'], own_packet_bytes=gate['own_packet_bytes'],
                   bsc_packet_bytes=gate['bsc_packet_bytes'], geometric_mean_ratio=geometric,
                   score_product_numerator=str(product.numerator), score_product_denominator=str(product.denominator),
                   minimum_ratio=decimal_fraction(minimum),
                   minimum_ratio_exact=dict(numerator=minimum.numerator, denominator=minimum.denominator),
                   minimum_095_pass=floor_pass, strictly_faster_geomean=product > 1,
                   hypothesis_hit=floor_pass and product > 1, pieces=pieces, aggregate=aggregate)
        results.append(row)
        if floor_pass:
            eligible.append((product, gate['own_packet_bytes'], gate['entropy_id'], row))
    best = sorted(eligible, key=lambda item: (-item[0], item[1], item[2]))[0][-1] if eligible else None
    return dict(status='COMPLETE', byte_gate='PASS', families=results,
                selected_family=best['stem'] if best else None,
                hypothesis_verdict='HIT' if best and best['hypothesis_hit'] else 'MISS',
                speed_gate='PASS' if best and best['hypothesis_hit'] else 'SPEED_MISS',
                eligible_family_count=len(eligible),
                selection='aggregate bytePASS and every original piece ratio>=19/20, then max exact '
                          'product of seven median bsc/own ratios; ties packet bytes then Entropy ID',
                measured_scope='complete original DEV-2 block archives',
                measured_host='ace-core AMD EPYC 4344P', input_residency='RAM',
                no_silesia_or_whole_silesia_crown_claim=True)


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
        full_sha(value, 40, 'full H23 cloud/calibration source SHA required')
    full_sha(args.artifacts_sha256, 64, 'full retained H23 artifact SHA256 required')
    host.need(300 <= args.max_admission_wait_seconds <= 86400, 'invalid bounded admission wait')
    archive = args.artifacts.absolute()
    host.need(archive.is_file() and not archive.is_symlink() and archive.resolve() == archive,
              'regular canonical H23 artifact required')
    host.need(host.sha(archive) == args.artifacts_sha256, 'transport artifact SHA differs')
    work = args.work.absolute()
    host.validate_fresh_work(work)
    git = lambda *values: subprocess.check_output(
        ['git', '-C', str(host.ROOT), *values], text=True).strip()
    source = git('rev-parse', 'HEAD')
    host.need(not git('status', '--porcelain'), 'H23 host harness must be committed and clean')
    for earlier, later in ((PUBLIC_BASE, args.calibration_commit), (args.calibration_commit, source),
                           (args.calibration_commit, args.cloud_source_sha), (args.cloud_source_sha, source)):
        subprocess.run(['git', '-C', str(host.ROOT), 'merge-base', '--is-ancestor', earlier, later], check=True)
    source_hashes = {p.name: host.sha(p) for p in HERE.iterdir() if p.is_file() and
                     (p.suffix in ('.py', '.cpp', '.hpp', '.h', '.json', '.md', '.sh') or
                      p.name == 'CMakeLists.txt')}
    work.mkdir()
    status = dict(schema='crown2-h23-host-status-v1', status='STARTED', utc_start=host.utc(),
                  identity=dict(harness_source_sha=source, calibration_commit=args.calibration_commit,
                                cloud_source_sha=args.cloud_source_sha, public_base=PUBLIC_BASE,
                                legacy_known_answer_source=LEGACY_KNOWN_SOURCE,
                                legacy_known_answer_controller_sha256=LEGACY_KNOWN_CONTROLLER_SHA,
                                artifacts_sha256=args.artifacts_sha256, source_sha256=source_hashes),
                  no_silesia_read_or_retiming=True, byte_gate='PENDING', own_work=str(work),
                  benchmark_lock=host.OVH_LOCK, timing_started=False,
                  aa_started=False, aa_performed=False)
    host.save(work / 'status.json', status)
    try:
        context, records = validate_cloud(archive, work, args.cloud_source_sha,
                                          args.calibration_commit, args.artifacts_sha256)
        host.save(work / 'artifact-validation.json', dict(status='PASS', **context))
        gates = byte_gates(records, context['full_bsc_packet_bytes'])
        host.need(context['cloud_byte_gate'] == gates['status'] and
                  context['cloud_eligible_families'] == [g['stem'] for g in gates['families'] if g['passed']],
                  'independent H23 cloud/host aggregate byte admission differs')
        host.save(work / 'byte-gates.json', gates)
        status['byte_gate'] = gates['status']
        if gates['status'] == 'MISS':
            status.update(status='BYTE_GATE_MISS', hypothesis_verdict='MISS', speed_gate='NOT RUN',
                          timed_pairs=0, timed_commands=0)
            return 0
        # No host identity/load metadata, chmod, known-answer check or native
        # command above this point; a byte rejection cannot launch a timer.
        host.need(platform.node() == 'ace-core' and os.name == 'posix', 'H23 speed judge is ace-core only')
        host.need(not os.environ.get('OVH_BENCH_LOCK_HELD') and not any(os.environ.get(key) for key in
                  ('LD_PRELOAD', 'LD_AUDIT', 'LD_LIBRARY_PATH')), 'clean outside-lock loader environment required')
        os.sched_setaffinity(0, {15})
        host.need(os.getpriority(os.PRIO_PROCESS, 0) == 0, 'H23 controller/children must inherit nice0')
        os.environ['CROWN2_COMPACT_EVENTS'] = '1'
        current_host = host.boundary()
        host.save(work / 'host-start.json', current_host)
        if current_host['disk_available_bytes'] < 30000000000:
            raise host.Blocked('host-start disk availability is below 30,000,000,000 bytes')
        known = previous.validate_known_answer(args.known_answer_work, current_host, args.calibration_commit,
                                               approved_legacy_source=LEGACY_KNOWN_SOURCE)
        host.save(work / 'reused-known-answer.json', known)
        enable_validated_probe(context)
        host.save(work / 'native-probe-admission.json', dict(status='PASS', **context))
        status.update(aa_started=True, timing_started=True)
        host.save(work / 'status.json', status, replace=True)
        aa(context, records, work, args.max_admission_wait_seconds)
        status['aa_performed'] = True
        host.save(work / 'status.json', status, replace=True)
        admitted = [g for g in gates['families'] if g['passed']]
        grid = [(piece, gate['stem']) for piece in host.PIECES for gate in admitted]
        observations = []
        for number in (1, 2, 3):
            order = grid if number == 1 else list(reversed(grid)) if number == 2 else \
                grid[len(grid) // 2:] + grid[:len(grid) // 2]
            for index, (piece, role) in enumerate(order):
                identifier = 'archive-main-p%d-%s-%s' % (number, piece.replace('_', '-'), role)
                reference = cell(context, records, piece, 'bsc', 'reference')
                candidate_cell = cell(context, records, piece, role, 'candidate')
                cells = [reference, candidate_cell] if (number + index) % 2 else [candidate_cell, reference]
                pair = host.run_pair(work, identifier, cells, args.max_admission_wait_seconds)
                selected = {row['cell']['id']: row for row in pair['selected']}
                observations.append(dict(pair_id=identifier, piece=piece, stem=role, pass_number=number,
                    reference_ns=selected['reference']['result']['archive_ns'],
                    own_ns=selected['candidate']['result']['archive_ns'], interruptions=pair['interruptions'],
                    result_path=str(work / 'pairs' / identifier / 'result.json'),
                    result_sha256=host.sha(work / 'pairs' / identifier / 'result.json')))
                host.save(work / 'primary-progress.json', dict(status='IN_PROGRESS', observations=observations), replace=True)
        summary = summarize(gates, observations)
        host.save(work / 'RESULTS.json', summary)
        host.save(work / 'host-end.json', host.boundary())
        status.update(status='COMPLETE', hypothesis_verdict=summary['hypothesis_verdict'],
                      speed_gate=summary['speed_gate'], selected_family=summary['selected_family'],
                      primary_pairs=len(observations), aa_pairs=21, timed_pairs=len(observations) + 21,
                      timed_commands=2 * (len(observations) + 21),
                      timed_commands_scope='selected CLEAN commands; all LOADED/WAITING attempts remain in receipts',
                      interrupted_pairs=sum(row['interruptions'] > 0 for row in observations))
    except host.Blocked as error:
        status.update(status='BLOCKED', reason=str(error))
    except BaseException as error:
        status.update(status='ERROR', reason=repr(error))
    finally:
        status['utc_end'] = host.utc()
        host.save(work / 'status.json', status, replace=True)
        host.emit(work, 'h23_host_finished', status=status['status'], reason=status.get('reason'))
    return 0 if status['status'] in ('COMPLETE', 'BYTE_GATE_MISS') else 77 if status['status'] == 'BLOCKED' else 1


if __name__ == '__main__':
    raise SystemExit(main())
