#!/usr/bin/env python3
"""Audit retained H23-S0 bytes and receipts without running a codec or timer."""
import argparse
import csv
import io
import json
from pathlib import Path
import re
import tarfile

from analyze_entropy_v3_cloud import Artifacts, Invalid, natural, need, sha_bytes


HERE = Path(__file__).resolve().parent
PIECES = ('d2_text_en', 'd2_text_src', 'd2_x86', 'd2_table_sdf',
          'd2_table_db', 'd2_image', 'd2_xml')
FILTERS = ('plain', 'e8e9', 'dict')
PROBE = '/work/crown2/build/crown2_h23_s0_probe'
SOURCE = '/work/crown2/source/research/crown2-bwt'
BUILD = '/work/crown2/build'
SILESIA_N = 211947520
SILESIA_SHA = 'a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2'
KNOWN_BYTES = 50266774
SKIP_TEXT = b'{"applicable":false,"reason":"dictionary inapplicable"}\n'
SIGNATURE = "[written by ChatGPT (AI) at the author's request; checked by the author]"


def check_sha(value, reason):
    need(isinstance(value, str) and re.fullmatch('[0-9a-f]{64}', value) is not None, reason)
    return value


def bound_source(value, expected, reason):
    need(isinstance(value, str) and re.fullmatch('[0-9a-f]{40}', value) is not None and
         value == expected, reason)
    return value


def command_audit(artifacts, saved):
    expected = {
        'compiler': ['g++', '--version'],
        'configure': ['cmake', '-S', SOURCE, '-B', BUILD, '-DCMAKE_BUILD_TYPE=Release',
                      '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'],
        'build': ['cmake', '--build', BUILD, '--target', 'crown2_h23_s0_probe', '-j4'],
        'linked-libraries': ['ldd', PROBE],
        'probe-dynamic': ['readelf', '-d', PROBE],
        'baseline-exports': ['nm', '-D', '--defined-only', BUILD + '/libcrown2_baseline.so'],
        'selftest': [PROBE, 'selftest'],
        'prepare': [PROBE, 'prepare', '/work/crown2/inputs', '/work/crown2/prepared'],
    }
    commands = {}
    for row in saved['commands']:
        label = row['label']
        need(isinstance(label, str) and re.fullmatch('[a-z0-9-]+', label) is not None and
             label not in commands and label in expected, 'unexpected/duplicate S0 command')
        need(type(row['returncode']) is int and row['returncode'] == 0 and
             row['argv'] == expected[label], 'S0 command failed or scope differs: ' + label)
        for suffix in ('stdout', 'stderr'):
            path = 'evidence/' + label + '.' + suffix
            digest = check_sha(row[suffix + '_sha256'], 'invalid command stream SHA')
            need(artifacts.record(path)['sha256'] == digest, 'command stream differs: ' + path)
        commands[label] = row
    need(set(commands) == set(expected), 'S0 command set is incomplete')
    streams = {name for name in artifacts.records if name.startswith('evidence/') and
               name.endswith(('.stdout', '.stderr'))}
    need(streams == {'evidence/' + label + '.' + suffix for label in expected
                     for suffix in ('stdout', 'stderr')}, 'unbound S0 command streams')
    exports = artifacts.text['evidence/baseline-exports.stdout'].decode()
    need('libsais' not in exports and 'bsc_' not in exports and all(name in exports for name in
         ('baseline_archive_encode', 'baseline_archive_decode', 'baseline_archive_store_control')),
         'full-baseline DSO isolation/exports differ')
    dynamic = artifacts.text['evidence/probe-dynamic.stdout'].decode()
    need('$ORIGIN' in dynamic and 'libcrown2_baseline.so' in dynamic,
         'S0 binary does not bind its sibling baseline DSO')
    return commands


def method_audit(artifacts, saved):
    control = artifacts.json('evidence/selftest.stdout')
    need(saved['method_selftest'] == control and control['event'] == 'h23_s0_selftest_pass' and
         type(control['bwt_cases']) is int and control['bwt_cases'] == 40 and
         type(control['baseline_cases']) is int and control['baseline_cases'] == 3 and
         type(control['store_controls']) is int and control['store_controls'] == 1 and
         type(control['filter_cases']) is int and control['filter_cases'] == 39 and
         control['negative_controls'] is True and control['bwt_known_answer'] is True and
         control['preprocess_selftest'] is True, 'S0 native method contract differs')
    skips = natural(control['dictionary_skips'], 'invalid method dictionary skip count')
    rounds = natural(control['filter_roundtrips'], 'invalid method transform roundtrip count')
    need(skips <= 13 and rounds >= 26 and skips + rounds == 39,
         'S0 native method transform accounting differs')
    return control


def host_audit(saved):
    before, after = saved['cloud_host_start'], saved['cloud_host_end']
    for key in ('hostname', 'kernel', 'cpu'):
        need(isinstance(before[key], str) and before[key] and before[key] == after[key],
             'S0 cloud identity changed: ' + key)
    need(before['hostname'] != 'ace-core', 'S0 was not cloud-only')
    for rec in (before, after):
        need(rec['affinity'] == [0] and type(rec['logical_cpus']) is int and
             rec['logical_cpus'] == 4, 'S0 cloud CPU scope differs')
        check_sha(rec['cpuinfo_sha256'], 'invalid S0 cpuinfo digest')
    return dict(start=before, end=after)


def analyze(artifacts, expected_source, expected_calibration):
    """Pure retained-file audit. No decompression, subprocess or cloud API."""
    saved = artifacts.json('evidence/cloud-result.json')
    need(saved['schema'] == 'crown2-h23-s0-cloud-v1' and saved['stage'] == 'h23-s0' and
         saved['status'] == 'PASS' and saved['method_gate'] == 'PASS' and
         saved['phase'] == 'COMPLETE' and saved['no_speed_measurements'] is True and
         saved['own_archive_candidates_run'] is False, 'producer S0 did not complete its method')
    source = bound_source(saved['source_sha'], expected_source, 'S0 source SHA differs')
    calibration = bound_source(saved['calibration_commit'], expected_calibration,
                               'S0 pre-run calibration SHA differs')
    lock_data = (HERE / 'LOCK.json').read_bytes()
    locked = json.loads(lock_data)['selection_set']['inputs']
    need(set(locked) == set(PIECES) and sum(x['bytes'] for x in locked.values()) == 41943040,
         'local frozen DEV-2 LOCK differs')
    for name, row in locked.items():
        need(type(row['bytes']) is int and row['bytes'] in (4194304, 8388608),
             'unexpected frozen DEV-2 piece size: ' + name)
        check_sha(row['sha256'], 'invalid frozen DEV-2 SHA')
    need(saved['lock_sha256'] == sha_bytes(lock_data), 'S0 cloud/auditor LOCK hash differs')
    check_sha(saved['source_archive_sha256'], 'invalid source transport digest')
    inputs = dict(locked)
    inputs['reference_silesia'] = dict(bytes=SILESIA_N, sha256=SILESIA_SHA)
    need(saved['inputs'] == inputs, 'S0 input set/hash differs from frozen eight inputs')
    commands = command_audit(artifacts, saved)
    control = method_audit(artifacts, saved)
    host = host_audit(saved)
    binaries = saved['binaries']
    need(set(binaries) == {'crown2_h23_s0_probe', 'libcrown2_baseline.so'},
         'unexpected S0 binary set')
    for name, row in binaries.items():
        artifacts.record('bin/' + name, row)
        need(artifacts.prefix['bin/' + name][:4] == b'\x7fELF', 'S0 native file is not ELF')
    artifacts.record('bin/compile_commands.json')
    need({x for x in artifacts.records if x.startswith('bin/')} ==
         {'bin/crown2_h23_s0_probe', 'bin/libcrown2_baseline.so', 'bin/compile_commands.json'},
         'unregistered S0 binary/manifest file')

    native_rows = [json.loads(line) for line in artifacts.text['evidence/prepare.stdout'].splitlines()
                   if line.strip()]
    need(len(native_rows) == 8, 'S0 native prepare does not contain seven pieces plus reference')
    need([r.get('piece') for r in native_rows[:7]] == list(PIECES),
         'S0 native DEV-2 order/set differs')
    native_by_piece = {}
    for native in native_rows[:7]:
        piece = native['piece']
        need(native['event'] == 'h23_s0_piece_prepared' and native['bytes'] == locked[piece]['bytes'] and
             native['roundtrip'] is True and [x['filter'] for x in native['filters']] == list(FILTERS),
             'S0 native DEV-2/transform contract differs')
        native_by_piece[piece] = native
    reference_native = native_rows[7]
    need(reference_native['event'] == 'h23_s0_reference_silesia_pass' and
         reference_native['bytes'] == SILESIA_N and reference_native['bsc_bytes'] == KNOWN_BYTES and
         reference_native['roundtrip'] is True and reference_native['candidate_evaluated'] is False,
         'S0 native reference-only Silesia contract differs')
    need(len(saved['pieces']) == 7 and [r['piece'] for r in saved['pieces']] == list(PIECES),
         'S0 producer piece order/set differs')

    expected_prepared = {'prepared/reference_silesia/bsc.packet'}
    rows, pieces, baseline_total, minimum_total = [], [], 0, 0
    skip_expected = dict(bytes=len(SKIP_TEXT), sha256=sha_bytes(SKIP_TEXT))
    skip_reason = dict(applicable=False, reason='dictionary inapplicable')
    for rec in saved['pieces']:
        piece = rec['piece']
        frozen = locked[piece]
        base = 'prepared/' + piece + '/'
        need(rec['original_bytes'] == frozen['bytes'] and rec['original_sha256'] == frozen['sha256'],
             'S0 producer original binding differs')
        packet = artifacts.record(base + 'bsc.packet', rec['bsc_packet'])
        need(28 <= packet['bytes'] <= frozen['bytes'] + 28 and
             native_by_piece[piece]['bsc_bytes'] == packet['bytes'],
             'full bsc packet accounting differs')
        artifacts.record(base + 'bsc.restored.bin', frozen)
        expected_prepared.update({base + 'bsc.packet', base + 'bsc.restored.bin'})
        need(len(rec['filters']) == 3 and [r['filter'] for r in rec['filters']] == list(FILTERS),
             'S0 producer transform grid differs')
        native_filters = {r['filter']: r for r in native_by_piece[piece]['filters']}
        lengths = {}
        for filt in rec['filters']:
            name = filt['filter']
            native = native_filters[name]
            applicable = filt['applicable']
            need(type(applicable) is bool and native['applicable'] is applicable,
                 'native/producer transform applicability differs')
            row = dict(piece=piece, filter=name, original_bytes=frozen['bytes'],
                       original_sha256=frozen['sha256'], bsc_packet_bytes=packet['bytes'],
                       bsc_packet_sha256=packet['sha256'], applicable=applicable,
                       transformed_bytes=None, transformed_sha256=None, restored_sha256=None,
                       skip_reason=None, skip_receipt=None)
            if not applicable:
                path = base + name + '.skipped.json'
                need(name == 'dict' and filt['reason'] == skip_reason,
                     'unregistered/noncanonical transform skip')
                artifacts.record(path, skip_expected)
                need(filt['receipt'] == skip_expected, 'skip receipt digest differs')
                expected_prepared.add(path)
                row.update(skip_reason=skip_reason, skip_receipt=dict(path=path, **skip_expected))
            else:
                path, restored = base + name + '.transformed.bin', base + name + '.restored.bin'
                transformed = artifacts.record(path, filt['transformed'])
                need(0 <= transformed['bytes'] < 1 << 24 and filt['roundtrip'] is True and
                     native['transformed_bytes'] == transformed['bytes'] and native['roundtrip'] is True,
                     'usable transform length/native roundtrip differs')
                artifacts.record(restored, frozen)
                if name in ('plain', 'e8e9'):
                    need(transformed['bytes'] == frozen['bytes'], 'size-preserving transform length differs')
                if name == 'plain':
                    need(transformed == frozen, 'plain transform is not byte-identical to the frozen input')
                expected_prepared.update({path, restored})
                lengths[name] = transformed['bytes']
                row.update(transformed_bytes=transformed['bytes'], transformed_sha256=transformed['sha256'],
                           restored_sha256=frozen['sha256'])
            rows.append(row)
        need('plain' in lengths and 'e8e9' in lengths, 'mandatory size-preserving control missing')
        baseline_total += packet['bytes']
        minimum = min(lengths.values())
        minimum_total += minimum
        pieces.append(dict(piece=piece, original_bytes=frozen['bytes'], bsc_packet_bytes=packet['bytes'],
                           transformed_bytes=lengths, diagnostic_min_transformed_bytes=minimum))

    known = saved['known_answer']
    reference_packet = artifacts.record('prepared/reference_silesia/bsc.packet', known['packet'])
    reference_original = inputs['reference_silesia']
    need(known['expected_bytes'] == KNOWN_BYTES and reference_packet['bytes'] == KNOWN_BYTES and
         known['roundtrip'] is True and known['original'] == reference_original and
         known['restored_original'] == reference_original, 'reference-only bsc known-answer receipt differs')
    need('prepared/reference_silesia/bsc.restored.bin' not in artifacts.records,
         'excluded reference-only Silesia restoration was transported')
    observed_prepared = {name for name in artifacts.records if name.startswith('prepared/')}
    need(observed_prepared == expected_prepared,
         'S0 prepared file set has missing files, own candidates or unregistered data')
    need(saved['total_bsc_packet_bytes'] == baseline_total and
         saved['diagnostic_min_transformed_total'] == minimum_total,
         'producer S0 byte totals differ from actual retained artifact bytes')
    forecasts = [
        dict(event='diagnostic minimum transformed total in [30000000,36000000]',
             probability_percent=75, value=minimum_total, hit=30000000 <= minimum_total <= 36000000),
        dict(event='complete DEV-2 bsc total in [7000000,12500000]',
             probability_percent=65, value=baseline_total, hit=7000000 <= baseline_total <= 12500000),
        dict(event='reference-only Silesia bsc packet exactly 50266774',
             probability_percent=99, value=reference_packet['bytes'], hit=True),
        dict(event='all reversibility/method controls PASS', probability_percent=95, value='PASS', hit=True),
    ]
    return dict(schema='crown2-h23-s0-saved-cloud-analysis-v1', status='PASS', method_gate='PASS',
                source_sha=source, calibration_commit=calibration, stage='h23-s0',
                lock_sha256=sha_bytes(lock_data), source_archive_sha256=saved['source_archive_sha256'],
                inputs=inputs, binary_hashes=binaries, method_selftest=control,
                cloud_host=host, commands=commands, rows=rows, pieces=pieces,
                total_bsc_packet_bytes=baseline_total, diagnostic_min_transformed_total=minimum_total,
                reference_silesia=dict(packet=reference_packet, original=reference_original,
                    restored_original_receipt=known['restored_original'],
                    restoration_scope='Producer-computed SHA checked before transport exclusion; absent bytes not rehashed here.',
                    candidate_evaluated=False),
                forecasts=forecasts, producer_utc_start=saved['utc_start'], producer_utc_end=saved['utc_end'],
                no_speed_measurements=True, own_archive_candidates_run=False,
                h23_main='NOT RUN', h23_main_byte_gate='NOT RUN', h23_main_speed='NOT RUN',
                crown='NOT ESTABLISHED')


def table(rows):
    output = io.StringIO(newline='')
    names = ['piece', 'filter', 'original_bytes', 'bsc_packet_bytes', 'applicable',
             'transformed_bytes', 'original_sha256', 'bsc_packet_sha256', 'transformed_sha256',
             'restored_sha256', 'skip_reason', 'skip_receipt_sha256']
    writer = csv.DictWriter(output, fieldnames=names, lineterminator='\n')
    writer.writeheader()
    for row in rows:
        writer.writerow({**{key: row.get(key) for key in names if key not in ('skip_reason', 'skip_receipt_sha256')},
                         'skip_reason': '' if row['skip_reason'] is None else row['skip_reason']['reason'],
                         'skip_receipt_sha256': '' if row['skip_receipt'] is None else row['skip_receipt']['sha256']})
    return output.getvalue()


def markdown(result):
    lines = [SIGNATURE, '', '# CROWN-2 H23-S0: saved baseline and preprocessing calibration', '',
             '| Scope | Status |', '|---|---|',
             '| Saved-artifact audit | ' + result['status'] + ' |',
             '| Reversibility/method | ' + result['method_gate'] + ' |',
             '| Main own H23 archive/byte gate | NOT RUN |',
             '| Speed | NOT RUN |', '| Whole-codec crown | NOT ESTABLISHED |', '']
    if result['status'] != 'PASS':
        return '\n'.join(lines + ['Audit error: ' + result.get('reason', 'unknown'), ''])
    lines += ['Complete bsc 0e0 uses each original DEV-2 piece as one full block.',
              'Its actual header and all returned bytes are included. Transformed lengths below',
              'are pre-BWT diagnostics, **not compressed archives**. They do not select the later',
              'complete-archive winner, establish byte admission or predict speed.', '',
              '| Piece | Original B | Full bsc B | Plain B | E8/E9 B | Dictionary B | Diagnostic minimum B |',
              '|---|---:|---:|---:|---:|---:|---:|']
    for row in result['pieces']:
        lengths = row['transformed_bytes']
        lines.append('| ' + row['piece'] + ' | ' + str(row['original_bytes']) + ' | ' +
                     str(row['bsc_packet_bytes']) + ' | ' + str(lengths['plain']) + ' | ' +
                     str(lengths['e8e9']) + ' | ' + str(lengths.get('dict', 'inapplicable')) +
                     ' | ' + str(row['diagnostic_min_transformed_bytes']) + ' |')
    lines += ['', 'Complete seven-piece bsc total: **' + str(result['total_bsc_packet_bytes']) + ' B**.',
              'Diagnostic sum of minimum transformed lengths: **' +
              str(result['diagnostic_min_transformed_total']) + ' B**.', '',
              '| Preregistered event | Probability | Fact | Outcome |', '|---|---:|---:|---|']
    for row in result['forecasts']:
        lines.append('| ' + row['event'] + ' | ' + str(row['probability_percent']) + '% | ' +
                     str(row['value']) + ' | ' + ('HIT' if row['hit'] else 'MISS') + ' |')
    lines += ['', 'Reference-only Silesia: exact **50,266,774 B**, fixed original SHA256',
              SILESIA_SHA + '. The full packet is retained. Restored reference bytes',
              'were hashed and checked by the producer before their deliberate transport exclusion;',
              'this saved-data audit validates that receipt and does not claim to rehash absent bytes.',
              'No own Silesia archive, transform selection or speed measurement ran.', '',
              'Native controls: 40 libsais BWT cases, 3 strict full bsc cases, 1 explicit store',
              'control, 39 preprocessing attempts; dictionary skips remain separately counted.',
              'Known BWT, E8/E9 and dictionary controls and corruption rejection passed.', '',
              'Source ' + result['source_sha'] + '; calibration ' + result['calibration_commit'] + '.',
              'Full logs, inventories, binaries and prepared data are private evidence. The open PR',
              'gets only this curated table/report and a shared relative path/size/SHA256 manifest.',
              'No cloud wall-clock or instruction value is a speed claim.', '']
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--source-sha', required=True)
    parser.add_argument('--calibration-commit', required=True)
    args = parser.parse_args()
    need(re.fullmatch('[0-9a-f]{40}', args.source_sha) is not None and
         re.fullmatch('[0-9a-f]{40}', args.calibration_commit) is not None, 'full expected source/calibration required')
    source, output = args.artifacts.absolute(), args.output.absolute()
    need(not output.exists() and output != source, 'fresh separate audit output required')
    artifacts = None
    try:
        artifacts = Artifacts(source)
        result = analyze(artifacts, args.source_sha, args.calibration_commit)
    except (Invalid, KeyError, TypeError, ValueError, ArithmeticError, OSError, tarfile.TarError) as error:
        result = dict(schema='crown2-h23-s0-saved-cloud-analysis-v1', status='ERROR',
                      method_gate='PENDING', reason=repr(error), rows=[], pieces=[])
    result.update(analyzer_sha256=sha_bytes(Path(__file__).read_bytes()), artifact_source=str(source),
                  artifact_archive_sha256=artifacts.archive_sha256 if artifacts else None,
                  saved_file_inventory=artifacts.records if artifacts else {})
    output.mkdir(parents=True, exist_ok=False)
    (output / 'analysis.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n', encoding='utf-8')
    (output / 'TABLE.csv').write_text(table(result['rows']), encoding='utf-8', newline='')
    (output / 'RESULTS.md').write_text(markdown(result), encoding='utf-8')
    (output / 'SHA256SUMS.txt').write_text(''.join(row['sha256'] + ' *' + name + '\n'
        for name, row in sorted(result['saved_file_inventory'].items())), encoding='utf-8')
    print(json.dumps(dict(status=result['status'], method_gate=result['method_gate'], output=str(output))))
    return 0 if result['status'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(main())
