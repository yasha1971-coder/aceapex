#!/usr/bin/env python3
"""Independent saved full-archive H23 audit; no codec, counter or timer runs."""
import argparse
import csv
from fractions import Fraction
import io
import json
from pathlib import Path, PurePosixPath
import re
import struct
import tarfile

from analyze_entropy_v3_cloud import (
    Artifacts as BaseArtifacts, Invalid, display, exact, natural, need, sha_bytes,
)

HERE = Path(__file__).resolve().parent
PIECES = ('d2_text_en', 'd2_text_src', 'd2_x86', 'd2_table_sdf',
          'd2_table_db', 'd2_image', 'd2_xml')
STEMS = ('bsc', 'own-v3', 'own-qf')
FAMILIES = ('own-v3', 'own-qf')
FILTER_NAMES = ('plain', 'e8e9', 'dict')
BUDGET = 64 * 1024 * 1024
PROBE = '/work/crown2/build/crown2_h23_probe'
SOURCE = '/work/crown2/source/research/crown2-bwt'
BUILD = '/work/crown2/build'
SIGNATURE = "[written by ChatGPT (AI) at the author's request; checked by the author]"
COUNTER_ERRORS = {
    'h23_probe: cloud instructions counter unavailable',
    'h23_probe: start instructions counter',
    'h23_probe: stop instructions counter',
    'h23_probe: read instructions counter',
}


def _crc_table():
    table = []
    for value in range(256):
        for unused in range(8):
            value = (value >> 1) ^ (0x82f63b78 if value & 1 else 0)
        table.append(value)
    return tuple(table)


CRC_TABLE = _crc_table()


def crc_update(state, data):
    for byte in data:
        state = CRC_TABLE[(state ^ byte) & 255] ^ (state >> 8)
    return state


def crc32c(data):
    return crc_update(0xffffffff, data) ^ 0xffffffff


class _Tap:
    def __init__(self, stream, own):
        self.stream, self.own = stream, own
        self.position = 0
        self.prefix = bytearray()
        self.crc = 0xffffffff

    def read(self, count=-1):
        data = self.stream.read(count)
        if data:
            if len(self.prefix) < 128:
                self.prefix.extend(data[:128 - len(self.prefix)])
            if self.own:
                start = max(0, 64 - self.position)
                if start < len(data):
                    self.crc = crc_update(self.crc, data[start:])
            else:
                self.crc = crc_update(self.crc, data)
            self.position += len(data)
        return data


class Artifacts(BaseArtifacts):
    """Keep the existing stable bounded inventory; add independent frame CRCs."""
    def __init__(self, source):
        self.body_crcs, self.original_crcs = {}, {}
        super().__init__(source)

    def consume(self, name, size, stream):
        path = PurePosixPath(name)
        own = name.startswith('prepared/') and path.name.endswith('.packet') and path.name != 'bsc.packet'
        original = name.startswith('prepared/') and path.name == 'original.bin'
        if own or original:
            tap = _Tap(stream, own)
            super().consume(name, size, tap)
            self.prefix[name] = bytes(tap.prefix)
            (self.body_crcs if own else self.original_crcs)[name] = tap.crc ^ 0xffffffff
        elif name.startswith('prepared/') and name.endswith('.json'):
            need(0 <= size <= 65536, 'H23 metadata JSON exceeds bound')
            data = bytearray()
            while len(data) < size:
                part = stream.read(size - len(data))
                need(bool(part), 'short H23 metadata JSON')
                data.extend(part)
            need(not stream.read(1), 'oversized H23 metadata JSON')
            data = bytes(data)
            super().consume(name, size, io.BytesIO(data))
            self.text[name] = data
        else:
            super().consume(name, size, stream)


def sha_value(value, reason):
    need(isinstance(value, str) and re.fullmatch('[0-9a-f]{64}', value) is not None, reason)
    return value


def source_value(value, reason):
    need(isinstance(value, str) and re.fullmatch('[0-9a-f]{40}', value) is not None, reason)
    return value


def reference_lock():
    data = (HERE / 'H23_REFERENCE_LOCK.json').read_bytes()
    ref = json.loads(data)
    lock_data = (HERE / 'LOCK.json').read_bytes()
    inputs = json.loads(lock_data)['selection_set']['inputs']
    need(ref['schema'] == 'crown2-h23-reference-lock-v1' and ref['inputs'] == inputs and
         set(inputs) == set(PIECES) and set(ref['pieces']) == set(PIECES) and
         sum(r['bytes'] for r in inputs.values()) == 41943040, 'H23 full-reference LOCK/input set differs')
    source_value(ref['s0_source_sha'], 'invalid S0 source binding')
    source_value(ref['s0_calibration_commit'], 'invalid S0 calibration binding')
    sha_value(ref['s0_artifact_sha256'], 'invalid S0 artifact binding')
    for piece in PIECES:
        row = ref['pieces'][piece]
        need(type(row['bytes']) is int and 28 <= row['bytes'] <= inputs[piece]['bytes'] + 28,
             'invalid locked full-bsc packet length')
        sha_value(row['sha256'], 'invalid locked full-bsc packet digest')
    need(ref['total_bsc_packet_bytes'] == sum(r['bytes'] for r in ref['pieces'].values()),
         'locked complete bsc total differs')
    known = ref['reference_silesia']
    need(known['bytes'] == 50266774 and known['original_bytes'] == 211947520 and
         known['original_sha256'] == 'a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2',
         'locked reference-only Silesia known answer differs')
    sha_value(known['sha256'], 'invalid locked Silesia packet digest')
    return ref, inputs, sha_bytes(data), sha_bytes(lock_data)


def var(data, position, maximum):
    value = 0
    for index in range(5):
        need(position < len(data), 'short H23 inner entropy header')
        byte = data[position]
        position += 1
        need(index != 4 or byte < 16, 'H23 inner integer overflow')
        value |= (byte & 127) << (index * 7)
        if byte < 128:
            need((index == 0 or byte != 0) and value <= maximum,
                 'noncanonical/excessive H23 inner integer')
            return value, position
    raise Invalid('unterminated H23 inner integer')


def frame_header(artifacts, path, original_n, entropy, original_crc):
    rec, prefix = artifacts.record(path), artifacts.prefix[path]
    need(len(prefix) >= 64 and prefix[:8] == b'C2BWT001', 'wrong full H23 frame magic')
    fields = struct.unpack('<14I', prefix[8:64])
    n, m, frame_n, entropy_n, rate, count, filt, ent, orig_crc, body_crc, head_crc, z0, z1, z2 = fields
    need(n == original_n and n < 1 << 24 and m < 1 << 24 and frame_n == rec['bytes'] and
         count <= 8 and 8 <= entropy_n <= m + 64 and 64 + 4 * count + entropy_n == frame_n and
         (z0, z1, z2) == (0, 0, 0) and filt in (0, 1, 2) and ent == entropy,
         'full H23 protected frame fields/accounting differ')
    need(filt == 2 or m == n, 'size-preserving H23 filter changed length')
    expected_rate = 2
    while expected_rate < (m + 7) // 8:
        expected_rate *= 2
    need(rate == expected_rate and count == (0 if m == 0 else 1 + (m - 1) // rate),
         'full H23 fixed sampling/index count differs')
    header = bytearray(prefix[:64])
    header[48:52] = bytes(4)
    need(crc32c(header) == head_crc and artifacts.body_crcs[path] == body_crc and orig_crc == original_crc,
         'full H23 header/body/original CRC32C differs')
    need(len(prefix) >= 64 + 4 * count, 'missing H23 auxiliary indexes')
    indexes = struct.unpack('<' + str(count) + 'I', prefix[64:64 + 4 * count])
    need(len(set(indexes)) == count and all(1 <= index <= m for index in indexes),
         'invalid/duplicate H23 auxiliary indexes')
    start = 64 + 4 * count
    data = prefix[start:]
    magics = (b'C2ENT003', b'C2QF0001', b'C2QF0002', b'C2QF0003')
    need(0 <= ent < len(magics) and len(data) >= 8 and data[:8] == magics[ent],
         'full H23 entropy payload magic differs')
    position = 8
    if ent == 0:
        values = []
        for maximum in (1, 65536, 256, 7, (1 << 24) - 1, 4):
            value, position = var(data, position, maximum)
            values.append(value)
        mode, chunk, groups, shift, inner_n, lanes = values
        need(chunk == 65536 and groups == 256 and shift == 5 and inner_n == m and lanes == min(4, m),
             'full H23 v3 is not fixed groups256/shift5')
    else:
        values = []
        for maximum in (1, (1 << 24) - 1, 4, 65536):
            value, position = var(data, position, maximum)
            values.append(value)
        mode, inner_n, lanes, chunk = values
        need(inner_n == m and lanes == min(4, m) and chunk == 65536,
             'full H23 future-frequency header differs')
    need((mode == 0 and entropy_n == position + m) or
         (mode == 1 and (m == 0 or entropy_n > position)),
         'full H23 RAW/coded entropy extent differs')
    return dict(original_bytes=n, transformed_bytes=m, frame_bytes=frame_n, entropy_bytes=entropy_n,
                sampling_rate=rate, index_count=count, indexes=list(indexes), filter=filt,
                entropy=ent, original_crc32c=orig_crc, body_crc32c=body_crc, header_crc32c=head_crc,
                raw_fallback=mode == 0)


def method(artifacts, saved):
    value = artifacts.json('evidence/selftest.stdout')
    need(saved['method_selftest'] == value and value['event'] == 'h23_selftest_pass',
         'H23 method receipt/native output differs')
    expected = dict(fixtures=13, cases=26, forced_filter_attempts=78, baseline_cases=3,
                    store_controls=1, full_ans_controls=2, full_raw_controls=2, qf_ans_controls=2)
    need(all(type(value[k]) is int and value[k] == v for k, v in expected.items()) and
         all(value[k] is True for k in ('preprocess_selftest', 'qf_model_selftest', 'v3_model_selftest',
             'bwt_known_answer', 'candidate_selection', 'negative_controls')),
         'H23 native small-method grid differs')
    done = natural(value['forced_filter_encodes'], 'invalid forced encode count')
    skipped = natural(value['forced_filter_skips'], 'invalid forced skip count')
    need(done >= 52 and skipped <= 26 and done + skipped == 78,
         'H23 method forced-filter accounting differs')
    return value


def command_map(artifacts, saved):
    commands = {}
    for command in saved['commands']:
        label = command['label']
        need(isinstance(label, str) and re.fullmatch('[a-z0-9-]+', label) is not None and
             label not in commands and type(command['returncode']) is int,
             'unsafe/duplicate/incomplete H23 command')
        need(isinstance(command['argv'], list) and all(isinstance(x, str) for x in command['argv']),
             'invalid H23 command argv')
        for suffix in ('stdout', 'stderr'):
            need(artifacts.record('evidence/' + label + '.' + suffix)['sha256'] ==
                 sha_value(command[suffix + '_sha256'], 'invalid command stream digest'),
                 'H23 command stream binding differs')
        commands[label] = command
    streams = {name for name in artifacts.records if name.startswith('evidence/') and
               name.endswith(('.stdout', '.stderr'))}
    need(streams == {'evidence/' + label + '.' + suffix for label in commands
                     for suffix in ('stdout', 'stderr')}, 'unbound/extra H23 command streams')
    return commands


def positive(artifacts, commands, saved):
    label = 'counter-positive-control'
    need(label in commands and commands[label]['argv'] ==
         ['sudo', '-n', 'taskset', '-c', '0', PROBE, 'counter_positive_control', 'cloud'],
         'H23 counter positive control scope differs')
    command, receipt = commands[label], saved['counter_positive_control']
    need(receipt['command_label'] == label, 'H23 counter control receipt label differs')
    if command['returncode'] != 0:
        reason = artifacts.text['evidence/' + label + '.stderr'].decode(errors='replace').strip()
        need(reason in COUNTER_ERRORS and not artifacts.text['evidence/' + label + '.stdout'].strip() and
             receipt['status'] == 'UNAVAILABLE' and receipt['native'] is None and receipt['reason'] == reason,
             'counter failure was not a pure setup/read failure')
        return False
    try:
        native = artifacts.json('evidence/' + label + '.stdout')
    except (ValueError, UnicodeError):
        native = None
    need(receipt['native'] == native, 'positive-control native receipt differs')
    if isinstance(native, dict):
        need(native.get('event') == 'counter_positive_control' and native.get('known_answer') is True and
             type(native.get('iterations')) is int and native['iterations'] == 1048576 and
             type(native.get('checksum')) is int and native['checksum'] == 549755289600,
             'counter-control known-answer metadata differs')
        available = type(native.get('instructions')) is int and native['instructions'] > 0
    else:
        available = False
    need(receipt['status'] == ('AVAILABLE' if available else 'UNAVAILABLE') and
         (receipt['reason'] is None if available else isinstance(receipt['reason'], str)),
         'counter admission does not match actual positive retired-instruction count')
    return available


def analyze(artifacts, expected_source, expected_calibration, stage='h23'):
    need(stage in ('h23', 'h24'), 'unsupported complete-archive analysis')
    is_h24 = stage == 'h24'
    families = FAMILIES + ('own-qf4', 'own-qf6') if is_h24 else FAMILIES
    stems = ('bsc',) + families
    representation_count = len(PIECES) * len(stems)
    candidate_count = len(PIECES) * len(families) * 3
    saved = artifacts.json('evidence/cloud-result.json')
    need(saved['schema'] == f'crown2-{stage}-cloud-v1' and saved['stage'] == stage and
         saved['status'] == 'PASS' and saved['phase'] == 'COMPLETE' and saved['method_gate'] == 'PASS' and
         saved['no_cloud_speed_measurements'] is True and saved['own_silesia_run'] is False,
         'main H23 cloud method did not complete')
    source = source_value(saved['source_sha'], 'invalid H23 source SHA')
    calibration = source_value(saved['calibration_commit'], 'invalid H23 calibration SHA')
    need(source == expected_source and calibration == expected_calibration,
         'H23 source/calibration differs from frozen requested attempt')
    ref, inputs, ref_sha, lock_sha = reference_lock()
    need(saved['reference_lock'] == ref and saved['reference_lock_sha256'] == ref_sha and
         saved['lock_sha256'] == lock_sha, 'H23 reference/input LOCK binding differs')
    manifest = saved['inputs']
    need(manifest['stage'] == stage and manifest['source_sha'] == source and
         manifest['calibration_commit'] == calibration and manifest['inputs'] == inputs,
         'H23 seven-input transport manifest differs')
    sha_value(manifest['source_archive_sha256'], 'invalid source transport archive digest')
    for record in inputs.values():
        need(type(record['bytes']) is int and record['bytes'] in (4194304, 8388608) and
             BUDGET % record['bytes'] == 0, 'input does not divide original-byte budget')
        sha_value(record['sha256'], 'invalid original input digest')
    for value in (saved['cloud_host_start'], saved['cloud_host_end']):
        need(isinstance(value['hostname'], str) and value['hostname'].startswith('crown2-bwt-') and
             value['affinity'] == [0] and value['logical_cpus'] == 4, 'H23 cloud CPU scope differs')
        sha_value(value['cpuinfo_sha256'], 'invalid cloud cpuinfo digest')
    for key in ('hostname', 'kernel', 'cpu'):
        need(saved['cloud_host_start'][key] == saved['cloud_host_end'][key], 'H23 cloud identity changed')
    commands = command_map(artifacts, saved)
    admitted = positive(artifacts, commands, saved)
    base_commands = {
        'compiler': ['g++', '--version'],
        'configure': ['cmake', '-S', SOURCE, '-B', BUILD, '-DCMAKE_BUILD_TYPE=Release',
                      '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'],
        'build': ['cmake', '--build', BUILD, '--target', 'crown2_h23_probe', '-j4'],
        'linked-libraries': ['ldd', PROBE],
        'probe-dynamic': ['readelf', '-d', PROBE],
        'baseline-exports': ['nm', '-D', '--defined-only', BUILD + '/libcrown2_baseline.so'],
        'selftest': [PROBE, 'selftest'],
        'prepare': [PROBE, 'prepare_h24' if is_h24 else 'prepare', '/work/crown2/inputs', '/work/crown2/prepared'],
    }
    if is_h24:
        base_commands['selftest-h24'] = [PROBE, 'selftest_h24']
    count_labels = {'instructions-' + piece.replace('_', '-') + '-' + stem
                    for piece in PIECES for stem in stems}
    need(set(commands) == set(base_commands) | {'counter-positive-control'} |
         (count_labels if admitted else set()), 'H23 command grid differs')
    for label, argv in base_commands.items():
        need(commands[label]['returncode'] == 0 and commands[label]['argv'] == argv,
             'required H23 command failed or scope differs: ' + label)
    exports = artifacts.text['evidence/baseline-exports.stdout'].decode()
    need('libsais' not in exports and 'bsc_' not in exports and all(x in exports for x in
         ('baseline_archive_encode', 'baseline_archive_decode')), 'H23 baseline DSO isolation differs')
    dynamic = artifacts.text['evidence/probe-dynamic.stdout'].decode()
    need('$ORIGIN' in dynamic and 'libcrown2_baseline.so' in dynamic, 'H23 sibling DSO lookup differs')
    selftest = method(artifacts, saved)
    legacy = None
    if is_h24:
        control = artifacts.json('evidence/selftest-h24.stdout')
        need(control == saved['h24_selftest'] and control['event'] == 'h24_selftest_pass' and
             control['cases'] == 52 and control['forced_filter_attempts'] == 156 and
             control['forced_filter_encodes'] + control['forced_filter_skips'] == 156 and
             control['full_ans_controls'] == 4 and control['full_raw_controls'] == 4 and
             control['qf_ans_controls'] == 10 and control['uniform_rank_suffix_controls'] is True and
             control['legacy_formats'] is True and control['negative_controls'] is True,
             'H24 uniform/corruption control differs')
        legacy_raw = (HERE / 'H24_LEGACY_LOCK.json').read_bytes()
        legacy = json.loads(legacy_raw)['by_piece']
        need(sha_bytes(legacy_raw) == saved['legacy_lock_sha256'] and set(legacy) == set(PIECES) and
             all(set(rec) == {'bsc', 'own-v3', 'own-qf'} for rec in legacy.values()),
             'H24 legacy packet grid differs')
    binaries = saved['binaries']
    need(set(binaries) == {'crown2_h23_probe', 'libcrown2_baseline.so'}, 'unexpected H23 binary set')
    for name, value in binaries.items():
        artifacts.record('bin/' + name, value)
        need(artifacts.prefix['bin/' + name][:4] == b'\x7fELF', 'non-ELF H23 native file')
    artifacts.record('bin/compile_commands.json')
    need({name for name in artifacts.records if name.startswith('bin/')} ==
         {'bin/crown2_h23_probe', 'bin/libcrown2_baseline.so', 'bin/compile_commands.json'},
         'unregistered H23 binary')

    native = [json.loads(line) for line in artifacts.text['evidence/prepare.stdout'].splitlines() if line.strip()]
    need(len(native) == candidate_count + len(PIECES) and all(isinstance(row, dict) for row in native),
         'H23 native prepare must contain 42 candidate and 7 summary events')
    expected_order = []
    for piece in PIECES:
        expected_order += [('h23_candidate_prepared', piece, stem, filt)
                           for stem in families for filt in range(3)]
        expected_order.append(('h23_piece_prepared', piece, None, None))
    need([(r['event'], r['piece'], r.get('codec'), r.get('filter')) for r in native] == expected_order,
         'H23 native prepared event order/grid differs')
    native_candidates = {(r['piece'], r['codec'], r['filter']): r for r in native
                         if r['event'] == 'h23_candidate_prepared'}
    for row in native:
        need(row['original_bytes'] == inputs[row['piece']]['bytes'], 'native original length differs')
        if row['event'] == 'h23_piece_prepared':
            need(row['representations'] == len(stems) and row['roundtrip'] is True, 'native selected-row summary differs')
    need(len(saved['representations']) == representation_count and len(saved['candidate_records']) == candidate_count,
         'H23 producer selected/candidate grid differs')
    candidate_map = {}
    expected_files, candidates, rows, row_map = set(), [], [], {}
    for piece in PIECES:
        path = 'prepared/' + piece + '/original.bin'
        artifacts.record(path, inputs[piece])
        need(path in artifacts.original_crcs, 'missing independently computed original CRC')
        expected_files.add(path)
    for rec in saved['candidate_records']:
        piece, stem, filt = rec['piece'], rec['stem'], rec['filter']
        need(piece in inputs and stem in families and type(filt) is int and filt in (0, 1, 2) and
             (piece, stem, filt) not in candidate_map and rec['entropy_id'] == families.index(stem),
             'unexpected/duplicate H23 candidate identity')
        state = natural(rec['state'], 'invalid candidate state')
        need(state in (0, 1, 2), 'unknown candidate state')
        prefix = 'prepared/' + piece + '/candidates/' + stem + '-' + FILTER_NAMES[filt]
        native_row = native_candidates[piece, stem, filt]
        need(native_row['state'] == state, 'native candidate state differs')
        row = dict(piece=piece, stem=stem, filter=filt, state=state, packet=None,
                   packet_bytes=None, packet_sha256=None, transformed_bytes=None,
                   frame_header=None, skip=None, skip_record=None)
        if state == 0:
            path = prefix + '.packet'
            need(rec['packet'] == path and rec['skip'] is None and rec['skip_record'] is None,
                 'encoded candidate path/skip differs')
            value = artifacts.record(path, rec['packet_record'])
            parsed = frame_header(artifacts, path, inputs[piece]['bytes'], families.index(stem),
                                  artifacts.original_crcs['prepared/' + piece + '/original.bin'])
            need(parsed['filter'] == filt and rec['packet_bytes'] == value['bytes'] and
                 rec['trans_n'] == parsed['transformed_bytes'] and
                 native_row['packet_bytes'] == value['bytes'] and
                 native_row['trans_n'] == parsed['transformed_bytes'] and native_row['roundtrip'] is True,
                 'encoded candidate actual bytes/header/native receipt differ')
            row.update(packet=path, packet_bytes=value['bytes'], packet_sha256=value['sha256'],
                       transformed_bytes=parsed['transformed_bytes'], frame_header=parsed)
            expected_files.add(path)
        else:
            path = prefix + '.skipped.json'
            need(filt == 2 and rec['packet'] is None and rec['packet_record'] is None and
                 rec['packet_bytes'] is None and rec['trans_n'] is None and rec['skip'] == path and
                 native_row['packet_bytes'] is None and native_row['trans_n'] is None and
                 native_row['roundtrip'] is None, 'skipped candidate has fake bytes or illegal scope')
            receipt = dict(filter=filt, entropy=families.index(stem), state=state,
                           trans_n=None, packet_bytes=None)
            artifacts.record(path, rec['skip_record'])
            need(artifacts.json(path) == receipt, 'candidate skip receipt differs')
            row.update(skip=path, skip_record=rec['skip_record'])
            expected_files.add(path)
        candidates.append(row)
        candidate_map[piece, stem, filt] = row
    need(set(candidate_map) == {(p, s, f) for p in PIECES for s in families for f in range(3)},
         'candidate grid is incomplete')
    for rec in saved['representations']:
        piece, stem = rec['piece'], rec['stem']
        need(piece in inputs and stem in stems and (piece, stem) not in row_map,
             'unexpected/duplicate selected representation')
        original = inputs[piece]
        path = 'prepared/' + piece + '/' + stem + '.packet'
        restored = 'prepared/' + piece + '/' + stem + '.restored.bin'
        is_ref = stem == 'bsc'
        need(rec['reference'] is is_ref and rec['packet'] == path and
             rec['original_bytes'] == original['bytes'] and rec['original_sha256'] == original['sha256'] and
             rec['original'] == 'prepared/' + piece + '/original.bin' and
             rec['restored_original'] == restored and rec['restored_original_sha256'] == original['sha256'] and
             rec['byte_equal'] is True, 'selected representation original/restoration binding differs')
        value = artifacts.record(path, rec)
        if is_h24 and stem in legacy[piece]:
            need(value == legacy[piece][stem], 'H24 legacy packet drifted: ' + piece + '/' + stem)
        artifacts.record(restored, original)
        expected_files.update({path, restored})
        row = dict(piece=piece, stem=stem, reference=is_ref, entropy_id=None if is_ref else families.index(stem),
                   packet=path, packet_bytes=value['bytes'], packet_sha256=value['sha256'],
                   original_bytes=original['bytes'], original_sha256=original['sha256'],
                   original=rec['original'], restored_original=restored,
                   restored_original_sha256=original['sha256'], filter=None, transformed_bytes=None,
                   frame_header=None, instruction_status='PENDING')
        if is_ref:
            need(value == ref['pieces'][piece] and rec['entropy_id'] is None and rec['filter'] is None and
                 rec['transformed_bytes'] is None and rec['choice'] is None and rec['choice_path'] is None and
                 rec['choice_record'] is None, 'full bsc reference packet drifted from S0')
        else:
            ent = families.index(stem)
            parsed = frame_header(artifacts, path, original['bytes'], ent,
                                  artifacts.original_crcs['prepared/' + piece + '/original.bin'])
            choice_path = 'prepared/' + piece + '/' + stem + '.choice.json'
            artifacts.record(choice_path, rec['choice_record'])
            choice = artifacts.json(choice_path)
            need(rec['choice_path'] == choice_path and rec['choice'] == choice and
                 set(choice) == {'filter', 'entropy', 'orig_n', 'trans_n', 'packet_bytes', 'candidates'} and
                 choice['entropy'] == ent and choice['orig_n'] == original['bytes'] and
                 choice['packet_bytes'] == value['bytes'] and len(choice['candidates']) == 3 and
                 [r['filter'] for r in choice['candidates']] == [0, 1, 2],
                 'selected choice JSON identity differs')
            group = [candidate_map[piece, stem, filt] for filt in range(3)]
            for stats, candidate in zip(choice['candidates'], group):
                expected = dict(filter=candidate['filter'], state=candidate['state'],
                    trans_n=candidate['transformed_bytes'], packet_bytes=candidate['packet_bytes'])
                need(stats == expected, 'choice candidate statistics differ from actual retained candidates')
            encoded = [c for c in group if c['state'] == 0]
            need(bool(encoded), 'family has no complete encoded candidate')
            winner = min(encoded, key=lambda c: (c['packet_bytes'], c['filter']))
            need(choice['filter'] == winner['filter'] and choice['trans_n'] == winner['transformed_bytes'] and
                 value == dict(bytes=winner['packet_bytes'], sha256=winner['packet_sha256']) and
                 parsed == winner['frame_header'] and rec['entropy_id'] == ent and
                 rec['filter'] == winner['filter'] and rec['transformed_bytes'] == winner['transformed_bytes'],
                 'full-frame minimum/tie selection differs from all actual candidate packet bytes')
            row.update(filter=winner['filter'], transformed_bytes=winner['transformed_bytes'], frame_header=parsed)
            expected_files.add(choice_path)
        rows.append(row)
        row_map[piece, stem] = row
    need(set(row_map) == {(p, s) for p in PIECES for s in stems}, 'selected full-archive grid is incomplete')
    need({name for name in artifacts.records if name.startswith('prepared/')} == expected_files,
         'unregistered prepared data/own Silesia candidate or missing H23 files')
    reference_bytes = sum(row_map[piece, 'bsc']['packet_bytes'] for piece in PIECES)
    need(reference_bytes == ref['total_bsc_packet_bytes'] == saved['reference_packet_bytes'],
         'full-bsc aggregate differs from locked S0')
    comparisons = []
    for stem in families:
        total = sum(row_map[piece, stem]['packet_bytes'] for piece in PIECES)
        comparisons.append(dict(stem=stem, own_packet_bytes=total, reference_packet_bytes=reference_bytes,
            own_over_reference=exact(Fraction(total, reference_bytes)),
            within_plus_0_5_percent_total_packet_bytes=200 * total <= 201 * reference_bytes))
    need(saved['byte_comparison'] == [{k: v for k, v in row.items() if k != 'own_over_reference'}
                                    for row in comparisons], 'producer aggregate byte decision differs')
    byte_gate = 'PASS' if any(r['within_plus_0_5_percent_total_packet_bytes'] for r in comparisons) else 'MISS'
    portfolio = {}
    if is_h24:
        minima = {p: min(row_map[p, s]['packet_bytes'] for s in families) for p in PIECES}
        floor = sum(minima.values())
        options = [dict(piece=p, stem=s, minimum_portfolio_bytes=floor-minima[p]+row_map[p, s]['packet_bytes'])
                   for p in PIECES for s in families
                   if floor-minima[p]+row_map[p, s]['packet_bytes'] <= reference_bytes]
        portfolio = dict(strict_portfolio_cap=reference_bytes, minimum_portfolio_bytes=floor,
                         feasible_options=options, novel_feasible=any(
                             opt['stem'] in ('own-qf4', 'own-qf6') for opt in options))
        need(reference_bytes == 12266900 and all(saved[k] == v for k, v in portfolio.items()),
             'H24 feasible options disagree with exact complete-byte audit')
        byte_gate = 'PASS' if floor <= reference_bytes else 'MISS'
    need(saved['byte_gate'] == byte_gate, 'producer byte gate differs from actual complete frame totals')
    need(len(saved['instruction_rows']) == representation_count, 'H23 instruction grid is incomplete')
    seen = set()
    for rec in saved['instruction_rows']:
        key = rec['piece'], rec['stem']
        need(key in row_map and key not in seen, 'unexpected/duplicate H23 instruction cell')
        seen.add(key)
        row = row_map[key]
        repeats = BUDGET // row['original_bytes']
        label = 'instructions-' + row['piece'].replace('_', '-') + '-' + row['stem']
        need(rec['packet'] == row['packet'] and rec['packet_sha256'] == row['packet_sha256'] and
             rec['reference'] is row['reference'] and rec['repeats'] == repeats and
             rec['planned_decoded_bytes'] == BUDGET, 'H23 original-byte counter budget/identity differs')
        row.update(instruction_status=rec['status'], repeats=repeats, planned_decoded_bytes=BUDGET,
                   decoded_bytes=None, instructions=None, instructions_per_decode=None,
                   instructions_per_decoded_byte=None)
        if not admitted:
            need(rec['status'] == 'SKIPPED' and rec['command_label'] is None and
                 rec['decoded_bytes'] is None and rec['instructions'] is None and
                 rec['instructions_per_decode'] is None and rec['instructions_per_decoded_byte'] is None and
                 rec['output_bytes_checked_each_decode'] is None and label not in commands and
                 rec['reason'] == 'positive counter control unavailable; instruction command not executed',
                 'unadmitted counter cell falsely reports execution/counts')
            continue
        need(rec['command_label'] == label and rec['status'] in ('AVAILABLE', 'UNAVAILABLE') and
             commands[label]['argv'] == ['sudo', '-n', 'taskset', '-c', '0', PROBE, 'instructions',
                 '/work/crown2/' + row['packet'], '/work/crown2/' + row['original'],
                 str(repeats), row['stem'], 'cloud'], 'full-archive instruction scope differs')
        if rec['status'] == 'UNAVAILABLE':
            reason = artifacts.text['evidence/' + label + '.stderr'].decode(errors='replace').strip()
            need(commands[label]['returncode'] != 0 and reason in COUNTER_ERRORS and
                 not artifacts.text['evidence/' + label + '.stdout'].strip() and rec['reason'] == reason and
                 rec['decoded_bytes'] is None and rec['instructions'] is None and
                 rec['instructions_per_decode'] is None and rec['instructions_per_decoded_byte'] is None and
                 rec['output_bytes_checked_each_decode'] is None, 'counter failure hid an archive/codec failure')
            continue
        count = natural(rec['instructions'], 'invalid retired instruction count', positive=True)
        native_count = artifacts.json('evidence/' + label + '.stdout')
        need(commands[label]['returncode'] == 0 and native_count == rec['native'] and
             native_count['event'] == 'archive_instructions_complete' and native_count['codec'] == row['stem'] and
             native_count['original_bytes'] == row['original_bytes'] and native_count['repeats'] == repeats and
             native_count['decoded_bytes'] == BUDGET and native_count['archive_bytes'] == row['packet_bytes'] and
             native_count['untimed_warmups'] == 1 and native_count['roundtrip'] is True and
             native_count['instructions'] == count and 'archive_ns' not in native_count and
             rec['decoded_bytes'] == BUDGET and rec['output_bytes_checked_each_decode'] is True and
             rec['instructions_per_decode'] == dict(numerator=str(count), denominator=str(repeats)) and
             rec['instructions_per_decoded_byte'] == dict(numerator=str(count), denominator=str(BUDGET)),
             'native instruction count is not a complete original-byte decoder budget')
        row.update(decoded_bytes=BUDGET, instructions=count,
                   instructions_per_decode=exact(Fraction(count, repeats)),
                   instructions_per_decoded_byte=exact(Fraction(count, BUDGET)))
    available = sum(row['instruction_status'] == 'AVAILABLE' for row in rows)
    skipped = sum(row['instruction_status'] == 'SKIPPED' for row in rows)
    need(saved['available_instruction_cells'] == available and saved['skipped_instruction_cells'] == skipped and
         saved['instruction_counter'] == ('AVAILABLE' if available == representation_count else 'UNAVAILABLE' if not available else 'PARTIAL') and
         saved['instruction_grid_status'] == ('SKIPPED' if skipped == representation_count else 'COMPLETE'),
         'producer instruction coverage summary differs')
    for row in rows:
        ref_row = row_map[row['piece'], 'bsc']
        row.update(own_over_reference_packet_bytes=exact(Fraction(row['packet_bytes'], ref_row['packet_bytes'])),
                   within_plus_0_5_percent_piece_bytes=200 * row['packet_bytes'] <= 201 * ref_row['packet_bytes'])
    for comparison in comparisons:
        pair_rows = [row_map[piece, stem] for piece in PIECES for stem in ('bsc', comparison['stem'])]
        complete = all(row['instruction_status'] == 'AVAILABLE' for row in pair_rows)
        comparison['instruction_coverage_complete'] = complete
        for stem, prefix in (('bsc', 'reference'), (comparison['stem'], 'own')):
            group = [row_map[piece, stem] for piece in PIECES]
            fixed = Fraction(sum(r['instructions'] for r in group), 7 * BUDGET) if complete else None
            volume = (sum(Fraction(r['instructions'], r['repeats']) for r in group) /
                      sum(r['original_bytes'] for r in group)) if complete else None
            comparison[prefix + '_instructions_per_byte'] = None if fixed is None else exact(fixed)
            comparison[prefix + '_original_volume_instructions_per_byte'] = None if volume is None else exact(volume)
    return dict(schema=f'crown2-{stage}-saved-cloud-analysis-v1', status='PASS', method_gate='PASS',
        source_sha=source, calibration_commit=calibration, inputs=inputs, lock_sha256=lock_sha,
        reference_lock_sha256=ref_sha, reference_lock=ref,
        source_archive_sha256=manifest['source_archive_sha256'],
        source_binding_scope='Expected source/calibration and producer transport digest; source.tar is outside this artifact.',
        binary_hashes=binaries, method_selftest=selftest, counter_positive_control=saved['counter_positive_control'],
        rows=rows, candidate_rows=candidates, comparisons=comparisons,
        reference_packet_bytes=reference_bytes, byte_gate=byte_gate,
        eligible_families=[r['stem'] for r in comparisons if r['within_plus_0_5_percent_total_packet_bytes']],
        available_instruction_cells=available, skipped_instruction_cells=skipped,
        instruction_grid_status='SKIPPED' if skipped == representation_count else 'COMPLETE',
        cloud_host_start=saved['cloud_host_start'], cloud_host_end=saved['cloud_host_end'],
        producer_utc_start=saved['utc_start'], producer_utc_end=saved['utc_end'],
        h23_speed='NOT RUN', crown='NOT ESTABLISHED', **portfolio)


def table(rows):
    output = io.StringIO(newline='')
    fields = ('piece', 'stem', 'original_bytes', 'packet_bytes', 'filter', 'transformed_bytes',
              'packet_sha256', 'original_sha256', 'instruction_status', 'instructions',
              'instructions_per_decoded_byte', 'own_over_reference_packet_bytes',
              'within_plus_0_5_percent_piece_bytes')
    writer = csv.DictWriter(output, fieldnames=fields, lineterminator='\n')
    writer.writeheader()
    for row in rows:
        value = {key: row.get(key) for key in fields}
        for name in ('instructions_per_decoded_byte', 'own_over_reference_packet_bytes'):
            frac = value[name]
            value[name] = '' if frac is None else display(Fraction(int(frac['numerator']), int(frac['denominator'])), 9)
        writer.writerow(value)
    return output.getvalue()


def markdown(result):
    lines = [SIGNATURE, '', '# CROWN-2 H23: saved complete-archive cloud gate', '',
             '| Scope | Status |', '|---|---|',
             '| Saved artifact / method | ' + result['status'] + ' |',
             '| Exact complete-frame +0.5% byte gate | ' + result.get('byte_gate', 'PENDING') + ' |',
             '| Ace-core speed | NOT RUN |', '| Full Silesia crown | NOT ESTABLISHED |', '']
    if result['status'] != 'PASS':
        return '\n'.join(lines + ['Audit error: ' + result.get('reason', 'unknown'), ''])
    lines += ['These are complete block archives: all 64-byte own headers, dictionary metadata,',
              'libsais indexes, entropy payloads and checksums are charged. bsc uses its entire',
              'locked S0 packet. Each encoder selects only the minimum full frame over the three',
              'exclusive filters; exact ties use the lower Filter ID. All candidate packets/skip',
              'receipts and 21 selected restorations are independently bound to saved bytes.', '',
              '| Family | Own B | Full bsc B | Own/bsc | +0.5% | Instructions/B own / bsc |',
              '|---|---:|---:|---:|---|---:|']
    for row in result['comparisons']:
        own = row['own_instructions_per_byte']
        ref = row['reference_instructions_per_byte']
        counted = 'unavailable'
        if own is not None and ref is not None:
            counted = display(Fraction(int(own['numerator']), int(own['denominator']))) + ' / ' + \
                      display(Fraction(int(ref['numerator']), int(ref['denominator'])))
        lines.append('| ' + row['stem'] + ' | ' + str(row['own_packet_bytes']) + ' | ' +
                     str(row['reference_packet_bytes']) + ' | ' +
                     display(Fraction(row['own_packet_bytes'], row['reference_packet_bytes']), 9) +
                     ' | ' + ('PASS' if row['within_plus_0_5_percent_total_packet_bytes'] else 'MISS') +
                     ' | ' + counted + ' |')
    lines += ['', 'Byte decisions use exact integers 200*own<=201*bsc before rounding.',
              'C4 instructions cover complete decoders and a fixed 64 MiB of ORIGINAL bytes per',
              'cell, not transformed-byte volume. Counts are diagnostic and establish no speed HIT.',
              'A genuine native known-answer positive PMU count precedes all 21 counter commands;',
              'unavailable admission produces 21 SKIPPED cells with null actual counts/bytes.',
              'Both fixed-batch and original-volume instruction aggregates are retained in analysis.',
              'All own header/body/original CRC32C values and full-byte filter choices are audited.',
              'Main inputs are only the seven locked DEV-2 pieces; no own Silesia candidate ran.', '',
              'Source ' + result['source_sha'] + '; preregistration ' + result['calibration_commit'] + '.',
              'Complete raw logs, inventories, candidates and binaries remain private evidence.',
              'Public delivery is curated reports/tables/source and a shared safe SHA256 manifest.', '']
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--source-sha', required=True)
    parser.add_argument('--calibration-commit', required=True)
    args = parser.parse_args()
    source_value(args.source_sha, 'full expected source required')
    source_value(args.calibration_commit, 'full expected calibration required')
    source, output = args.artifacts.absolute(), args.output.absolute()
    need(not output.exists() and output != source and
         (not source.is_dir() or not output.is_relative_to(source)), 'fresh separate audit output required')
    artifacts = None
    try:
        artifacts = Artifacts(source)
        result = analyze(artifacts, args.source_sha, args.calibration_commit)
    except (Invalid, KeyError, TypeError, ValueError, ArithmeticError, OSError, AttributeError,
            IndexError, tarfile.TarError) as error:
        result = dict(schema='crown2-h23-saved-cloud-analysis-v1', status='ERROR', method_gate='PENDING',
                      byte_gate='PENDING', reason=repr(error), rows=[], candidate_rows=[], comparisons=[])
    result.update(analyzer_sha256=sha_bytes(Path(__file__).read_bytes()), artifact_source=str(source),
                  artifact_archive_sha256=artifacts.archive_sha256 if artifacts else None,
                  saved_file_inventory=artifacts.records if artifacts else {})
    output.mkdir(parents=True, exist_ok=False)
    (output / 'analysis.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n', encoding='utf-8')
    (output / 'TABLE.csv').write_text(table(result['rows']), encoding='utf-8', newline='')
    (output / 'RESULTS.md').write_text(markdown(result), encoding='utf-8')
    (output / 'SHA256SUMS.txt').write_text(''.join(row['sha256'] + ' *' + name + '\n'
        for name, row in sorted(result['saved_file_inventory'].items())), encoding='utf-8')
    print(json.dumps(dict(status=result['status'], method_gate=result['method_gate'],
                         byte_gate=result['byte_gate'], output=str(output))))
    return 0 if result['status'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(main())
