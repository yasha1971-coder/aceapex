#!/usr/bin/env python3
"""CROWN-2 H2.2 saved-data byte gate and registered paired ace-core timings.

No work occurs on import. The shared host helper retains its OVH lock/admission/
retry rules. Silesia is never opened or retimed by this controller: it validates
and reuses the completed H2.1 known-answer evidence instead.
"""
import argparse
from decimal import Decimal, localcontext
from fractions import Fraction
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import statistics
import struct
import subprocess

import run_host as host
from analyze_entropy_cloud import read_var


HERE = Path(__file__).resolve().parent
CONFIGS = tuple((chunk, contexts) for chunk in (4096, 16384, 65536) for contexts in (1, 2))
STEMS = ('qlfc',) + tuple('own-t%d-c%d' % cfg for cfg in CONFIGS)
HOST_KEYS = ('hostname', 'cpu', 'kernel', 'governor', 'pinned_core', 'timed_threads',
             'logical_cpus', 'nproc', 'controller_core', 'controller_nice')
COUNTER_ERRORS = {
    'entropy_probe: cloud instructions counter unavailable',
    'entropy_probe: start instructions counter',
    'entropy_probe: stop instructions counter',
    'entropy_probe: read instructions counter',
}


def configuration(stem):
    if stem == 'qlfc':
        return None
    match = re.fullmatch(r'own-t(4096|16384|65536)-c([12])', stem)
    host.need(match is not None, 'unknown entropy configuration')
    return dict(token_chunk=int(match[1]), contexts=int(match[2]))


def relative_file(root, name):
    path = root / name
    host.need(not Path(name).is_absolute() and path.resolve().is_relative_to(root.resolve()) and
              path.is_file() and not path.is_symlink(), 'unsafe/missing artifact file: ' + str(name))
    return path


def validate_cloud(archive, work, cloud_sha, calibration_commit):
    lock = host.load(HERE / 'LOCK.json')
    inputs = lock['selection_set']['inputs']
    host.need(set(inputs) == set(host.PIECES) and sum(r['bytes'] for r in inputs.values()) == 41943040,
              'wrong DEV-2 LOCK')
    extracted = work / 'artifacts'
    host.safe_extract(archive, extracted,
                      allowed_bin_names=('crown2_entropy_probe', 'libcrown2_baseline.so', 'compile_commands.json'))
    path = extracted / 'evidence/cloud-result.json'
    result = host.load(path)
    host.need(result['schema'] == 'crown2-h22-cloud-result-v1' and result['stage'] == 'h22' and
              result['status'] == 'PASS' and result['method_gate'] == 'PASS', 'cloud H2.2 method did not PASS')
    host.need(result['source_sha'] == cloud_sha and result['calibration_commit'] == calibration_commit,
              'cloud source/calibration identity differs')
    host.need(result['inputs']['source_sha'] == cloud_sha and result['inputs']['inputs'] == inputs and
              result['inputs']['calibration_commit'] == calibration_commit and
              result['lock_sha256'] == host.sha(HERE / 'LOCK.json'),
              'cloud input manifest differs from DEV-2 LOCK')
    binaries = result['binaries']
    host.need(set(binaries) == {'crown2_entropy_probe', 'libcrown2_baseline.so'}, 'wrong H2.2 binary set')
    for name, rec in binaries.items():
        binary = relative_file(extracted, 'bin/' + name)
        host.need(binary.stat().st_size == rec['bytes'] and host.sha(binary) == rec['sha256'],
                  'binary hash/size differs: ' + name)
        with binary.open('rb') as stream:
            host.need(stream.read(4) == b'\x7fELF', 'cloud binary is not ELF')
    expected = {(piece, stem) for piece in host.PIECES for stem in STEMS}
    records, bwt_hashes = {}, {}
    for rec in result['representations']:
        piece = rec['piece']
        stem = Path(rec['packet']).stem
        key = (piece, stem)
        host.need(key in expected and key not in records, 'unexpected/duplicate H2.2 representation')
        prefix = 'prepared/' + piece + '/'
        host.need(rec['packet'] == prefix + stem + '.packet' and
                  rec['bwt'] == prefix + 'bwt.bin' and
                  rec['restored_bwt'] == prefix + stem + '.restored-bwt.bin' and
                  rec['restored_original'] == prefix + stem + '.restored-original.bin',
                  'representation paths do not match their piece/stem')
        host.need(rec['configuration'] == configuration(stem) and
                  rec['reference'] is (stem == 'qlfc') and rec['byte_equal'] is True and
                  type(rec['raw_fallback']) is bool and rec['outer_header_bytes'] == 32,
                  'representation identity/byte accounting differs')
        n, input_sha = inputs[piece]['bytes'], inputs[piece]['sha256']
        host.need(rec['original_bytes'] == n and rec['original_sha256'] == input_sha,
                  'representation input does not match LOCK')
        packet = relative_file(extracted, rec['packet'])
        bwt = relative_file(extracted, rec['bwt'])
        restored_bwt = relative_file(extracted, rec['restored_bwt'])
        restored_original = relative_file(extracted, rec['restored_original'])
        host.need(packet.stat().st_size == rec['bytes'] and host.sha(packet) == rec['sha256'],
                  'actual packet differs from cloud manifest')
        host.need(bwt.stat().st_size == n and host.sha(bwt) == rec['bwt_sha256'], 'actual BWT differs')
        host.need(restored_bwt.stat().st_size == n and host.sha(restored_bwt) == rec['restored_bwt_sha256'] == rec['bwt_sha256'],
                  'actual restored BWT differs')
        host.need(restored_original.stat().st_size == n and
                  host.sha(restored_original) == rec['restored_original_sha256'] == input_sha,
                  'actual restored original differs from LOCK')
        side = rec['bwt_side_information']
        host.need(side['path'] == prefix + 'bwt-metadata.json' and
                  side['scope'] == 'common inverse-BWT side information outside entropy packets',
                  'BWT side information path/scope differs')
        side_path = relative_file(extracted, side['path'])
        host.need(side_path.stat().st_size == side['bytes'] and host.sha(side_path) == side['sha256'],
                  'BWT side information SHA/size differs')
        side_fields = host.load(side_path)
        host.need(side_fields['n'] == n and side_fields['requested_k'] == 1 and
                  type(side_fields['primary']) is int and 1 <= side_fields['primary'] <= n and
                  side_fields['starts'] == [side_fields['primary']], 'invalid BWT inverse metadata')
        if piece in bwt_hashes:
            host.need(bwt_hashes[piece] == rec['bwt_sha256'], 'configurations received different BWT bytes')
        bwt_hashes[piece] = rec['bwt_sha256']
        with packet.open('rb') as stream:
            header = stream.read(128)
        host.need(len(header) >= 32 and header[:8] == b'C2EP0001', 'wrong entropy frame magic')
        kind, decoded_n, raw, payload_n = struct.unpack('<IIII', header[8:24])
        host.need(kind == int(stem == 'qlfc') and decoded_n == n and raw in (0, 1) and
                  payload_n == rec['payload_bytes'] and packet.stat().st_size == 32 + payload_n,
                  'actual entropy frame fields/charged bytes differ')
        if stem == 'qlfc':
            host.need(bool(raw) is rec['raw_fallback'] and
                      ((raw == 1 and payload_n == n) or (raw == 0 and 0 < payload_n < n)),
                      'reference raw flag/length differs')
        else:
            host.need(raw == 0 and header[32:40] == b'C2ENT001', 'own payload flag/magic differs')
            position, fields = 40, []
            for maximum in (1, 65536, 2, (1 << 24) - 1, 4):
                value, position = read_var(header, position, maximum)
                fields.append(value)
            mode, chunk, contexts, inner_n, lanes = fields
            cfg = configuration(stem)
            host.need((chunk, contexts) == (cfg['token_chunk'], cfg['contexts']) and
                      inner_n == n and lanes == min(4, n) and
                      (mode == 0) is rec['raw_fallback'], 'own inner configuration/length differs from stem')
            host.need(payload_n == position - 32 + n if mode == 0 else payload_n > position - 32,
                      'own RAW/ANS payload extent differs')
        records[key] = rec
    host.need(set(records) == expected and len(records) == 49, 'incomplete 49-representation H2.2 grid')
    for piece, rec in inputs.items():
        original = relative_file(extracted, 'prepared/' + piece + '/original.bin')
        host.need(original.stat().st_size == rec['bytes'] and host.sha(original) == rec['sha256'],
                  'prepared input differs from LOCK')
    commands = {}
    for command in result['commands']:
        label = command['label']
        host.need(re.fullmatch('[a-z0-9-]+', label) is not None and label not in commands,
                  'unsafe/duplicate cloud command label')
        for suffix in ('stdout', 'stderr'):
            logfile = relative_file(extracted, 'evidence/' + label + '.' + suffix)
            host.need(host.sha(logfile) == command[suffix + '_sha256'], 'cloud command log SHA differs')
        host.need(command['returncode'] == 0 or label.startswith('instructions-'),
                  'cloud required method command failed')
        commands[label] = command
    host.need({'configure', 'build', 'baseline-exports', 'probe-dynamic', 'linked-libraries', 'selftest', 'prepare'} <= set(commands),
              'cloud method evidence incomplete')
    control = host.load(extracted / 'evidence/selftest.stdout')
    host.need(control['event'] == 'entropy_selftest_pass' and control['negative_controls'] is True and
              control['cases'] == 66 and control['reference_cases'] == 11 and
              control['adaptive_ans_controls'] == 18 and control == result['method_selftest'],
              'cloud exact own/reference/ANS controls differ')
    instruction_keys = set()
    for row in result['instruction_rows']:
        key = (row['piece'], Path(row['packet']).stem)
        host.need(key in records and key not in instruction_keys, 'invalid/duplicate instruction record')
        rec = records[key]
        host.need(row['packet'] == rec['packet'] and row['packet_sha256'] == rec['sha256'] and
                  row['configuration'] == rec['configuration'] and row['reference'] is rec['reference'] and
                  row['decoded_bytes'] == host.BYTE_BUDGET and
                  row['repeats'] == host.BYTE_BUDGET // rec['original_bytes'] and
                  row['command_label'] == 'instructions-' + rec['piece'].replace('_', '-') + '-' + key[1] and
                  row['command_label'] in commands and row['output_bytes_checked_each_decode'] is True,
                  'instruction source binding differs')
        command = commands[row['command_label']]
        host.need(command['argv'] == ['sudo', '-n', 'taskset', '-c', '0',
                  '/work/crown2/build/crown2_entropy_probe', 'instructions', '/work/crown2/' + rec['packet'],
                  '/work/crown2/' + rec['bwt'], str(row['repeats']), 'cloud'],
                  'instruction command scope differs')
        if row['status'] == 'AVAILABLE':
            native = host.load(extracted / 'evidence' / (row['command_label'] + '.stdout'))
            host.need(command['returncode'] == 0 and native == row['native'] and
                      native['instructions'] == row['instructions'] and type(row['instructions']) is int and
                      row['instructions'] > 0 and native['event'] == 'entropy_cell' and native['roundtrip'] is True and
                      native['bytes'] == rec['original_bytes'] and native['repeats'] == row['repeats'] and
                      native['representation_bytes'] == rec['bytes'] and native['raw'] is rec['raw_fallback'] and
                      native['kind'] == int(rec['reference']) and native['untimed_warmups'] == 1 and
                      'entropy_ns' not in native and
                      row['instructions_per_decode'] == dict(numerator=str(row['instructions']), denominator=str(row['repeats'])) and
                      row['instructions_per_decoded_byte'] == dict(numerator=str(row['instructions']), denominator=str(host.BYTE_BUDGET)),
                      'native instruction evidence differs')
        else:
            diagnostic = (extracted / 'evidence' / (row['command_label'] + '.stderr')).read_text().strip()
            host.need(row['status'] == 'UNAVAILABLE' and row['instructions'] is None and
                      command['returncode'] != 0 and diagnostic == row['reason'] and diagnostic in COUNTER_ERRORS and
                      row['instructions_per_decode'] is None and row['instructions_per_decoded_byte'] is None and
                      not (extracted / 'evidence' / (row['command_label'] + '.stdout')).read_bytes(),
                      'unavailable counter hides a non-counter error or native output')
        instruction_keys.add(key)
    host.need(instruction_keys == expected and len(instruction_keys) == 49, 'incomplete 49-cell instruction grid')
    available = sum(row['status'] == 'AVAILABLE' for row in result['instruction_rows'])
    host.need(result['available_instruction_cells'] == available and result['instruction_counter'] ==
              ('AVAILABLE' if available == 49 else 'UNAVAILABLE' if available == 0 else 'PARTIAL'),
              'instruction availability summary differs')
    context = dict(extracted=str(extracted), probe=str(extracted / 'bin/crown2_entropy_probe'),
                   inputs=inputs, binaries=binaries, artifact_sha256=host.sha(archive),
                   cloud_result_sha256=host.sha(path), cloud_source_sha=cloud_sha,
                   calibration_commit=calibration_commit, cloud_byte_gate=result['byte_gate'],
                   validated_representation_count=len(records), validated_instruction_rows=len(instruction_keys))
    return context, records


def byte_gates(records):
    reference_total = sum(records[(piece, 'qlfc')]['bytes'] for piece in host.PIECES)
    gates = []
    for cfg in CONFIGS:
        stem = 'own-t%d-c%d' % cfg
        own_total = sum(records[(piece, stem)]['bytes'] for piece in host.PIECES)
        pieces = [dict(piece=piece, own_bytes=records[(piece, stem)]['bytes'],
                       qlfc_bytes=records[(piece, 'qlfc')]['bytes'],
                       original_bytes=records[(piece, stem)]['original_bytes'],
                       own_raw=records[(piece, stem)]['raw_fallback'],
                       qlfc_raw=records[(piece, 'qlfc')]['raw_fallback']) for piece in host.PIECES]
        gates.append(dict(configuration=configuration(stem), stem=stem, own_bytes=own_total,
                          qlfc_bytes=reference_total, passed=200 * own_total <= 201 * reference_total,
                          decision_formula='200*sum(own_packet_bytes)<=201*sum(qlfc_packet_bytes)', pieces=pieces))
    return dict(status='PASS' if any(g['passed'] for g in gates) else 'MISS',
                full_packet_overhead_bytes=32, conceptual_wrapper_bytes_added_again=0, configurations=gates)


def preserved_path(path, work):
    path = Path(path).absolute()
    host.need(path.resolve() == path and path.is_relative_to(work) and path.is_file(),
              'saved known-answer path escaped its work directory')
    return path


def validate_known_answer(known_work, current_host, calibration_commit, approved_legacy_source=None):
    host.validate_reference_paths()
    known_work = known_work.absolute()
    host.need(known_work.is_dir() and known_work.resolve() == known_work, 'known-answer work is not canonical')
    status_path = preserved_path(known_work / 'status.json', known_work)
    status = host.load(status_path)
    host.need(status['status'] == 'COMPLETE', 'H2.1 must finish before H2.2 timings')
    started = host.load(preserved_path(known_work / 'host-start.json', known_work))
    for key in HOST_KEYS:
        host.need(started[key] == current_host[key], 'current host differs from known answer: ' + key)
    host.need('AMD EPYC 4344P' in current_host['cpu'] and current_host['controller_nice'] == 0,
              'wrong current CPU/priority')
    host.need(host.TB.is_file() and host.sha(host.TB) == host.TB_SHA, 'current retained TurboBench SHA changed')
    source = status['identity']['harness_source_sha']
    host.need(re.fullmatch('[0-9a-f]{40}', source) is not None and
              status['identity']['preregistration_commit'] == host.CAL_FIRST,
              'wrong known-answer source registration')
    if approved_legacy_source is None:
        subprocess.run(['git', '-C', str(host.ROOT), 'merge-base', '--is-ancestor',
                        source, calibration_commit], check=True)
    else:
        host.need(approved_legacy_source == '18ee35e35528b8dd476fee6ef654f83463528b12' and
                  source == approved_legacy_source and status['identity']['preregistration_commit'] ==
                  '5a3d21d6b9765dc8cf7f00090e135f71a6324b8d',
                  'legacy known answer is not the exact approved H21 registration/source')
    old_source = subprocess.check_output(['git', '-C', str(host.ROOT), 'show',
                                          source + ':research/crown2-bwt/run_host.py'])
    host.need(hashlib.sha256(old_source).hexdigest() == status['identity']['run_host_sha256'] and
              host.TB_SHA.encode() in old_source and host.SILESIA_SHA.encode() in old_source,
              'saved known-answer source did not bind expected binary/input SHA')
    if approved_legacy_source is not None:
        host.need(hashlib.sha256(old_source).hexdigest() ==
                  'e77c9feade4e27bc6eaf634cd1b89c54a93dedf2379100d47fd33d8d11e9e312',
                  'approved legacy H21 controller blob SHA differs')
    known_path = preserved_path(known_work / 'known-answer.json', known_work)
    known = host.load(known_path)
    host.need(known['status'] == 'PASS' and len(known['trials']) in (1, 2) and
              known['selected_trial'] == len(known['trials']), 'known-answer summary is not PASS')
    expected_command = ['taskset', '-c', '0', str(host.TB), '-ebsc,0e0', '-b1073741824B',
                        '-B211947520B', '-i0,0', '-C3', '-D', '-V0', '-v0', str(host.SILESIA)]
    verified, receipt_seen = [], set()
    for number, trial in enumerate(known['trials'], 1):
        host.need(trial['trial'] == number and len(trial['passes']) == 3 and trial['archive_bytes'] == host.KNOWN_BYTES,
                  'known-answer trial structure differs')
        host.need(trial['repeats_previous_clean_trial'] is (number == 2), 'unknown known-answer repeat policy')
        saved_trial = preserved_path(known_work / ('known-answer-trial-%d.json' % number), known_work)
        host.need(host.load(saved_trial) == trial, 'known-answer trial copy differs')
        speeds, passes = [], []
        for pass_number, selected in enumerate(trial['passes'], 1):
            receipt_path = preserved_path(selected['receipt'], known_work)
            pair_id = 'known-t%d-p%d' % (number, pass_number)
            parts = receipt_path.relative_to(known_work).parts
            host.need(len(parts) == 5 and parts[:3] == ('pairs', pair_id, 'bsc') and
                      re.fullmatch('attempt-[0-9]{4}', parts[3]) is not None and parts[4] == 'receipt.json' and
                      receipt_path not in receipt_seen, 'duplicated/wrong known-answer pass receipt')
            receipt_seen.add(receipt_path)
            pair_root = known_work / 'pairs' / pair_id
            request = host.load(preserved_path(pair_root / 'request.json', known_work))
            saved_pair = host.load(preserved_path(pair_root / 'result.json', known_work))
            host.need(request['id'] == pair_id and request['work'] == str(known_work) and
                      request['lock'] == host.OVH_LOCK and request['cells'] == [selected['cell']] and
                      request['controller_sha256'] == status['identity']['run_host_sha256'] and
                      saved_pair['id'] == pair_id and saved_pair['status'] == 'CLEAN' and
                      saved_pair['selected'] == [selected], 'known-answer pair/request identity differs')
            host.need(host.sha(receipt_path) == selected['receipt_sha256'], 'known-answer receipt SHA changed')
            receipt = host.load(receipt_path)
            host.need(receipt['status'] == 'CLEAN' and receipt['command_started'] is True and
                      receipt['returncode'] == 0 and receipt['loaded'] is False and
                      receipt['command'] == expected_command and selected['cell']['kind'] == 'known-answer' and
                      selected['cell'] == receipt['cell'] and receipt['cell']['command'] == expected_command and
                      receipt['admission']['pass_admission'] is True,
                      'known-answer selected receipt is not the registered CLEAN roundtrip')
            admission = receipt['admission']
            admission_load = Decimal(admission['boundary']['load1'])
            host.need(not admission['cpu']['errors'] and not admission['cpu']['exceeded'] and
                      admission_load.is_finite() and 0 <= admission_load <= 1,
                      'saved known-answer admission predicate does not actually pass')
            for edge in ('start', 'end'):
                for key in HOST_KEYS:
                    host.need(receipt[edge][key] == current_host[key], 'known-answer boundary host changed: ' + key)
                load = Decimal(receipt[edge]['load1'])
                limit = 1 if edge == 'start' else 2
                host.need(load.is_finite() and 0 <= load <= limit,
                          'known-answer admission/LOADED boundary does not pass')
            attempts = sorted((pair_root / 'bsc').glob('attempt-*/receipt.json'))
            host.need(attempts and attempts[-1] == receipt_path and
                      [p.parent.name for p in attempts] == ['attempt-%04d' % i for i in range(1, len(attempts) + 1)],
                      'known-answer attempt history is missing or follows selected CLEAN')
            attempt_rows = [host.load(preserved_path(p, known_work)) for p in attempts]
            host.need(all(r['cell'] == receipt['cell'] and r['status'] in ('WAITING', 'LOADED') for r in attempt_rows[:-1]) and
                      sum(r['command_started'] for r in attempt_rows) <= 3,
                      'known-answer CLEAN was retaken or its attempt budget differs')
            for attempt_path, attempt in zip(attempts, attempt_rows):
                for suffix in ('stdout', 'stderr'):
                    raw = preserved_path(attempt_path.parent / suffix, known_work)
                    host.need(host.sha(raw) == attempt[suffix + '_sha256'], 'known-answer prior-attempt stream changed')
            for suffix in ('stdout', 'stderr'):
                raw = preserved_path(receipt_path.parent / suffix, known_work)
                host.need(host.sha(raw) == receipt[suffix + '_sha256'], 'known-answer raw stream SHA changed')
            native = preserved_path(receipt_path.parent / 'cwd/silesia.ref.tar.tbb', known_work)
            host.need(host.sha(native) == receipt['native_tbb_sha256'], 'known-answer .tbb SHA changed')
            parsed = host.parse_tb(native)
            host.need(parsed == receipt['result'] == selected['result'], 'known-answer .tbb parse differs')
            speeds.append(Decimal(parsed['decompression_MBps']))
            passes.append(dict(receipt=str(receipt_path), receipt_sha256=host.sha(receipt_path),
                               native_tbb_sha256=host.sha(native)))
        median = statistics.median(speeds)
        accepted = Decimal(70) <= median <= Decimal(82)
        host.need(trial['median_MBps'] == str(median) and trial['accepted'] is accepted and
                  accepted is (number == known['selected_trial']), 'known-answer corridor decision differs')
        verified.append(dict(trial=number, median_MBps=str(median), accepted=accepted, passes=passes))
    return dict(status='PASS', reused=True, no_silesia_read_or_retiming=True,
                source_work=str(known_work), status_sha256=host.sha(status_path),
                known_answer_sha256=host.sha(known_path), source_commit=source,
                current_turbobench_sha256=host.TB_SHA,
                matched_host={k: current_host[k] for k in HOST_KEYS}, trials=verified)


def cell(context, records, piece, stem, identifier):
    rec = records[(piece, stem)]
    root = Path(context['extracted'])
    n = rec['original_bytes']
    host.need(host.BYTE_BUDGET % n == 0, 'input does not divide fixed decode budget')
    return dict(id=identifier, kind='entropy', piece=piece, configuration=rec['configuration'],
                lane='reference' if rec['reference'] else 'candidate', bytes=n,
                repeats=host.BYTE_BUDGET // n, packet_kind=int(rec['reference']),
                raw_fallback=rec['raw_fallback'], representation_bytes=rec['bytes'],
                packet_sha256=rec['sha256'], bwt_sha256=rec['bwt_sha256'],
                command=['taskset', '-c', '0', context['probe'], 'bench',
                         str(root / rec['packet']), str(root / rec['bwt']),
                         str(host.BYTE_BUDGET // n), 'ace-core'])


def aa(context, records, work, wait):
    rows = []
    for piece in host.PIECES:
        lanes = {'a': [], 'b': []}
        for number in (1, 2, 3):
            cells = [cell(context, records, piece, 'qlfc', lane) for lane in ('a', 'b')]
            if number % 2 == 0:
                cells.reverse()
            pair = host.run_pair(work, 'entropy-aa-%s-p%d' % (piece.replace('_', '-'), number), cells, wait)
            for selected in pair['selected']:
                lanes[selected['cell']['id']].append(selected['result']['entropy_ns'])
        medians = {lane: statistics.median(values) for lane, values in lanes.items()}
        high, low = max(medians.values()), min(medians.values())
        row = dict(piece=piece, lane_ns=lanes, medians_ns=medians, passed=100 * high < 105 * low,
                   relative_difference=str(Decimal(high) / Decimal(low) - 1),
                   decision_formula='100*max(medianA,medianB)<105*min(medianA,medianB)')
        rows.append(row); host.save(work / ('entropy-aa-' + piece + '.json'), row)
        host.need(row['passed'], 'entropy A/A >=5%; method invalid; no primary timings')
    host.save(work / 'entropy-aa-control.json', dict(status='PASS', pieces=rows))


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
                      'incomplete three-pass entropy grid')
            reference = statistics.median(v['reference_ns'] for v in values)
            own = statistics.median(v['own_ns'] for v in values)
            n = gate_pieces[piece]['original_bytes']
            host.need(host.BYTE_BUDGET % n == 0, 'piece does not divide fixed batch')
            repeats = host.BYTE_BUDGET // n
            own_repeat, reference_repeat = Fraction(own, repeats), Fraction(reference, repeats)
            original_bytes += n
            own_original_ns += own_repeat; reference_original_ns += reference_repeat
            own_batch_ns += own; reference_batch_ns += reference
            ratio = Fraction(reference, own)
            product *= ratio; minimum = ratio if minimum is None else min(minimum, ratio)
            pieces.append(dict(piece=piece, passes=values, reference_median_ns=reference,
                               own_median_ns=own, original_bytes=n, repeats=repeats,
                               median_batch_decoded_bytes=host.BYTE_BUDGET,
                               per_repeat_scope='median of three batch times divided by fixed repeats; not a median of individual repeats',
                               reference_ns_per_repeat=decimal_fraction(reference_repeat),
                               own_ns_per_repeat=decimal_fraction(own_repeat),
                               reference_ns_per_repeat_exact=dict(numerator=reference_repeat.numerator, denominator=reference_repeat.denominator),
                               own_ns_per_repeat_exact=dict(numerator=own_repeat.numerator, denominator=own_repeat.denominator),
                               ratio=decimal_fraction(ratio),
                               ratio_numerator=ratio.numerator, ratio_denominator=ratio.denominator,
                               reference_MBps=decimal_fraction(Fraction(host.BYTE_BUDGET * 1000, reference)),
                               own_MBps=decimal_fraction(Fraction(host.BYTE_BUDGET * 1000, own))))
        with localcontext() as ctx:
            ctx.prec = 50
            geometric = str((Decimal(product.numerator) / Decimal(product.denominator)) ** (Decimal(1) / len(host.PIECES)))
        minimum_pass = minimum >= Fraction(19, 20)
        host.need(original_bytes == 41943040, 'wrong aggregate original volume')
        aggregate = dict(
            original_volume=dict(decoded_bytes=original_bytes,
                scope='41943040 bytes divided by sum of each three-pass median batch ns / fixed repeats',
                own_ns_exact=dict(numerator=own_original_ns.numerator, denominator=own_original_ns.denominator),
                reference_ns_exact=dict(numerator=reference_original_ns.numerator, denominator=reference_original_ns.denominator),
                own_MBps=decimal_fraction(Fraction(original_bytes * 1000) / own_original_ns),
                reference_MBps=decimal_fraction(Fraction(original_bytes * 1000) / reference_original_ns)),
            fixed_batches=dict(decoded_bytes=len(host.PIECES) * host.BYTE_BUDGET,
                scope='seven equal 64 MiB batches divided by sum of the seven three-pass median batch times',
                own_ns=own_batch_ns, reference_ns=reference_batch_ns,
                own_MBps=decimal_fraction(Fraction(len(host.PIECES) * host.BYTE_BUDGET * 1000, own_batch_ns)),
                reference_MBps=decimal_fraction(Fraction(len(host.PIECES) * host.BYTE_BUDGET * 1000, reference_batch_ns))))
        row = dict(configuration=cfg, stem=stem, own_bytes=gate['own_bytes'], qlfc_bytes=gate['qlfc_bytes'],
                   geometric_mean_ratio=geometric, score_product_numerator=str(product.numerator),
                   score_product_denominator=str(product.denominator), minimum_ratio=decimal_fraction(minimum),
                   minimum_095_pass=minimum_pass, strictly_faster_geomean=product > 1,
                   hypothesis_hit=minimum_pass and product > 1, pieces=pieces, aggregate=aggregate)
        results.append(row)
        if minimum_pass:
            eligible.append((product, gate['own_bytes'], cfg['token_chunk'], cfg['contexts'], row))
    best = sorted(eligible, key=lambda v: (-v[0], v[1], v[2], v[3]))[0][-1] if eligible else None
    return dict(status='COMPLETE', byte_gate='PASS', configurations=results,
                selected_configuration=best['configuration'] if best else None,
                hypothesis_verdict='HIT' if best and best['hypothesis_hit'] else 'MISS',
                speed_gate='PASS' if best and best['hypothesis_hit'] else 'SPEED_MISS',
                eligible_configuration_count=len(eligible),
                selection='max exact product of seven median reference/own ratios, min>=19/20; ties bytes, chunk, contexts',
                no_whole_codec_or_crown_claim=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--known-answer-work', type=Path, required=True)
    parser.add_argument('--calibration-commit', required=True)
    parser.add_argument('--cloud-source-sha', required=True)
    parser.add_argument('--artifacts-sha256')
    parser.add_argument('--max-admission-wait-seconds', type=int, default=7200)
    args = parser.parse_args()
    host.need(platform.node() == 'ace-core' and os.name == 'posix', 'H2.2 speed controller is ace-core only')
    host.need(not os.environ.get('OVH_BENCH_LOCK_HELD') and not any(os.environ.get(k) for k in
              ('LD_PRELOAD', 'LD_AUDIT', 'LD_LIBRARY_PATH')), 'outside-lock clean loader environment required')
    os.sched_setaffinity(0, {15})
    host.need(os.getpriority(os.PRIO_PROCESS, 0) == 0, 'controller/children must inherit nice0')
    os.environ['CROWN2_COMPACT_EVENTS'] = '1'
    for value in (args.calibration_commit, args.cloud_source_sha):
        host.need(re.fullmatch('[0-9a-f]{40}', value), 'full source/calibration SHA required')
    host.need(300 <= args.max_admission_wait_seconds <= 86400, 'invalid bounded admission wait')
    host.need(args.artifacts.is_file() and not args.artifacts.is_symlink(), 'regular cloud artifact required')
    if args.artifacts_sha256:
        host.need(host.sha(args.artifacts) == args.artifacts_sha256, 'transport artifact SHA differs')
    work = args.work.absolute()
    host.validate_fresh_work(work)
    git = lambda *a: subprocess.check_output(['git', '-C', str(host.ROOT), *a], text=True).strip()
    source = git('rev-parse', 'HEAD')
    host.need(not git('status', '--porcelain'), 'H2.2 harness must be committed and clean')
    for earlier, later in ((host.CAL_FIRST, source), (args.calibration_commit, source),
                           (args.calibration_commit, args.cloud_source_sha), (args.cloud_source_sha, source)):
        subprocess.run(['git', '-C', str(host.ROOT), 'merge-base', '--is-ancestor', earlier, later], check=True)
    source_hashes = {p.name: host.sha(p) for p in HERE.iterdir() if p.is_file() and
                     (p.suffix in ('.py', '.cpp', '.hpp', '.h', '.json', '.md', '.sh') or
                      p.name == 'CMakeLists.txt')}
    work.mkdir()
    status = dict(schema='crown2-h22-host-status-v1', status='STARTED', utc_start=host.utc(),
                  identity=dict(harness_source_sha=source, calibration_commit=args.calibration_commit,
                                cloud_source_sha=args.cloud_source_sha, source_sha256=source_hashes),
                  no_silesia_read_or_retiming=True, byte_gate='PENDING', own_work=str(work))
    host.save(work / 'status.json', status)
    try:
        context, records = validate_cloud(args.artifacts, work, args.cloud_source_sha, args.calibration_commit)
        host.save(work / 'artifact-validation.json', dict(status='PASS', **context))
        gates = byte_gates(records)
        host.need(context['cloud_byte_gate'] == gates['status'], 'independent cloud/host byte gate disagrees')
        host.save(work / 'byte-gates.json', gates)
        status['byte_gate'] = gates['status']
        if gates['status'] == 'MISS':
            status.update(status='BYTE_GATE_MISS', hypothesis_verdict='MISS',
                          timed_pairs=0, aa_performed=False, timed_commands=0)
            return 0
        current_host = host.boundary()
        host.save(work / 'host-start.json', current_host)
        if current_host['disk_available_bytes'] < 30000000000:
            raise host.Blocked('host-start disk availability is below 30,000,000,000 bytes')
        known = validate_known_answer(args.known_answer_work, current_host, args.calibration_commit)
        host.save(work / 'reused-known-answer.json', known)
        aa(context, records, work, args.max_admission_wait_seconds)
        admitted = [g for g in gates['configurations'] if g['passed']]
        grid = [(piece, gate['stem']) for piece in host.PIECES for gate in admitted]
        observations = []
        for number in (1, 2, 3):
            order = grid if number == 1 else list(reversed(grid)) if number == 2 else grid[len(grid) // 2:] + grid[:len(grid) // 2]
            for index, (piece, stem) in enumerate(order):
                identifier = 'entropy-main-p%d-%s-%s' % (number, piece.replace('_', '-'), stem)
                reference = cell(context, records, piece, 'qlfc', 'reference')
                candidate = cell(context, records, piece, stem, 'candidate')
                cells = [reference, candidate] if (number + index) % 2 else [candidate, reference]
                pair = host.run_pair(work, identifier, cells, args.max_admission_wait_seconds)
                selected = {r['cell']['id']: r for r in pair['selected']}
                observations.append(dict(pair_id=identifier, piece=piece, stem=stem, pass_number=number,
                                         reference_ns=selected['reference']['result']['entropy_ns'],
                                         own_ns=selected['candidate']['result']['entropy_ns'],
                                         interruptions=pair['interruptions'],
                                         result_path=str(work / 'pairs' / identifier / 'result.json'),
                                         result_sha256=host.sha(work / 'pairs' / identifier / 'result.json')))
                host.save(work / 'primary-progress.json', dict(status='IN_PROGRESS', observations=observations), replace=True)
        summary = summarize(gates, observations)
        host.save(work / 'RESULTS.json', summary)
        host.save(work / 'host-end.json', host.boundary())
        status.update(status='COMPLETE', hypothesis_verdict=summary['hypothesis_verdict'],
                      speed_gate=summary['speed_gate'],
                      selected_configuration=summary['selected_configuration'], primary_pairs=len(observations),
                      interrupted_pairs=sum(r['interruptions'] > 0 for r in observations), aa_performed=True)
    except host.Blocked as error:
        status.update(status='BLOCKED', reason=str(error))
    except BaseException as error:
        status.update(status='ERROR', reason=repr(error))
    finally:
        status['utc_end'] = host.utc()
        host.save(work / 'status.json', status, replace=True)
        host.emit(work, 'entropy_host_finished', status=status['status'], reason=status.get('reason'))
    return 0 if status['status'] in ('COMPLETE', 'BYTE_GATE_MISS') else 77 if status['status'] == 'BLOCKED' else 1


if __name__ == '__main__':
    raise SystemExit(main())
