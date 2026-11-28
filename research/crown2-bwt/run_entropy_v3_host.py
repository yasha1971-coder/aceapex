#!/usr/bin/env python3
"""CROWN-2 H22c: audit retained C4 bytes, then conditionally time on ace-core.

No work occurs on import. The saved-data auditor validates the complete 35-cell
artifact; existing host helpers retain all OVH lock/admission/retry semantics.
The completed H21 known answer is reused without opening or retiming Silesia.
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

import analyze_entropy_v3_cloud as audit
import run_entropy_host as previous
import run_host as host


HERE = Path(__file__).resolve().parent
PUBLIC_BASE = 'c06876eeeda95a969ddc68026583448c24541072'
LEGACY_KNOWN_SOURCE = '18ee35e35528b8dd476fee6ef654f83463528b12'
LEGACY_KNOWN_CONTROLLER_SHA = 'e77c9feade4e27bc6eaf634cd1b89c54a93dedf2379100d47fd33d8d11e9e312'
CONFIGS = tuple((groups, shift) for groups in (16, 256) for shift in (5, 7))
STEMS = ('qlfc',) + tuple('own-g%d-u%d' % cfg for cfg in CONFIGS)


def configuration(stem):
    if stem == 'qlfc':
        return None
    match = re.fullmatch(r'own-g(16|256)-u(5|7)', stem)
    host.need(match is not None, 'unknown entropy-v3 configuration')
    return dict(front_char_groups=int(match[1]), update_shift=int(match[2]))


def validate_cloud(archive, work, cloud_sha, calibration_commit, archive_sha):
    """Read-only native artifact audit; no codec, perf counter or timer is run."""
    host.need(host.sha(archive) == archive_sha, 'artifact changed before extraction')
    extracted = work / 'artifacts'
    host.safe_extract(archive, extracted, allowed_bin_names=(
        'crown2_entropy_v3_probe', 'libcrown2_baseline.so', 'compile_commands.json'))
    host.need(host.sha(archive) == archive_sha, 'artifact changed during extraction')
    inventory = audit.Artifacts(extracted)
    analysis = audit.analyze(inventory, expected_source=cloud_sha,
                             expected_calibration=calibration_commit)
    host.need(analysis['status'] == 'PASS' and analysis['method_gate'] == 'PASS',
              'saved H22c method/artifact audit did not PASS')
    host.need(analysis['reference_packet_bytes'] == 12265603 and
              len(analysis['rows']) == 35 and analysis['inputs'] ==
              host.load(HERE / 'LOCK.json')['selection_set']['inputs'],
              'audited H22c reference/grid/LOCK differs')
    result_path = extracted / 'evidence/cloud-result.json'
    saved = inventory.json('evidence/cloud-result.json')
    expected = {(piece, stem) for piece in host.PIECES for stem in STEMS}
    records = {(rec['piece'], Path(rec['packet']).stem): rec
               for rec in saved['representations']}
    host.need(set(records) == expected and len(saved['representations']) == len(records) == 35,
              'audited H22c representation grid differs')
    binaries = analysis['binary_hashes']
    host.need(set(binaries) == {'crown2_entropy_v3_probe', 'libcrown2_baseline.so'},
              'unexpected H22c native binary set')
    for name, rec in binaries.items():
        path = extracted / 'bin' / name
        host.need(path.is_file() and not path.is_symlink() and path.stat().st_size == rec['bytes'] and
                  host.sha(path) == rec['sha256'], 'native binary differs after saved-data audit')
        with path.open('rb') as stream:
            host.need(stream.read(4) == b'\x7fELF', 'native binary is not ELF')
    host.save(work / 'cloud-audit.json', dict(
        **analysis, analyzer_sha256=host.sha(HERE / 'analyze_entropy_v3_cloud.py'),
        artifact_sha256=archive_sha, saved_file_inventory=inventory.records))
    context = dict(extracted=str(extracted), probe=str(extracted / 'bin/crown2_entropy_v3_probe'),
                   inputs=analysis['inputs'], binaries=binaries, artifact_sha256=archive_sha,
                   cloud_result_sha256=host.sha(result_path), cloud_source_sha=cloud_sha,
                   calibration_commit=calibration_commit, cloud_byte_gate=analysis['byte_gate'],
                   validated_representation_count=35, validated_instruction_rows=35,
                   instruction_counter=analysis['instruction_counter'],
                   instruction_grid_status=analysis['instruction_grid_status'],
                   skipped_instruction_cells=analysis['skipped_instruction_cells'],
                   native_probe_execution_enabled=False)
    return context, records


def byte_gates(records):
    reference_total = sum(records[(piece, 'qlfc')]['bytes'] for piece in host.PIECES)
    host.need(reference_total == 12265603, 'registered QLFC total differs')
    gates = []
    for cfg in CONFIGS:
        stem = 'own-g%d-u%d' % cfg
        own_total = sum(records[(piece, stem)]['bytes'] for piece in host.PIECES)
        pieces = [dict(piece=piece, own_bytes=records[(piece, stem)]['bytes'],
                       qlfc_bytes=records[(piece, 'qlfc')]['bytes'],
                       original_bytes=records[(piece, stem)]['original_bytes'],
                       own_raw=records[(piece, stem)]['raw_fallback'],
                       qlfc_raw=records[(piece, 'qlfc')]['raw_fallback']) for piece in host.PIECES]
        gates.append(dict(configuration=configuration(stem), stem=stem, own_bytes=own_total,
                          qlfc_bytes=reference_total, passed=200 * own_total <= 201 * reference_total,
                          decision_formula='200*sum(own_packet_bytes)<=201*sum(qlfc_packet_bytes)',
                          pieces=pieces))
    return dict(status='PASS' if any(g['passed'] for g in gates) else 'MISS',
                full_packet_overhead_bytes=32, conceptual_wrapper_bytes_added_again=0,
                configurations=gates)


def enable_validated_probe(context):
    """The extractor knows the old probe names; v3 is enabled only after audit."""
    path = Path(context['probe'])
    rec = context['binaries']['crown2_entropy_v3_probe']
    host.need(path.is_file() and not path.is_symlink() and path.stat().st_size == rec['bytes'] and
              host.sha(path) == rec['sha256'], 'v3 probe changed before execution admission')
    with path.open('rb') as stream:
        host.need(stream.read(4) == b'\x7fELF', 'v3 probe lacks ELF signature')
    path.chmod(0o755)
    context['native_probe_execution_enabled'] = True


def decimal_fraction(value):
    with localcontext() as ctx:
        ctx.prec = 50
        return str(Decimal(value.numerator) / Decimal(value.denominator))


def summarize(gates, observations):
    results, eligible = [], []
    for gate in gates['configurations']:
        if not gate['passed']:
            continue
        cfg, stem = gate['configuration'], gate['stem']
        pieces, product, minimum = [], Fraction(1), None
        original_bytes = 0
        own_original_ns, reference_original_ns = Fraction(0), Fraction(0)
        own_batch_ns = reference_batch_ns = 0
        gate_pieces = {p['piece']: p for p in gate['pieces']}
        for piece in host.PIECES:
            values = [row for row in observations if row['stem'] == stem and row['piece'] == piece]
            host.need(len(values) == 3 and {v['pass_number'] for v in values} == {1, 2, 3},
                      'incomplete three-pass entropy-v3 grid')
            reference = statistics.median(v['reference_ns'] for v in values)
            own = statistics.median(v['own_ns'] for v in values)
            host.need(type(reference) is int and type(own) is int and reference > 0 and own > 0,
                      'median entropy-v3 batch is not a positive integer')
            n = gate_pieces[piece]['original_bytes']
            host.need(host.BYTE_BUDGET % n == 0, 'piece does not divide fixed batch')
            repeats = host.BYTE_BUDGET // n
            own_repeat, reference_repeat = Fraction(own, repeats), Fraction(reference, repeats)
            original_bytes += n
            own_original_ns += own_repeat
            reference_original_ns += reference_repeat
            own_batch_ns += own
            reference_batch_ns += reference
            ratio = Fraction(reference, own)
            product *= ratio
            minimum = ratio if minimum is None else min(minimum, ratio)
            pieces.append(dict(piece=piece, passes=values, reference_median_ns=reference,
                               own_median_ns=own, original_bytes=n, repeats=repeats,
                               median_batch_decoded_bytes=host.BYTE_BUDGET,
                               per_repeat_scope='median of three batch times divided by fixed repeats; '
                                                'not a median of individual repeats',
                               reference_ns_per_repeat=decimal_fraction(reference_repeat),
                               own_ns_per_repeat=decimal_fraction(own_repeat),
                               reference_ns_per_repeat_exact=dict(numerator=reference_repeat.numerator,
                                                                  denominator=reference_repeat.denominator),
                               own_ns_per_repeat_exact=dict(numerator=own_repeat.numerator,
                                                            denominator=own_repeat.denominator),
                               ratio=decimal_fraction(ratio), ratio_numerator=ratio.numerator,
                               ratio_denominator=ratio.denominator,
                               reference_MBps=decimal_fraction(Fraction(host.BYTE_BUDGET * 1000, reference)),
                               own_MBps=decimal_fraction(Fraction(host.BYTE_BUDGET * 1000, own))))
        host.need(original_bytes == 41943040, 'wrong aggregate original DEV-2 volume')
        with localcontext() as ctx:
            ctx.prec = 50
            geometric = str((Decimal(product.numerator) / Decimal(product.denominator)) **
                            (Decimal(1) / len(host.PIECES)))
        minimum_pass = minimum >= Fraction(19, 20)
        aggregate = dict(
            original_volume=dict(decoded_bytes=original_bytes,
                scope='41943040 bytes divided by sum of each three-pass median batch ns / fixed repeats',
                own_ns_exact=dict(numerator=own_original_ns.numerator, denominator=own_original_ns.denominator),
                reference_ns_exact=dict(numerator=reference_original_ns.numerator,
                                        denominator=reference_original_ns.denominator),
                own_MBps=decimal_fraction(Fraction(original_bytes * 1000) / own_original_ns),
                reference_MBps=decimal_fraction(Fraction(original_bytes * 1000) / reference_original_ns)),
            fixed_batches=dict(decoded_bytes=len(host.PIECES) * host.BYTE_BUDGET,
                scope='seven equal 64 MiB batches divided by sum of the seven three-pass median batch times',
                own_ns=own_batch_ns, reference_ns=reference_batch_ns,
                own_MBps=decimal_fraction(Fraction(len(host.PIECES) * host.BYTE_BUDGET * 1000, own_batch_ns)),
                reference_MBps=decimal_fraction(Fraction(len(host.PIECES) * host.BYTE_BUDGET * 1000,
                                                        reference_batch_ns))))
        row = dict(configuration=cfg, stem=stem, own_bytes=gate['own_bytes'], qlfc_bytes=gate['qlfc_bytes'],
                   geometric_mean_ratio=geometric, score_product_numerator=str(product.numerator),
                   score_product_denominator=str(product.denominator), minimum_ratio=decimal_fraction(minimum),
                   minimum_ratio_exact=dict(numerator=minimum.numerator, denominator=minimum.denominator),
                   minimum_095_pass=minimum_pass, strictly_faster_geomean=product > 1,
                   hypothesis_hit=minimum_pass and product > 1, pieces=pieces, aggregate=aggregate)
        results.append(row)
        if minimum_pass:
            eligible.append((product, gate['own_bytes'], cfg['front_char_groups'], cfg['update_shift'], row))
    best = sorted(eligible, key=lambda value: (-value[0], value[1], value[2], value[3]))[0][-1] \
        if eligible else None
    return dict(status='COMPLETE', byte_gate='PASS', configurations=results,
                selected_configuration=best['configuration'] if best else None,
                hypothesis_verdict='HIT' if best and best['hypothesis_hit'] else 'MISS',
                speed_gate='PASS' if best and best['hypothesis_hit'] else 'SPEED_MISS',
                eligible_configuration_count=len(eligible),
                selection='bytePASS and min>=19/20, then max exact product of seven median reference/own '
                          'ratios; ties bytes, front_char_groups, update_shift',
                measured_host='ace-core AMD EPYC 4344P', input_residency='RAM',
                no_whole_codec_or_crown_claim=True)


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
    host.need(platform.node() == 'ace-core' and os.name == 'posix',
              'H22c speed controller is ace-core only')
    host.need(not os.environ.get('OVH_BENCH_LOCK_HELD') and not any(os.environ.get(key) for key in
              ('LD_PRELOAD', 'LD_AUDIT', 'LD_LIBRARY_PATH')), 'outside-lock clean loader environment required')
    os.sched_setaffinity(0, {15})
    host.need(os.getpriority(os.PRIO_PROCESS, 0) == 0, 'controller/children must inherit nice0')
    os.environ['CROWN2_COMPACT_EVENTS'] = '1'
    for value in (args.calibration_commit, args.cloud_source_sha):
        host.need(re.fullmatch('[0-9a-f]{40}', value) is not None, 'full source/calibration SHA required')
    host.need(re.fullmatch('[0-9a-f]{64}', args.artifacts_sha256) is not None,
              'full artifact SHA256 required')
    host.need(300 <= args.max_admission_wait_seconds <= 86400, 'invalid bounded admission wait')
    archive = args.artifacts.absolute()
    host.need(archive.is_file() and not archive.is_symlink() and archive.resolve() == archive,
              'regular canonical cloud artifact required')
    host.need(host.sha(archive) == args.artifacts_sha256, 'transport artifact SHA differs')
    work = args.work.absolute()
    host.validate_fresh_work(work)
    git = lambda *values: subprocess.check_output(
        ['git', '-C', str(host.ROOT), *values], text=True).strip()
    source = git('rev-parse', 'HEAD')
    host.need(not git('status', '--porcelain'), 'H22c host harness must be committed and clean')
    for earlier, later in ((PUBLIC_BASE, args.calibration_commit), (args.calibration_commit, source),
                           (args.calibration_commit, args.cloud_source_sha), (args.cloud_source_sha, source)):
        subprocess.run(['git', '-C', str(host.ROOT), 'merge-base', '--is-ancestor', earlier, later], check=True)
    source_hashes = {path.name: host.sha(path) for path in HERE.iterdir() if path.is_file() and
                     (path.suffix in ('.py', '.cpp', '.hpp', '.h', '.json', '.md', '.sh') or
                      path.name == 'CMakeLists.txt')}
    work.mkdir()
    status = dict(schema='crown2-h22c-host-status-v1', status='STARTED', utc_start=host.utc(),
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
        gates = byte_gates(records)
        host.need(context['cloud_byte_gate'] == gates['status'], 'independent cloud/host byte gate disagrees')
        host.save(work / 'byte-gates.json', gates)
        status['byte_gate'] = gates['status']
        if gates['status'] == 'MISS':
            status.update(status='BYTE_GATE_MISS', hypothesis_verdict='MISS', speed_gate='NOT RUN',
                          timed_pairs=0, timed_commands=0)
            return 0
        current_host = host.boundary()
        host.save(work / 'host-start.json', current_host)
        if current_host['disk_available_bytes'] < 30000000000:
            raise host.Blocked('host-start disk availability is below 30,000,000,000 bytes')
        known = previous.validate_known_answer(args.known_answer_work, current_host, args.calibration_commit,
                                               approved_legacy_source=LEGACY_KNOWN_SOURCE)
        host.save(work / 'reused-known-answer.json', known)
        enable_validated_probe(context)
        host.save(work / 'native-probe-admission.json', dict(status='PASS', **context))
        # previous.aa/cell are configuration-neutral: the validated record and
        # context supply the v3 packet, FRONT/model configuration, probe and byte hashes.
        status.update(aa_started=True, timing_started=True)
        host.save(work / 'status.json', status, replace=True)
        previous.aa(context, records, work, args.max_admission_wait_seconds)
        status['aa_performed'] = True
        host.save(work / 'status.json', status, replace=True)
        admitted = [gate for gate in gates['configurations'] if gate['passed']]
        grid = [(piece, gate['stem']) for piece in host.PIECES for gate in admitted]
        observations = []
        for number in (1, 2, 3):
            order = grid if number == 1 else list(reversed(grid)) if number == 2 else \
                grid[len(grid) // 2:] + grid[:len(grid) // 2]
            for index, (piece, stem) in enumerate(order):
                identifier = 'entropy-v3-main-p%d-%s-%s' % (number, piece.replace('_', '-'), stem)
                reference = previous.cell(context, records, piece, 'qlfc', 'reference')
                candidate = previous.cell(context, records, piece, stem, 'candidate')
                cells = [reference, candidate] if (number + index) % 2 else [candidate, reference]
                pair = host.run_pair(work, identifier, cells, args.max_admission_wait_seconds)
                selected = {row['cell']['id']: row for row in pair['selected']}
                observations.append(dict(pair_id=identifier, piece=piece, stem=stem, pass_number=number,
                    reference_ns=selected['reference']['result']['entropy_ns'],
                    own_ns=selected['candidate']['result']['entropy_ns'], interruptions=pair['interruptions'],
                    result_path=str(work / 'pairs' / identifier / 'result.json'),
                    result_sha256=host.sha(work / 'pairs' / identifier / 'result.json')))
                host.save(work / 'primary-progress.json', dict(status='IN_PROGRESS', observations=observations),
                          replace=True)
        summary = summarize(gates, observations)
        host.save(work / 'RESULTS.json', summary)
        host.save(work / 'host-end.json', host.boundary())
        status.update(status='COMPLETE', hypothesis_verdict=summary['hypothesis_verdict'],
                      speed_gate=summary['speed_gate'], selected_configuration=summary['selected_configuration'],
                      primary_pairs=len(observations), aa_pairs=21, timed_pairs=len(observations) + 21,
                      timed_commands=2 * (len(observations) + 21),
                      timed_commands_scope='selected CLEAN commands; all LOADED/WAITING attempts remain in pair receipts',
                      interrupted_pairs=sum(row['interruptions'] > 0 for row in observations))
    except host.Blocked as error:
        status.update(status='BLOCKED', reason=str(error))
    except BaseException as error:
        status.update(status='ERROR', reason=repr(error))
    finally:
        status['utc_end'] = host.utc()
        host.save(work / 'status.json', status, replace=True)
        host.emit(work, 'entropy_v3_host_finished', status=status['status'], reason=status.get('reason'))
    return 0 if status['status'] in ('COMPLETE', 'BYTE_GATE_MISS') else 77 if status['status'] == 'BLOCKED' else 1


if __name__ == '__main__':
    raise SystemExit(main())
