#!/usr/bin/env python3
"""Audit saved C4 H22b entropy-v2 artifacts; execute no codec or benchmark.

--artifacts accepts an extracted directory or a retained tar archive. Archives
are read without extraction. This program makes no speed measurement and does
not select an ace-core performance winner from cloud instruction counts.
"""
import argparse
import csv
from decimal import Decimal, localcontext
from fractions import Fraction
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import struct
import tarfile


HERE = Path(__file__).resolve().parent
PIECES = ('d2_text_en', 'd2_text_src', 'd2_x86', 'd2_table_sdf',
          'd2_table_db', 'd2_image', 'd2_xml')
CONFIGS = tuple((chunk, contexts, prior) for chunk in (16384, 65536)
                for contexts in (16, 32) for prior in (0, 64))
STEMS = ('qlfc',) + tuple('own-t%d-c%d-p%d' % config for config in CONFIGS)
BUDGET = 64 * 1024 * 1024
REFERENCE_PACKET_BYTES = 12265603
PROBE = '/work/crown2/build/crown2_entropy_v2_probe'
SIGNATURE = "[written by ChatGPT (AI) at the author's request; checked by the author]"
COUNTER_ERRORS = {
    'entropy_v2_probe: cloud instructions counter unavailable',
    'entropy_v2_probe: start instructions counter',
    'entropy_v2_probe: stop instructions counter',
    'entropy_v2_probe: read instructions counter',
}


class Invalid(ValueError):
    pass


def need(condition, reason):
    if not condition:
        raise Invalid(reason)


def natural(value, reason, positive=False):
    need(type(value) is int and (value > 0 if positive else value >= 0), reason)
    return value


def exact(value):
    value = Fraction(value)
    return dict(numerator=str(value.numerator), denominator=str(value.denominator))


def fraction(value):
    return Fraction(int(value['numerator']), int(value['denominator']))


def display(value, places=6):
    value = Fraction(value)
    with localcontext() as context:
        context.prec = 80
        return format(Decimal(value.numerator) / Decimal(value.denominator),
                      '.' + str(places) + 'f')


def sha_bytes(data):
    return hashlib.sha256(data).hexdigest()


def fingerprint(info):
    return (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns)


def safe_name(name, directory=False):
    path = PurePosixPath(name)
    need(name and not path.is_absolute() and '..' not in path.parts and
         '\\' not in name and all(c.isprintable() for c in name) and
         (name == path.as_posix() or directory and name == path.as_posix() + '/'),
         'unsafe artifact member: ' + repr(name))
    need(path.parts and path.parts[0] in ('evidence', 'prepared', 'bin'),
         'unexpected artifact root: ' + name)
    return path.as_posix()


class Artifacts:
    """One streaming inventory pass, including all bytes of every saved file."""
    def __init__(self, source):
        self.source = source
        self.records = {}
        self.text = {}
        self.prefix = {}
        self.total = 0
        self.archive_sha256 = None
        if source.is_dir():
            need(source.resolve() == source.absolute(), 'artifact directory contains a symlink ancestor')
            for number, path in enumerate(source.rglob('*'), 1):
                need(number <= 10000, 'artifact member count exceeds audit bound')
                need(not path.is_symlink(), 'artifact contains symlink: ' + str(path))
                need(path.is_file() or path.is_dir(), 'artifact contains a special file: ' + str(path))
                name = safe_name(path.relative_to(source).as_posix(), path.is_dir())
                if not path.is_file():
                    continue
                need(path.resolve().is_relative_to(source), 'artifact file escapes directory')
                before = path.stat()
                with path.open('rb') as stream:
                    self.consume(name, before.st_size, stream)
                after = path.stat()
                need(fingerprint(before) == fingerprint(after),
                     'artifact file changed during inventory: ' + name)
        else:
            need(source.is_file() and not source.is_symlink(), 'regular artifact archive required')
            original_stat = fingerprint(source.stat())
            digest = hashlib.sha256()
            with source.open('rb') as stream:
                need(fingerprint(os.fstat(stream.fileno())) == original_stat,
                     'artifact archive identity changed before hashing')
                for block in iter(lambda: stream.read(4 * 1024 * 1024), b''):
                    digest.update(block)
                need(fingerprint(os.fstat(stream.fileno())) == original_stat,
                     'artifact archive changed during hashing')
            need(not source.is_symlink() and fingerprint(source.stat()) == original_stat,
                 'artifact archive path changed after hashing')
            self.archive_sha256 = digest.hexdigest()
            seen = set()
            with source.open('rb') as archive_stream:
                need(fingerprint(os.fstat(archive_stream.fileno())) == original_stat,
                     'artifact archive identity changed before parsing')
                with tarfile.open(fileobj=archive_stream, mode='r|*') as archive:
                    for number, member in enumerate(archive, 1):
                        need(number <= 10000, 'artifact member count exceeds audit bound')
                        name = safe_name(member.name, member.isdir())
                        need(name not in seen, 'duplicate artifact member: ' + name)
                        seen.add(name)
                        need(member.isfile() or member.isdir(), 'artifact has link/device member: ' + name)
                        if member.isdir():
                            need(member.size == 0, 'artifact directory carries nonzero data: ' + name)
                            continue
                        stream = archive.extractfile(member)
                        need(stream is not None, 'unreadable artifact member: ' + name)
                        with stream:
                            self.consume(name, member.size, stream)
                need(fingerprint(os.fstat(archive_stream.fileno())) == original_stat,
                     'artifact archive changed during parsing')
            need(not source.is_symlink() and fingerprint(source.stat()) == original_stat,
                 'artifact archive path changed after parsing')

    def consume(self, name, size, stream):
        need(name not in self.records and 0 <= size <= 512 * 1024 * 1024,
             'duplicate or excessive artifact file: ' + name)
        self.total += size
        need(self.total <= 2 * 1024 * 1024 * 1024, 'artifact total exceeds two GiB')
        keep = name.startswith('evidence/') or name.endswith('/bwt-metadata.json')
        need(not keep or size <= 16 * 1024 * 1024, 'artifact text file exceeds audit bound')
        digest, prefix, text = hashlib.sha256(), bytearray(), bytearray()
        remaining = size
        while remaining:
            block = stream.read(min(4 * 1024 * 1024, remaining))
            need(bool(block), 'short artifact member: ' + name)
            remaining -= len(block)
            digest.update(block)
            if len(prefix) < 64:
                prefix.extend(block[:64 - len(prefix)])
            if keep:
                text.extend(block)
        need(not stream.read(1), 'artifact file larger than declared length: ' + name)
        self.records[name] = dict(bytes=size, sha256=digest.hexdigest())
        self.prefix[name] = bytes(prefix)
        if keep:
            self.text[name] = bytes(text)

    def record(self, name, expected=None):
        safe_name(name)
        need(name in self.records, 'missing artifact file: ' + name)
        actual = self.records[name]
        if expected is not None:
            need(actual['bytes'] == expected['bytes'] and actual['sha256'] == expected['sha256'],
                 'artifact SHA/size mismatch: ' + name)
        return actual

    def json(self, name):
        self.record(name)
        need(name in self.text, 'artifact JSON was not retained as bounded text: ' + name)
        return json.loads(self.text[name])


def config_tuple(value):
    need(isinstance(value, dict) and set(value) == {'token_chunk', 'contexts', 'prior_tokens'},
         'unexpected entropy configuration fields')
    result = (natural(value['token_chunk'], 'invalid token chunk', True),
              natural(value['contexts'], 'invalid context count', True),
              natural(value['prior_tokens'], 'invalid prior token count'))
    need(result in CONFIGS, 'configuration outside eight-cell registration')
    return result


def read_var(data, position, maximum):
    value = 0
    for i in range(5):
        need(position < len(data), 'short own entropy header')
        byte, position = data[position], position + 1
        need(i != 4 or byte & 240 == 0, 'own entropy integer overflow')
        value |= (byte & 127) << (7 * i)
        if not byte & 128:
            need((i == 0 or byte != 0) and value <= maximum, 'noncanonical/out-of-range own integer')
            return value, position
    raise Invalid('unterminated own entropy integer')


def packet_header(artifacts, name, piece, stem, original_n):
    record, data = artifacts.record(name), artifacts.prefix[name]
    need(len(data) >= 32 and data[:8] == b'C2E2P001', 'packet wrapper magic/size differs')
    kind, n, raw, length, original_crc, frame_crc = struct.unpack('<IIIIII', data[8:32])
    need(kind == (1 if stem == 'qlfc' else 0) and n == original_n and n < 1 << 24 and
         raw in (0, 1) and record['bytes'] == 32 + length, 'packet wrapper identity differs')
    if kind:
        need((raw == 1 and length == n) or (raw == 0 and 0 < length < n),
             'QLFC raw/compressed accounting differs')
        return dict(raw_fallback=bool(raw), payload_bytes=length, original_crc32c=original_crc,
                    inner_header=None)
    need(raw == 0 and data[32:40] == b'C2ENT002', 'own raw flag or entropy magic differs')
    position = 40
    values = []
    for maximum in (1, 65536, 32, 64, (1 << 24) - 1, 4):
        value, position = read_var(data, position, maximum)
        values.append(value)
    mode, chunk, contexts, prior, inner_n, lanes = values
    expected = re.fullmatch(r'own-t(\d+)-c(\d+)-p(\d+)', stem)
    need(expected is not None and (chunk, contexts, prior) == tuple(map(int, expected.groups())) and
         (chunk, contexts, prior) in CONFIGS and inner_n == n and lanes == min(4, n),
         'own entropy header configuration/length differs')
    if mode == 0:
        need(length == (position - 32) + n, 'own RAW payload extent differs')
    else:
        need(length > position - 32, 'own ANS payload lacks model/chunk data')
    return dict(raw_fallback=mode == 0, payload_bytes=length, original_crc32c=original_crc,
                inner_header=dict(mode=mode, token_chunk=chunk, contexts=contexts,
                                  prior_tokens=prior, n=inner_n, lanes=lanes))


def positive_control(artifacts, commands, saved):
    label = 'counter-positive-control'
    need(label in commands, 'native counter positive-control command missing')
    command = commands[label]
    need(command['argv'] == ['sudo', '-n', 'taskset', '-c', '0', PROBE,
                             'counter_positive_control', 'cloud'],
         'positive-control CPU/native/cloud scope differs')
    rec = saved['counter_positive_control']
    need(rec['command_label'] == label, 'positive-control command binding differs')
    if command['returncode'] != 0:
        diagnostic = artifacts.text['evidence/' + label + '.stderr'].decode(errors='replace').strip()
        need(diagnostic in COUNTER_ERRORS and rec['status'] == 'UNAVAILABLE' and
             rec['reason'] == diagnostic and rec['native'] is None and
             not artifacts.text['evidence/' + label + '.stdout'].strip(),
             'positive-control non-counter failure reclassified as unavailable')
        return False
    try:
        native = json.loads(artifacts.text['evidence/' + label + '.stdout'])
    except (ValueError, UnicodeError):
        native = None
    need(native == rec['native'], 'positive-control JSON differs from raw stdout')
    valid = False
    if isinstance(native, dict):
        need(native.get('known_answer') is not False, 'positive-control known answer failed')
        if native.get('known_answer') is True:
            need(type(native.get('iterations')) is int and native['iterations'] == 1048576 and
                 type(native.get('checksum')) is int and native['checksum'] == 549755289600,
                 'positive-control known-answer metadata differs')
        valid = (native.get('event') == 'counter_positive_control' and
                 native.get('known_answer') is True and
                 type(native.get('iterations')) is int and native['iterations'] == 1048576 and
                 type(native.get('checksum')) is int and native['checksum'] == 549755289600 and
                 type(native.get('instructions')) is int and native['instructions'] > 0)
    need(rec['status'] == ('AVAILABLE' if valid else 'UNAVAILABLE'),
         'positive-control availability differs from actual count and known answer')
    expected_reason = None if valid else 'positive control did not return a valid positive instructions count'
    need(rec['reason'] == expected_reason, 'positive-control reason differs')
    return valid


def analyze(artifacts, expected_source=None, expected_calibration=None):
    result_path = 'evidence/cloud-result.json'
    if result_path not in artifacts.records:
        return dict(status='PENDING', method_gate='PENDING', byte_gate='PENDING',
                    reason='cloud-result.json absent; retained attempt is incomplete', rows=[], comparisons=[])
    saved = artifacts.json(result_path)
    need(saved['schema'] == 'crown2-h22b-cloud-result-v1' and saved['stage'] == 'h22b' and
         saved['packet_magic'] == 'C2E2P001' and saved['inner_magic'] == 'C2ENT002',
         'unexpected cloud result schema/stage')
    if saved['status'] != 'PASS':
        return dict(status='PENDING' if saved['status'] == 'STARTED' else 'ERROR',
                    method_gate='PENDING', byte_gate='PENDING', producer_status=saved['status'],
                    reason=saved.get('error', 'cloud producer did not complete'), rows=[], comparisons=[])
    source, calibration = saved['source_sha'], saved['calibration_commit']
    need(re.fullmatch('[0-9a-f]{40}', source) is not None and
         re.fullmatch('[0-9a-f]{40}', calibration) is not None, 'full source/calibration commit required')
    need(expected_source is None or source == expected_source, 'source SHA differs from requested attempt')
    need(expected_calibration is None or calibration == expected_calibration,
         'calibration SHA differs from requested registration')
    lock_data = (HERE / 'LOCK.json').read_bytes()
    locked = json.loads(lock_data)['selection_set']['inputs']
    need(set(locked) == set(PIECES) and sum(v['bytes'] for v in locked.values()) == 41943040,
         'local authoritative DEV-2 LOCK differs')
    need(saved['lock_sha256'] == sha_bytes(lock_data), 'cloud source LOCK hash differs from audit LOCK')
    manifest = saved['inputs']
    need(manifest['stage'] == 'h22b' and manifest['source_sha'] == source and manifest['calibration_commit'] == calibration and
         manifest['inputs'] == locked and re.fullmatch('[0-9a-f]{64}', manifest['source_archive_sha256']) is not None,
         'transport/source/input manifest differs from frozen LOCK')
    need(saved['method_gate'] == 'PASS', 'cloud method gate did not PASS')
    commands = {}
    for command in saved['commands']:
        label = command['label']
        need(re.fullmatch('[a-z0-9-]+', label) is not None and label not in commands,
             'unsafe/duplicate cloud command label')
        need(type(command['returncode']) is int and isinstance(command['argv'], list),
             'cloud command status/argv types differ')
        for suffix in ('stdout', 'stderr'):
            name = 'evidence/' + label + '.' + suffix
            need(artifacts.record(name)['sha256'] == command[suffix + '_sha256'],
                 'saved command stream SHA differs: ' + label)
        if not label.startswith('instructions-') and label != 'counter-positive-control':
            need(command['returncode'] == 0, 'required cloud command failed: ' + label)
        commands[label] = command
    observed_streams = {name for name in artifacts.records if name.startswith('evidence/') and
                        name.endswith(('.stdout', '.stderr'))}
    expected_streams = {'evidence/' + label + '.' + suffix for label in commands
                        for suffix in ('stdout', 'stderr')}
    need(observed_streams == expected_streams, 'unbound/extra command streams in cloud artifact')
    required_commands = {'uname', 'compiler', 'glibc', 'configure', 'build',
                         'baseline-exports', 'probe-dynamic', 'linked-libraries', 'selftest', 'prepare'}
    expected_instruction_labels = {'instructions-' + piece.replace('_', '-') + '-' + stem
                                   for piece in PIECES for stem in STEMS}
    admitted = positive_control(artifacts, commands, saved)
    need(set(commands) == required_commands | {'counter-positive-control'} |
         (expected_instruction_labels if admitted else set()),
         'cloud command grid differs from method commands, positive control and admitted 63 cells')
    need(commands['selftest']['argv'] == [PROBE, 'selftest'] and
         commands['prepare']['argv'] == [PROBE, 'prepare', '/work/crown2/inputs', '/work/crown2/prepared'] and
         commands['build']['argv'] == ['cmake', '--build', '/work/crown2/build', '--target',
                                       'crown2_entropy_v2_probe', '-j', '4'],
         'native v2 method/build command scope differs')
    selftest = json.loads(artifacts.text['evidence/selftest.stdout'])
    need(saved['method_selftest'] == selftest and selftest['event'] == 'entropy_selftest_pass' and
         selftest['negative_controls'] is True and selftest['cases'] == 88 and
         selftest['reference_cases'] == 11 and selftest['adaptive_ans_controls'] == 24,
         'cloud selftest/ANS controls differ from native log')
    exports = artifacts.text['evidence/baseline-exports.stdout'].decode()
    need('libsais' not in exports and 'bsc_' not in exports and
         all(name in exports for name in ('baseline_entropy_encode', 'baseline_entropy_decode')),
         'saved baseline DSO exports do not satisfy isolation')
    need('$ORIGIN' in artifacts.text['evidence/probe-dynamic.stdout'].decode(),
         'saved probe dynamic metadata lacks sibling DSO lookup')
    prepared_rows = [json.loads(line) for line in artifacts.text['evidence/prepare.stdout'].splitlines()
                     if line.strip()]
    need(len(prepared_rows) == 7 and {r['piece'] for r in prepared_rows} == set(PIECES),
         'native prepare output lacks the exact seven pieces')
    for row in prepared_rows:
        need(row['event'] == 'entropy_piece_prepared' and row['bytes'] == locked[row['piece']]['bytes'] and
             row['representations'] == 9 and row['roundtrip'] is True,
             'native prepare output differs from nine-representation byte gate')
    binary_names = {'crown2_entropy_v2_probe', 'libcrown2_baseline.so'}
    need(set(saved['binaries']) == binary_names, 'unexpected cloud binary set')
    for name, record in saved['binaries'].items():
        artifacts.record('bin/' + name, record)
        need(artifacts.prefix['bin/' + name][:4] == b'\x7fELF', 'non-ELF cloud binary')
    expected_packets = {'prepared/' + piece + '/' + stem + '.packet' for piece in PIECES for stem in STEMS}
    observed_packets = {name for name in artifacts.records if name.endswith('.packet')}
    need(observed_packets == expected_packets, 'artifact packet grid is not exact seven by nine')
    need(len(saved['representations']) == 63, 'producer representation count differs')
    by_packet, by_piece, common = {}, {}, {}
    for piece, original in locked.items():
        need(original['bytes'] in (4194304, 8388608) and BUDGET % original['bytes'] == 0,
             'piece length does not divide fixed instruction budget')
        base = 'prepared/' + piece + '/'
        artifacts.record(base + 'original.bin', original)
        bwt = artifacts.record(base + 'bwt.bin')
        need(bwt['bytes'] == original['bytes'], 'common BWT length differs')
        metadata = artifacts.json(base + 'bwt-metadata.json')
        need(metadata['n'] == original['bytes'] and metadata['requested_k'] == 1 and
             type(metadata['primary']) is int and 1 <= metadata['primary'] <= original['bytes'] and
             metadata['starts'] == [metadata['primary']], 'invalid common inverse-BWT side information')
        common[piece] = dict(path=base + 'bwt-metadata.json', **artifacts.record(base + 'bwt-metadata.json'))
        by_piece[piece] = {}
    for rec in saved['representations']:
        packet, piece = rec['packet'], rec['piece']
        need(packet in expected_packets and packet not in by_packet and piece in locked and
             PurePosixPath(packet).parent.as_posix() == 'prepared/' + piece,
             'unexpected/duplicate representation identity')
        stem = PurePosixPath(packet).stem
        reference = stem == 'qlfc'
        config = None if reference else config_tuple(rec['configuration'])
        need(rec['reference'] is reference and (not reference or rec['configuration'] is None),
             'representation reference/configuration binding differs')
        if config is not None:
            need(stem == 'own-t%d-c%d-p%d' % config, 'representation stem/configuration differ')
        packet_rec = artifacts.record(packet, rec)
        n, original_sha = locked[piece]['bytes'], locked[piece]['sha256']
        base = 'prepared/' + piece + '/'
        bwt = artifacts.record(base + 'bwt.bin')
        side = rec['bwt_side_information']
        need(side['path'] == common[piece]['path'] and
             side['scope'] == 'common inverse-BWT side information outside entropy packets',
             'common BWT side information path/scope differs')
        artifacts.record(side['path'], side)
        need(rec['original_bytes'] == n and rec['original_sha256'] == original_sha and
             rec['bwt'] == base + 'bwt.bin' and rec['bwt_sha256'] == bwt['sha256'] and
             rec['restored_bwt'] == base + stem + '.restored-bwt.bin' and
             rec['restored_original'] == base + stem + '.restored-original.bin' and
             rec['byte_equal'] is True, 'restoration/input bindings differ')
        artifacts.record(rec['restored_bwt'], dict(bytes=n, sha256=rec['restored_bwt_sha256']))
        artifacts.record(rec['restored_original'], dict(bytes=n, sha256=rec['restored_original_sha256']))
        need(rec['restored_bwt_sha256'] == bwt['sha256'] and
             rec['restored_original_sha256'] == original_sha, 'saved restoration SHA differs from BWT/LOCK')
        header = packet_header(artifacts, packet, piece, stem, n)
        need(rec['outer_header_bytes'] == 32 and rec['payload_bytes'] == header['payload_bytes'] and
             rec['raw_fallback'] is header['raw_fallback'] and rec['inner_header'] == header['inner_header'],
             'complete packet/raw/inner-header accounting differs')
        row = dict(piece=piece, stem=stem, reference=reference,
                   configuration=rec['configuration'], packet=packet, packet_sha256=packet_rec['sha256'],
                   original_bytes=n, bwt_sha256=bwt['sha256'], packet_bytes=packet_rec['bytes'],
                   payload_bytes=header['payload_bytes'], raw_fallback=header['raw_fallback'],
                   original_crc32c=header['original_crc32c'], common_side_information=common[piece],
                   instruction_status='PENDING')
        by_packet[packet] = row
        by_piece[piece][stem] = row
    need(set(by_packet) == expected_packets, 'producer representations do not cover exact packet grid')
    for piece in PIECES:
        reference = by_piece[piece]['qlfc']
        for row in by_piece[piece].values():
            need(row['original_crc32c'] == reference['original_crc32c'], 'packet original CRC differs across codecs')
            ratio = Fraction(row['packet_bytes'], reference['packet_bytes'])
            row.update(own_over_reference_packet_bytes=exact(ratio),
                       within_plus_0_5_percent_piece_bytes=200 * row['packet_bytes'] <= 201 * reference['packet_bytes'])
    need(len(saved['instruction_rows']) == 63, 'instruction grid is incomplete')
    instruction_seen = set()
    for rec in saved['instruction_rows']:
        packet = rec['packet']
        need(packet in by_packet and packet not in instruction_seen, 'unexpected/duplicate instruction row')
        instruction_seen.add(packet)
        row = by_packet[packet]
        repeats = BUDGET // row['original_bytes']
        label = 'instructions-' + row['piece'].replace('_', '-') + '-' + row['stem']
        need(rec['piece'] == row['piece'] and rec['packet_sha256'] == row['packet_sha256'] and
             rec['configuration'] == row['configuration'] and rec['reference'] is row['reference'] and
             rec['repeats'] == repeats and rec['planned_decoded_bytes'] == BUDGET,
             'instruction row identity/budget differs')
        row.update(instruction_status=rec['status'], repeats=repeats,
                   planned_decoded_byte_budget=BUDGET, fixed_decoded_byte_budget=None)
        if not admitted:
            need(rec['status'] == 'SKIPPED' and rec['instructions'] is None and
                 rec['instructions_per_decode'] is None and rec['instructions_per_decoded_byte'] is None and
                 rec['decoded_bytes'] is None and rec['command_label'] is None and
                 rec['output_bytes_checked_each_decode'] is None and label not in commands and
                 rec['reason'] == 'positive counter control unavailable; instruction command not executed',
                 'unadmitted instruction cell was executed or falsely reports decoded bytes/counters')
            row.update(instructions=None, instructions_per_decode=None,
                       instructions_per_decoded_byte=None, instruction_unavailable_reason=rec['reason'])
            continue
        need(rec['status'] in ('AVAILABLE', 'UNAVAILABLE') and rec['command_label'] == label,
             'admitted instruction command/status differs')
        need(label in commands, 'missing saved instruction command')
        command = commands[label]
        need(command['argv'] == ['sudo', '-n', 'taskset', '-c', '0', PROBE,
             'instructions', '/work/crown2/' + packet, '/work/crown2/prepared/' + row['piece'] + '/bwt.bin',
             str(repeats), 'cloud'], 'instruction command scope differs')
        if rec['status'] == 'AVAILABLE':
            need(command['returncode'] == 0 and rec['decoded_bytes'] == BUDGET and
                 rec['output_bytes_checked_each_decode'] is True,
                 'available instruction row has failed command/incomplete checked budget')
            native = json.loads(artifacts.text['evidence/' + label + '.stdout'])
            instructions = natural(rec['instructions'], 'invalid instruction count', True)
            need(native == rec['native'] and native['event'] == 'entropy_cell' and native['roundtrip'] is True and
                 native['bytes'] == row['original_bytes'] and native['repeats'] == repeats and
                 native['representation_bytes'] == row['packet_bytes'] and native['untimed_warmups'] == 1 and
                 native['kind'] == (1 if row['reference'] else 0) and native['raw'] is row['raw_fallback'] and
                 'entropy_ns' not in native and natural(native['instructions'], 'invalid native instructions', True) == instructions,
                 'native instruction row differs from manifest/full packet')
            per_decode, per_byte = Fraction(instructions, repeats), Fraction(instructions, BUDGET)
            need(fraction(rec['instructions_per_decode']) == per_decode and
                 fraction(rec['instructions_per_decoded_byte']) == per_byte,
                 'saved instruction normalization differs')
            row.update(instructions=instructions, instructions_per_decode=exact(per_decode),
                       instructions_per_decoded_byte=exact(per_byte), fixed_decoded_byte_budget=BUDGET)
        elif rec['status'] == 'UNAVAILABLE':
            diagnostic = artifacts.text['evidence/' + label + '.stderr'].decode(errors='replace').strip()
            need(command['returncode'] != 0 and diagnostic in COUNTER_ERRORS and rec['reason'] == diagnostic and
                 rec['instructions'] is None and rec['instructions_per_decode'] is None and
                 rec['instructions_per_decoded_byte'] is None and rec['decoded_bytes'] is None and
                 rec['output_bytes_checked_each_decode'] is None and rec.get('native') is None and
                 not artifacts.text['evidence/' + label + '.stdout'].strip(),
                 'non-counter error reinterpreted as unavailable instruction counter')
            row.update(instructions=None, instructions_per_decode=None,
                       instructions_per_decoded_byte=None, instruction_unavailable_reason=diagnostic)
        else:
            raise Invalid('unknown instruction row status')
    need(instruction_seen == expected_packets, 'instruction row grid does not cover exact packets')
    available = sum(r['instruction_status'] == 'AVAILABLE' for r in by_packet.values())
    skipped = sum(r['instruction_status'] == 'SKIPPED' for r in by_packet.values())
    counter_status = 'AVAILABLE' if available == 63 else 'UNAVAILABLE' if available == 0 else 'PARTIAL'
    grid_status = 'COMPLETE' if admitted else 'SKIPPED'
    need(saved['available_instruction_cells'] == available and saved['instruction_counter'] == counter_status and
         saved['skipped_instruction_cells'] == skipped and saved['instruction_grid_status'] == grid_status and
         skipped == (0 if admitted else 63),
         'instruction availability aggregate differs')
    for piece in PIECES:
        ref = by_piece[piece]['qlfc']
        for row in by_piece[piece].values():
            row['own_over_reference_instructions'] = exact(Fraction(row['instructions'], ref['instructions'])) \
                if row['instruction_status'] == ref['instruction_status'] == 'AVAILABLE' else None
    reference_bytes = sum(by_piece[p]['qlfc']['packet_bytes'] for p in PIECES)
    need(reference_bytes == REFERENCE_PACKET_BYTES and saved['reference_packet_bytes'] == reference_bytes and
         saved['expected_reference_packet_bytes'] == REFERENCE_PACKET_BYTES,
         'seven-piece QLFC packet total drifted from registered H22 reference')
    comparisons, producer_comparisons = [], {}
    need(len(saved['byte_comparison']) == 8, 'producer byte comparison grid differs')
    for rec in saved['byte_comparison']:
        cfg = config_tuple(rec['configuration'])
        need(cfg not in producer_comparisons, 'duplicate producer byte comparison')
        producer_comparisons[cfg] = rec
    for chunk, contexts, prior in CONFIGS:
        stem = 'own-t%d-c%d-p%d' % (chunk, contexts, prior)
        own = [by_piece[p][stem] for p in PIECES]
        refs = [by_piece[p]['qlfc'] for p in PIECES]
        own_bytes = sum(r['packet_bytes'] for r in own)
        ratio = Fraction(own_bytes, reference_bytes)
        within = 200 * own_bytes <= 201 * reference_bytes
        producer = producer_comparisons[(chunk, contexts, prior)]
        need(producer['own_packet_bytes'] == own_bytes and producer['reference_packet_bytes'] == reference_bytes and
             fraction(producer['own_over_reference']) == ratio and
             producer['within_plus_0_5_percent_total_packet_bytes'] is within,
             'producer aggregate density arithmetic differs')
        aggregate = dict(configuration=dict(token_chunk=chunk, contexts=contexts, prior_tokens=prior),
            own_packet_bytes=own_bytes, reference_packet_bytes=reference_bytes,
            own_over_reference_packet_bytes=exact(ratio), within_plus_0_5_percent=within,
            piece_byte_passes=sum(r['within_plus_0_5_percent_piece_bytes'] for r in own),
            own_raw_pieces=sum(r['raw_fallback'] for r in own),
            reference_raw_pieces=sum(r['raw_fallback'] for r in refs),
            available_instruction_pairs=sum(r['instruction_status'] == q['instruction_status'] == 'AVAILABLE'
                                            for r, q in zip(own, refs)),
            instructions=None)
        if aggregate['available_instruction_pairs'] == 7:
            own_i, ref_i = sum(r['instructions'] for r in own), sum(r['instructions'] for r in refs)
            original_bytes = sum(r['original_bytes'] for r in own)
            own_original_i = sum((Fraction(r['instructions'], r['repeats']) for r in own), Fraction(0))
            ref_original_i = sum((Fraction(r['instructions'], r['repeats']) for r in refs), Fraction(0))
            aggregate['instructions'] = dict(
                own_fixed_batch_per_byte=exact(Fraction(own_i, 7 * BUDGET)),
                reference_fixed_batch_per_byte=exact(Fraction(ref_i, 7 * BUDGET)),
                own_over_reference_fixed_batch=exact(Fraction(own_i, ref_i)),
                own_original_volume_per_byte=exact(own_original_i / original_bytes),
                reference_original_volume_per_byte=exact(ref_original_i / original_bytes),
                own_over_reference_original_volume=exact(own_original_i / ref_original_i),
                original_volume_bytes=original_bytes)
        comparisons.append(aggregate)
    byte_gate = 'PASS' if any(c['within_plus_0_5_percent'] for c in comparisons) else 'MISS'
    need(saved['byte_gate'] == byte_gate, 'producer density gate differs from exact integer comparison')
    return dict(status='PASS', method_gate='PASS', byte_gate=byte_gate, source_sha=source,
                calibration_commit=calibration, lock_sha256=saved['lock_sha256'],
                source_archive_sha256=manifest['source_archive_sha256'], inputs=locked,
                source_binding_scope='Source/calibration commit and transport source-archive SHA are cross-bound '
                                     'to the saved producer manifest; source.tar itself is not in this artifact. '
                                     'The retained packet, binary, metadata, restoration and command bytes are rehashed.',
                method_selftest=selftest, instruction_counter=counter_status,
                counter_positive_control=saved['counter_positive_control'],
                instruction_grid_status=grid_status, skipped_instruction_cells=skipped,
                available_instruction_cells=available, binary_hashes=saved['binaries'],
                reference_packet_bytes=reference_bytes, expected_reference_packet_bytes=REFERENCE_PACKET_BYTES,
                rows=[by_piece[p][s] for p in PIECES for s in STEMS], comparisons=comparisons,
                common_bwt_side_information=common,
                common_bwt_side_information_total_bytes=sum(r['bytes'] for r in common.values()),
                eligible_configurations=[c['configuration'] for c in comparisons if c['within_plus_0_5_percent']],
                h22b_speed='NOT RUN', h23='NOT RUN', crown='NOT ESTABLISHED',
                density_rule='At least one configuration has 200*sum(own full entropy packet bytes) '
                             '<=201*sum(QLFC full entropy packet bytes). Per-piece flags are diagnostic.',
                instruction_scope='User instructions for fixed 64 MiB decode per cell. '
                                  'Instruction ratios are not ace-core speed measurements.',
                packet_scope='Each entropy packet includes its actual 32-byte common frame once. '
                             'No extra conceptual five-byte QLFC wrapper is added. '
                             'Common inverse-BWT metadata is retained separately; '
                             'no complete compressed-archive claim follows.',
                cloud_host_start=saved.get('cloud_host_start'), cloud_host_end=saved.get('cloud_host_end'),
                producer_utc_start=saved.get('utc_start'), producer_utc_end=saved.get('utc_end'))


def table(rows):
    fields = ['piece', 'codec', 'token_chunk', 'contexts', 'prior_tokens', 'original_bytes', 'packet_bytes',
              'payload_bytes', 'raw_fallback', 'common_bwt_metadata_bytes', 'packet_own_over_qlfc',
              'packet_ratio_numerator', 'packet_ratio_denominator', 'within_plus_0_5_percent_piece_bytes',
              'instruction_status', 'instructions_per_decoded_byte', 'instructions_per_byte_numerator',
              'instructions_per_byte_denominator', 'instructions_own_over_qlfc', 'repeats',
              'instructions_fixed_byte_budget', 'planned_instructions_byte_budget', 'packet_sha256', 'bwt_sha256']
    stream = io.StringIO(newline='')
    writer = csv.DictWriter(stream, fields)
    writer.writeheader()
    for row in rows:
        config = row['configuration']
        ratio = row['own_over_reference_packet_bytes']
        out = dict(piece=row['piece'], codec='QLFC_FAST' if row['reference'] else 'own',
            token_chunk='' if config is None else config['token_chunk'],
            contexts='' if config is None else config['contexts'],
            prior_tokens='' if config is None else config['prior_tokens'], original_bytes=row['original_bytes'],
            packet_bytes=row['packet_bytes'], payload_bytes=row['payload_bytes'],
            raw_fallback=row['raw_fallback'], common_bwt_metadata_bytes=row['common_side_information']['bytes'],
            packet_own_over_qlfc=display(fraction(ratio), 9), packet_ratio_numerator=ratio['numerator'],
            packet_ratio_denominator=ratio['denominator'],
            within_plus_0_5_percent_piece_bytes=row['within_plus_0_5_percent_piece_bytes'],
            instruction_status=row['instruction_status'], repeats=row['repeats'],
            instructions_fixed_byte_budget=row['fixed_decoded_byte_budget'],
            planned_instructions_byte_budget=row['planned_decoded_byte_budget'],
            packet_sha256=row['packet_sha256'], bwt_sha256=row['bwt_sha256'])
        if row['instruction_status'] == 'AVAILABLE':
            value = row['instructions_per_decoded_byte']
            out.update(instructions_per_decoded_byte=display(fraction(value), 9),
                       instructions_per_byte_numerator=value['numerator'],
                       instructions_per_byte_denominator=value['denominator'])
        if row['own_over_reference_instructions'] is not None:
            out['instructions_own_over_qlfc'] = display(fraction(row['own_over_reference_instructions']), 9)
        writer.writerow(out)
    return stream.getvalue()


def markdown(result):
    lines = [SIGNATURE, '', '# CROWN-2 H22b: saved C4 entropy-v2 byte/instruction gate', '',
             '| Scope | Status |', '|---|---|',
             '| Artifact audit | ' + result['status'] + ' |',
             '| Correctness/complete-packet accounting | ' + result['method_gate'] + ' |',
             '| Aggregate +0.5% byte gate | ' + result['byte_gate'] + ' |',
             '| Ace-core entropy speed | NOT RUN |', '| H2.3 | NOT RUN |',
             '| Whole-codec crown | NOT ESTABLISHED |', '',
             'These are entropy-only packets for identical locked DEV-2 BWT bytes. '
             'Every actual frame and payload byte is charged once; common inverse-BWT '
             'side information is retained separately. C4 instruction counts are diagnostic '
             'and do not establish ace-core speed or a complete-archive crown.', '']
    if result.get('reason'):
        lines += ['Evidence: `' + result['reason'].replace('`', "'") + '`.', '']
    if result.get('comparisons'):
        lines += ['Byte decisions use exact integers **200×own ≤ 201×QLFC** before rounding. '
                  'At least one complete seven-piece total must pass. Per-piece passes are diagnostic.', '',
                  '| Token chunk | Contexts | Prior tokens | Own packet B | QLFC packet B | Own/QLFC | '
                  'Byte gate | Pieces ≤+0.5% | Own RAW pieces | Instructions/B: own / QLFC |',
                  '|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|']
        for row in result['comparisons']:
            config = row['configuration']
            instruction = row['instructions']
            metric = 'unavailable'
            if instruction is not None:
                metric = display(fraction(instruction['own_fixed_batch_per_byte'])) + ' / ' + \
                         display(fraction(instruction['reference_fixed_batch_per_byte']))
            lines.append('| %d | %d | %d | %d | %d | %s | %s | %d/7 | %d/7 | %s |' % (
                config['token_chunk'], config['contexts'], config['prior_tokens'],
                row['own_packet_bytes'], row['reference_packet_bytes'],
                display(fraction(row['own_over_reference_packet_bytes']), 9),
                'PASS' if row['within_plus_0_5_percent'] else 'MISS', row['piece_byte_passes'],
                row['own_raw_pieces'], metric))
        lines += ['', 'QLFC seven-piece reference: **12,265,603 B**; any drift is a method error.', '',
                  'Instructions/B, when available for all seven pairs of a configuration, use '
                  'seven fixed 64 MiB cell budgets. Original-volume '
                  '41,943,040-byte weighted aggregates are also preserved as exact fractions in '
                  '`analysis.json`. Partial counter coverage is not silently averaged.', '',
                  'All 63 packet rows, per-piece ratios, raw modes and instruction fractions '
                  'are in `TABLE.csv`. Counter availability: ' + result['instruction_counter'] +
                  ' (' + str(result['available_instruction_cells']) + '/63). Instruction grid: ' +
                  result['instruction_grid_status'] + '; skipped cells: ' +
                  str(result['skipped_instruction_cells']) + '. Unavailable values remain null, '
                  'never zero. Skipped cells report no executed decoded-byte budget; the planned '
                  '64 MiB budget is a separate field.', '',
                  'Counter admission requires a native known-answer control and an actual positive '
                  'instruction count. Exit status zero alone is insufficient. This cloud gate '
                  'supplies no ace-core speed HIT/MISS.', '',
                  'Source `' + result['source_sha'] + '`; pre-run H22b calibration `' +
                  result['calibration_commit'] + '`; LOCK SHA256 `' + result['lock_sha256'] + '`.',
                  'Packet, restoration, binary, metadata and command-log SHA256 values are '
                  'audited in `analysis.json` and `SHA256SUMS.txt`. The source-archive SHA is a '
                  'saved transport binding; source.tar is outside this retained artifact.', '']
    return '\n'.join(lines) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--source-sha', help='optional expected full source commit to bind this attempt')
    parser.add_argument('--calibration-commit', help='optional expected full pre-run calibration commit')
    args = parser.parse_args()
    source, output = args.artifacts.absolute(), args.output.absolute()
    need(not output.exists() and source != output, 'output must be a fresh directory')
    need(not source.is_dir() or not output.resolve().is_relative_to(source.resolve()),
         'output directory must not be inside the saved artifact directory')
    for value in (args.source_sha, args.calibration_commit):
        need(value is None or re.fullmatch('[0-9a-f]{40}', value) is not None,
             'expected source/calibration must be a full lowercase Git commit')
    artifacts = None
    try:
        artifacts = Artifacts(source)
        result = analyze(artifacts, args.source_sha, args.calibration_commit)
    except (Invalid, KeyError, TypeError, ValueError, ArithmeticError, OSError, tarfile.TarError) as error:
        result = dict(status='ERROR', method_gate='PENDING', byte_gate='PENDING',
                      reason=repr(error), rows=[], comparisons=[])
    result['schema'] = 'crown2-h22b-saved-cloud-analysis-v1'
    result['analyzer_sha256'] = sha_bytes(Path(__file__).read_bytes())
    result['artifact_source'] = str(source)
    result['artifact_archive_sha256'] = artifacts.archive_sha256 if artifacts else None
    result['saved_file_inventory'] = artifacts.records if artifacts else {}
    result.setdefault('h22b_speed', 'NOT RUN')
    result.setdefault('h23', 'NOT RUN')
    result.setdefault('crown', 'NOT ESTABLISHED')
    output.mkdir(parents=True, exist_ok=False)
    (output / 'analysis.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n', encoding='utf-8')
    (output / 'TABLE.csv').write_text(table(result['rows']), encoding='utf-8', newline='')
    (output / 'RESULTS.md').write_text(markdown(result), encoding='utf-8')
    (output / 'SHA256SUMS.txt').write_text(''.join(rec['sha256'] + ' *' + name + '\n'
        for name, rec in sorted(result['saved_file_inventory'].items())), encoding='utf-8')
    print(json.dumps(dict(status=result['status'], method_gate=result['method_gate'],
                         byte_gate=result['byte_gate'], output=str(output)), sort_keys=True))
    return 1 if result['status'] == 'ERROR' else 0


if __name__ == '__main__':
    raise SystemExit(main())
