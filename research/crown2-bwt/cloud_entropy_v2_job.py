#!/usr/bin/env python3
"""H22b C4-only entropy-v2 bytes/correctness and instructions; no speed.

Eight preregistered configurations plus QLFC_FAST share the same BWT. Charge
each complete 32-byte outer packet plus payload, once. Common BWT metadata is
retained separately and is outside this entropy-only comparison. PMU admission
requires a native known-answer positive count; an exit code alone is not proof.
Source and the H22b registration must be durable before execution.
"""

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
CONFIGS = tuple((chunk, contexts, prior) for chunk in (16384, 65536)
                for contexts in (16, 32) for prior in (0, 64))
STEMS = ('qlfc',) + tuple('own-t%d-c%d-p%d' % cfg for cfg in CONFIGS)
BYTE_BUDGET = 64 * 1024 * 1024
REFERENCE_PACKET_BYTES = 12265603
COUNTER_ERRORS = {
    'entropy_v2_probe: cloud instructions counter unavailable',
    'entropy_v2_probe: start instructions counter',
    'entropy_v2_probe: stop instructions counter',
    'entropy_v2_probe: read instructions counter',
}


def need(condition, reason):
    if not condition:
        raise ValueError(reason)


def sha(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(4 * 1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def host_metadata():
    info = Path('/proc/cpuinfo').read_text()
    model = next(line.split(':', 1)[1].strip() for line in info.splitlines()
                 if line.startswith('model name'))
    return dict(hostname=platform.node(), kernel=platform.release(), cpu_model=model,
                logical_cpus=os.cpu_count(), affinity=sorted(os.sched_getaffinity(0)),
                cpuinfo_sha256=hashlib.sha256(info.encode()).hexdigest())


def inner_header(prefix):
    need(prefix[:8] == b'C2ENT002', 'wrong inner entropy-v2 magic')
    position, values = 8, []
    for unused in range(6):
        value = 0
        for byte_index in range(5):
            need(position < len(prefix), 'truncated inner entropy-v2 header')
            byte = prefix[position]
            position += 1
            need(byte_index != 4 or byte < 16, 'inner ULEB exceeds uint32')
            value |= (byte & 127) << (7 * byte_index)
            if byte < 128:
                need(byte_index == 0 or byte != 0, 'noncanonical inner ULEB')
                break
        else:
            raise ValueError('unterminated inner ULEB')
        values.append(value)
    return dict(zip(('mode', 'token_chunk', 'contexts', 'prior_tokens', 'n', 'lanes'), values))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-sha', required=True)
    args = parser.parse_args()
    need(re.fullmatch('[0-9a-f]{40}', args.source_sha), 'full source SHA required')
    root = Path('/work/crown2')
    source = root / 'source/research/crown2-bwt'
    logs, build, prepared, inputs = (root / p for p in ('evidence', 'build', 'prepared', 'inputs'))
    logs.mkdir(exist_ok=False)
    commands = []
    result = dict(schema='crown2-h22b-cloud-result-v1', stage='h22b',
                  source_sha=args.source_sha, utc_start=dt.datetime.now(dt.timezone.utc).isoformat(),
                  cloud_host_start=host_metadata(),
                  scope='C4 SPOT entropy-v2 bytes/correctness and user instructions per decode; no wall-clock speed',
                  packet_magic='C2E2P001', inner_magic='C2ENT002',
                  status='STARTED', method_gate='PENDING', byte_gate='PENDING',
                  instruction_counter='PENDING', instruction_grid_status='PENDING')

    def run(label, argv, required=True):
        need(re.fullmatch('[a-z0-9-]+', label), 'unsafe command label')
        process = subprocess.run(argv, capture_output=True)
        (logs / (label + '.stdout')).write_bytes(process.stdout)
        (logs / (label + '.stderr')).write_bytes(process.stderr)
        commands.append(dict(label=label, argv=argv, returncode=process.returncode,
                             stdout_sha256=hashlib.sha256(process.stdout).hexdigest(),
                             stderr_sha256=hashlib.sha256(process.stderr).hexdigest()))
        print(json.dumps(dict(event=label, returncode=process.returncode)), flush=True)
        if required and process.returncode:
            raise RuntimeError(label + ' failed; preserve evidence and stop')
        return process

    try:
        manifest = json.loads((root / 'input-manifest.json').read_bytes())
        need(manifest['source_sha'] == args.source_sha and
             sha(root / 'source.tar') == manifest['source_archive_sha256'], 'source archive mismatch')
        need(re.fullmatch('[0-9a-f]{40}', manifest.get('calibration_commit', '')),
             'missing H22b registration commit in transport manifest')
        locked = json.loads((source / 'LOCK.json').read_bytes())
        need(manifest['inputs'] == locked['selection_set']['inputs'],
             'transport inputs differ from the committed DEV-2 LOCK')
        need(set(manifest['inputs']) == set(PIECES), 'expected exactly seven DEV-2 inputs')
        need(manifest.get('stage') == 'h22b', 'transport manifest stage is not H22b')
        result['inputs'] = manifest
        result['calibration_commit'] = manifest['calibration_commit']
        result['lock_sha256'] = sha(source / 'LOCK.json')
        for piece, rec in manifest['inputs'].items():
            path = inputs / piece
            need(path.is_file() and not path.is_symlink() and
                 path.stat().st_size == rec['bytes'] and sha(path) == rec['sha256'], piece)
            need(rec['bytes'] in (4194304, 8388608) and BYTE_BUDGET % rec['bytes'] == 0,
                 'input size does not divide fixed 64 MiB decode budget')
        need(sum(rec['bytes'] for rec in manifest['inputs'].values()) == 41943040,
             'wrong DEV-2 byte total')
        run('uname', ['uname', '-a'])
        run('compiler', ['gcc', '--version'])
        run('glibc', ['ldd', '--version'])
        run('configure', ['cmake', '-S', str(source), '-B', str(build),
                          '-DCMAKE_C_COMPILER=gcc', '-DCMAKE_CXX_COMPILER=g++'])
        run('build', ['cmake', '--build', str(build), '--target', 'crown2_entropy_v2_probe', '-j', '4'])
        probe, lib = build / 'crown2_entropy_v2_probe', build / 'libcrown2_baseline.so'
        exports = run('baseline-exports', ['nm', '-D', '--defined-only', str(lib)]).stdout.decode()
        need('libsais' not in exports and 'bsc_' not in exports,
             'baseline dependency escaped DSO symbol isolation')
        need(all(name in exports for name in ('baseline_entropy_encode', 'baseline_entropy_decode')),
             'missing entropy baseline exports')
        dynamic = run('probe-dynamic', ['readelf', '-d', str(probe)]).stdout.decode()
        need('$ORIGIN' in dynamic, 'missing sibling baseline DSO lookup')
        run('linked-libraries', ['ldd', str(probe)])
        selftest = json.loads(run('selftest', [str(probe), 'selftest']).stdout)
        need(selftest['event'] == 'entropy_selftest_pass' and selftest['negative_controls'] is True
             and selftest['cases'] == 88 and selftest['reference_cases'] == 11
             and selftest['adaptive_ans_controls'] == 24,
             'v2 controls did not exercise the frozen ANS and negative-control grid')
        result['method_selftest'] = selftest
        run('prepare', [str(probe), 'prepare', str(inputs), str(prepared)])

        representations = []
        for piece in PIECES:
            case, original = prepared / piece, manifest['inputs'][piece]
            n = original['bytes']
            need((case / 'original.bin').stat().st_size == n and
                 sha(case / 'original.bin') == original['sha256'], 'prepared original changed')
            bwt = case / 'bwt.bin'
            need(bwt.stat().st_size == n, 'BWT length differs from original')
            bwt_sha = sha(bwt)
            side = case / 'bwt-metadata.json'
            side_fields = json.loads(side.read_bytes())
            need(side_fields['n'] == n and side_fields['requested_k'] == 1
                 and type(side_fields['primary']) is int and isinstance(side_fields['starts'], list),
                 'common BWT side information differs')
            side_info = dict(path=str(side.relative_to(root)), bytes=side.stat().st_size,
                             sha256=sha(side), scope='common inverse-BWT side information outside entropy packets')
            need({p.name for p in case.glob('*.packet')} == {s + '.packet' for s in STEMS},
                 'missing/extra entropy-v2 packet configuration')
            for stem in STEMS:
                packet = case / (stem + '.packet')
                restored_bwt = case / (stem + '.restored-bwt.bin')
                restored_original = case / (stem + '.restored-original.bin')
                with packet.open('rb') as stream:
                    header = stream.read(128)
                need(len(header) >= 32 and header[:8] == b'C2E2P001', 'wrong entropy-v2 packet wrapper')
                kind, decoded_n, raw, payload_size = struct.unpack('<IIII', header[8:24])
                need(kind == (1 if stem == 'qlfc' else 0) and decoded_n == n
                     and raw in (0, 1) and packet.stat().st_size == payload_size + 32,
                     'packet header/grid mismatch')
                config = None if stem == 'qlfc' else dict(zip(('token_chunk', 'contexts', 'prior_tokens'),
                    map(int, re.fullmatch(r'own-t(\d+)-c(\d+)-p(\d+)', stem).groups())))
                inner = None if kind else inner_header(header[32:])
                if inner is not None:
                    need(raw == 0 and inner['mode'] in (0, 1) and inner['n'] == n
                         and inner['lanes'] == min(n, 4)
                         and all(inner[key] == value for key, value in config.items()),
                         'inner entropy-v2 configuration differs from packet filename')
                need(restored_bwt.stat().st_size == n and sha(restored_bwt) == bwt_sha,
                     'entropy restored BWT differs')
                need(restored_original.stat().st_size == n
                     and sha(restored_original) == original['sha256'], 'inverse output differs from LOCK')
                representations.append(dict(piece=piece, configuration=config, reference=kind == 1,
                    packet=str(packet.relative_to(root)), bytes=packet.stat().st_size,
                    sha256=sha(packet), outer_header_bytes=32, payload_bytes=payload_size,
                    inner_header=inner, raw_fallback=bool(raw) if kind else inner['mode'] == 0,
                    original_bytes=n, original_sha256=original['sha256'],
                    bwt=str(bwt.relative_to(root)), bwt_sha256=bwt_sha,
                    bwt_side_information=side_info,
                    restored_bwt=str(restored_bwt.relative_to(root)), restored_bwt_sha256=sha(restored_bwt),
                    restored_original=str(restored_original.relative_to(root)),
                    restored_original_sha256=original['sha256'], byte_equal=True))
        need(len(representations) == 63, 'expected seven pieces times nine representations')
        reference_bytes = sum(rec['bytes'] for rec in representations if rec['reference'])
        result['reference_packet_bytes'] = reference_bytes
        result['expected_reference_packet_bytes'] = REFERENCE_PACKET_BYTES
        need(reference_bytes == REFERENCE_PACKET_BYTES, 'QLFC reference drift from H22: STOP')
        byte_comparison = []
        for chunk, contexts, prior in CONFIGS:
            config = dict(token_chunk=chunk, contexts=contexts, prior_tokens=prior)
            own_bytes = sum(rec['bytes'] for rec in representations if rec['configuration'] == config)
            byte_comparison.append(dict(configuration=config, own_packet_bytes=own_bytes,
                reference_packet_bytes=reference_bytes,
                own_over_reference=dict(numerator=str(own_bytes), denominator=str(reference_bytes)),
                within_plus_0_5_percent_total_packet_bytes=(1000 * own_bytes <= 1005 * reference_bytes)))
        density_pass = any(row['within_plus_0_5_percent_total_packet_bytes'] for row in byte_comparison)
        result.update(method_gate='PASS', byte_gate='PASS' if density_pass else 'MISS',
                      byte_gate_scope='any of eight complete entropy packet totals <=1.005 times QLFC; exact integer comparison',
                      representations=representations, byte_comparison=byte_comparison,
                      archive_scope='Entropy-only comparison, not complete archive bytes; common BWT side information retained separately')

        process = run('counter-positive-control',
                      ['sudo', '-n', 'taskset', '-c', '0', str(probe), 'counter_positive_control', 'cloud'],
                      required=False)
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
                need(native.get('known_answer') is not False, 'positive control known answer failed')
                if native.get('known_answer') is True:
                    need(type(native.get('iterations')) is int and native['iterations'] == 1048576
                         and type(native.get('checksum')) is int and native['checksum'] == 549755289600,
                         'positive control known-answer metadata differs')
                valid = (native.get('event') == 'counter_positive_control'
                         and native.get('known_answer') is True
                         and type(native.get('iterations')) is int and native['iterations'] == 1048576
                         and type(native.get('checksum')) is int and native['checksum'] == 549755289600
                         and type(native.get('instructions')) is int and native['instructions'] > 0)
                if valid:
                    positive.update(status='AVAILABLE', reason=None)
        result['counter_positive_control'] = positive

        instruction_rows = []
        for rec in representations:
            repeats = BYTE_BUDGET // rec['original_bytes']
            row = dict(piece=rec['piece'], packet=rec['packet'], packet_sha256=rec['sha256'],
                       configuration=rec['configuration'], reference=rec['reference'],
                       repeats=repeats, planned_decoded_bytes=BYTE_BUDGET)
            if positive['status'] != 'AVAILABLE':
                row.update(status='SKIPPED', instructions=None, instructions_per_decode=None,
                           instructions_per_decoded_byte=None, decoded_bytes=None, command_label=None,
                           output_bytes_checked_each_decode=None,
                           reason='positive counter control unavailable; instruction command not executed')
                instruction_rows.append(row)
                continue
            stem = Path(rec['packet']).stem
            label = 'instructions-' + rec['piece'].replace('_', '-') + '-' + stem
            process = run(label, ['sudo', '-n', 'taskset', '-c', '0', str(probe), 'instructions',
                                 str(root / rec['packet']), str(root / rec['bwt']), str(repeats), 'cloud'],
                          required=False)
            row.update(command_label=label, output_bytes_checked_each_decode=None)
            if process.returncode:
                diagnostic = process.stderr.decode(errors='replace').strip()
                need(diagnostic in COUNTER_ERRORS and not process.stdout.strip(),
                     'instruction command failed outside counter setup/read')
                row.update(status='UNAVAILABLE', instructions=None, instructions_per_decode=None,
                           instructions_per_decoded_byte=None, decoded_bytes=None, reason=diagnostic)
            else:
                counted = json.loads(process.stdout)
                need(counted['event'] == 'entropy_cell' and counted['roundtrip'] is True
                     and counted['bytes'] == rec['original_bytes'] and counted['repeats'] == repeats
                     and counted['representation_bytes'] == rec['bytes'] and counted['untimed_warmups'] == 1
                     and counted['kind'] == (1 if rec['reference'] else 0)
                     and counted['raw'] is rec['raw_fallback'] and 'entropy_ns' not in counted
                     and type(counted['instructions']) is int and counted['instructions'] > 0,
                     'invalid native per-decode instruction row')
                row.update(status='AVAILABLE', instructions=counted['instructions'], native=counted,
                           decoded_bytes=BYTE_BUDGET, output_bytes_checked_each_decode=True,
                           instructions_per_decode=dict(numerator=str(counted['instructions']), denominator=str(repeats)),
                           instructions_per_decoded_byte=dict(numerator=str(counted['instructions']), denominator=str(BYTE_BUDGET)))
            instruction_rows.append(row)
        available = sum(row['status'] == 'AVAILABLE' for row in instruction_rows)
        skipped = sum(row['status'] == 'SKIPPED' for row in instruction_rows)
        result.update(status='PASS', instruction_counter='AVAILABLE' if available == 63 else
                      'UNAVAILABLE' if available == 0 else 'PARTIAL',
                      instruction_grid_status='SKIPPED' if skipped == 63 else 'COMPLETE',
                      instruction_rows=instruction_rows, available_instruction_cells=available,
                      skipped_instruction_cells=skipped,
                      binaries={p.name: dict(bytes=p.stat().st_size, sha256=sha(p)) for p in (probe, lib)})
    except BaseException as error:
        if result['method_gate'] == 'PENDING':
            result['method_gate'] = 'FAIL'
        result.update(status='FAIL', error=repr(error))
        raise
    finally:
        result['cloud_host_end'] = host_metadata()
        result.update(utc_end=dt.datetime.now(dt.timezone.utc).isoformat(), commands=commands)
        (logs / 'cloud-result.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n')
        # Full private restoration evidence, not a public PR bundle.
        with tarfile.open(root / 'artifacts.tar.gz', 'w:gz') as archive:
            archive.add(logs, arcname='evidence')
            if prepared.exists():
                archive.add(prepared, arcname='prepared')
            for path in (build / 'crown2_entropy_v2_probe', build / 'libcrown2_baseline.so',
                         build / 'compile_commands.json'):
                if path.is_file():
                    archive.add(path, arcname='bin/' + path.name)
        print(json.dumps(dict(event='artifacts_saved', stage='h22b', status=result['status'],
                              archive_sha256=sha(root / 'artifacts.tar.gz'),
                              archive_bytes=(root / 'artifacts.tar.gz').stat().st_size)), flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
