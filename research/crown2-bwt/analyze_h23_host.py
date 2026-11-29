#!/usr/bin/env python3
"""Independent retained H23 host audit: file/Git reads, no codec or benchmark execution."""
import argparse
import csv
import datetime as dt
from decimal import Decimal, localcontext
from fractions import Fraction
import io
import json
from pathlib import Path, PurePosixPath
import re
import statistics
import subprocess

import analyze as old
import analyze_h23_cloud as cloud

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
PIECES = old.PIECES
BUDGET = 64 * 1024 * 1024
HOST_SOURCE = '63487dfade159733e0d142fd00ca168548d9fa69'
CLOUD_SOURCE = '41c9dea60f9fd8046467b6346411e17392a37a7e'
CALIBRATION = '2adc227bf3381ffc6f48a1bdfc6f341c5c5625eb'
PUBLIC_BASE = 'c06876eeeda95a969ddc68026583448c24541072'
LEGACY_SOURCE = '18ee35e35528b8dd476fee6ef654f83463528b12'
LEGACY_CAL = '5a3d21d6b9765dc8cf7f00090e135f71a6324b8d'
LEGACY_CONTROLLER_SHA = 'e77c9feade4e27bc6eaf634cd1b89c54a93dedf2379100d47fd33d8d11e9e312'
TB_SHA = '351ea9edf86f3cdaf222bcc54146260e8eea42efaee00ae81a589f0838f4204b'
LOCK = '/run/lock/ovh-bench.lock'
HOST_KEYS = ('hostname', 'cpu', 'kernel', 'governor', 'pinned_core', 'timed_threads',
             'logical_cpus', 'nproc', 'controller_core', 'controller_nice')
need, integer, exact = old.need, old.integer, old.exact


def instant(text):
    need(isinstance(text, str), 'UTC timestamp is not text')
    value = dt.datetime.fromisoformat(text.replace('Z', '+00:00'))
    need(value.tzinfo is not None and value.utcoffset() == dt.timedelta(0), 'timestamp is not UTC')
    return value


def stat_rows(text):
    need(isinstance(text, str) and bool(text), 'missing /proc/stat snapshot')
    result = {}
    for line in text.splitlines():
        fields = line.split()
        if fields and re.fullmatch('cpu[0-9]+', fields[0]):
            need(fields[0] not in result and len(fields) >= 9, 'duplicate/short CPU stat row')
            row = [int(value) for value in fields[1:9]]
            need(min(row) >= 0, 'negative absolute CPU jiffies')
            result[fields[0]] = row
    need('cpu0' in result and 'cpu15' in result, 'CPU stat lacks pinned/controller core')
    return result


def check_boundary(edge, baseline=None):
    need(edge['hostname'] == 'ace-core' and 'AMD EPYC 4344P' in edge['cpu'] and
         edge['pinned_core'] == 0 and edge['timed_threads'] == 1 and
         edge['controller_core'] == 15 and edge['controller_nice'] == 0,
         'host/core/thread/priority metadata differs')
    integer(edge['nproc'], 'invalid recorded nproc', True)
    integer(edge['logical_cpus'], 'invalid recorded logical CPU count', True)
    need(edge['logical_cpus'] > 15 and isinstance(edge['kernel'], str) and edge['kernel'] and
         isinstance(edge['governor'], str) and edge['governor'] and
         isinstance(edge['date_u'], str) and edge['date_u'] and
         isinstance(edge['meminfo'], str) and 'MemTotal:' in edge['meminfo'] and
         'SwapTotal:' in edge['meminfo'] and isinstance(edge['ps_top8'], str) and edge['ps_top8'],
         'host boundary lacks date/CPU/kernel/governor/RAM/process metadata')
    integer(edge['disk_available_bytes'], 'invalid recorded free disk bytes')
    instant(edge['utc'])
    load = Fraction(edge['load1'])
    need(load >= 0 and isinstance(edge['loadavg'], str) and
         len(edge['loadavg'].split()) >= 5 and Fraction(edge['loadavg'].split()[0]) == load,
         'loadavg and load1 differ')
    stat_rows(edge['proc_stat'])
    if baseline is not None:
        need(all(edge[key] == baseline[key] for key in HOST_KEYS), 'host identity changed across run')
    return load


def admission(value, baseline):
    load = check_boundary(value['boundary'], baseline)
    cpu = value['cpu']
    interval = integer(cpu['interval_ns'], 'invalid process sampling interval', True)
    hz = integer(cpu['hz'], 'invalid process tick rate', True)
    need(interval >= 1000000000 and isinstance(cpu['errors'], list) and
         isinstance(cpu['exceeded'], list) and isinstance(cpu['excluded'], list),
         'invalid foreign-process sampling metadata')
    excluded = cpu['excluded']
    # The frozen collector's own_tree() appends the terminating parent PID 0.
    # It is an ancestry sentinel, not a /proc process; real sampled/foreign PIDs
    # below must still be strictly positive and satisfy the original CPU rule.
    need(excluded == sorted(set(excluded)) and all(type(v) is int and v >= 0 for v in excluded),
         'invalid own-process exclusion list')
    for row in cpu['exceeded']:
        ticks = integer(row['ticks'], 'invalid foreign CPU ticks', True)
        need(type(row['pid']) is int and row['pid'] > 0 and row['pid'] not in excluded and
             isinstance(row['comm'], str) and 10 * ticks * 1000000000 > hz * interval and
             Fraction(row['percent_one_cpu']) > 10, 'foreign-CPU exclusion threshold differs')
    passed = not cpu['errors'] and not cpu['exceeded'] and load <= 1
    need(type(value['pass_admission']) is bool and value['pass_admission'] is passed,
         'quiet-admission predicate differs from saved metadata')
    return passed


def other_cpu(receipt):
    before, after = stat_rows(receipt['start']['proc_stat']), stat_rows(receipt['end']['proc_stat'])
    need(before.keys() == after.keys(), 'CPU set changed during attempt')
    value = receipt['other_core_utilization']
    need(value['pinned_core'] == 0 and set(value['other_cpus']) == set(before) - {'cpu0'},
         'other-core observation set differs')
    for cpu in before:
        if cpu == 'cpu0':
            continue
        delta = [b - a for a, b in zip(before[cpu], after[cpu])]
        total = sum(delta)
        row = value['other_cpus'][cpu]
        need(row['delta_jiffies'] == delta and row['observational_only'] is True,
             'other-core raw jiffy deltas differ')
        with localcontext() as context:
            context.prec = 28
            busy = str(Decimal(100) * (total - delta[3] - delta[4]) / total) \
                if total > 0 and min(delta) >= 0 else None
        need(row['busy_percent'] == busy, 'other-core presentation differs')


class Audit(old.Audit):
    def __init__(self, work):
        super().__init__(work)
        self.baseline = None
        self.ident = None
        self.records = {}
        self.cloud_result = None
        self.legacy_inventory = {}
        self.lock_events = {}

    def validate_source_proof(self, identity):
        need(identity['harness_source_sha'] == HOST_SOURCE and identity['cloud_source_sha'] == CLOUD_SOURCE and
             identity['calibration_commit'] == CALIBRATION and identity['public_base'] == PUBLIC_BASE and
             identity['legacy_known_answer_source'] == LEGACY_SOURCE and
             identity['legacy_known_answer_controller_sha256'] == LEGACY_CONTROLLER_SHA,
             'host identity is not the frozen registered H23 attempt')
        names = subprocess.check_output(['git', '-C', str(ROOT), 'ls-tree', '-r', '--name-only',
            HOST_SOURCE, '--', 'research/crown2-bwt'], text=True).splitlines()
        expected = set()
        for name in names:
            relative = PurePosixPath(name).relative_to('research/crown2-bwt')
            if len(relative.parts) == 1 and (relative.suffix in
                    ('.py', '.cpp', '.hpp', '.h', '.json', '.md', '.sh') or relative.name == 'CMakeLists.txt'):
                expected.add(relative.name)
        need(set(identity['source_sha256']) == expected, 'frozen host source inventory is incomplete')
        for name, digest in identity['source_sha256'].items():
            need(re.fullmatch('[0-9a-f]{64}', digest) is not None, 'invalid host source digest')
            need(self.source_blob(HOST_SOURCE, name, digest) is not None, 'frozen host source blob unavailable')
        for name in ('h23_probe.cpp', 'archive_h23.cpp', 'entropy_qf.cpp', 'entropy_v3.cpp',
                     'library_bwt.cpp', 'baseline_archive.cpp', 'CMakeLists.txt', 'cloud_h23_job.py'):
            need(self.source_blob(CLOUD_SOURCE, name) is not None, 'frozen cloud source blob unavailable')
        for earlier, later in ((PUBLIC_BASE, CALIBRATION), (CALIBRATION, CLOUD_SOURCE), (CLOUD_SOURCE, HOST_SOURCE)):
            need(subprocess.run(['git', '-C', str(ROOT), 'merge-base', '--is-ancestor', earlier, later]).returncode == 0,
                 'frozen prospective source ancestry differs')

    def cloud_data(self, identity):
        source = self.path('artifacts')
        inventory = cloud.Artifacts(source)
        result = cloud.analyze(inventory, expected_source=CLOUD_SOURCE, expected_calibration=CALIBRATION)
        saved = self.json('cloud-audit.json')
        need(all(saved.get(key) == value for key, value in result.items()) and
             saved['saved_file_inventory'] == inventory.records and
             saved['artifact_sha256'] == identity['artifacts_sha256'] and
             saved['analyzer_sha256'] == identity['source_sha256']['analyze_h23_cloud.py'],
             'host saved cloud audit differs from independent retained-byte audit')
        self.inputs = result['inputs']
        self.records = {(r['piece'], r['stem']): r for r in result['rows']}
        need(result['eligible_families'] == ['own-qf'] and result['byte_gate'] == 'PASS' and
             result['reference_packet_bytes'] == 12266900 and
             next(r for r in result['comparisons'] if r['stem'] == 'own-qf')['own_packet_bytes'] == 11955053 and
             next(r for r in result['comparisons'] if r['stem'] == 'own-v3')['own_packet_bytes'] == 12423248,
             'frozen complete-archive byte admission differs')
        validation = self.json('artifact-validation.json')
        admission_record = self.json('native-probe-admission.json')
        expected = dict(extracted=self.original + '/artifacts',
            probe=self.original + '/artifacts/bin/crown2_h23_probe',
            inputs=result['inputs'], binaries=result['binary_hashes'],
            artifact_sha256=identity['artifacts_sha256'], cloud_source_sha=CLOUD_SOURCE,
            calibration_commit=CALIBRATION, cloud_byte_gate='PASS', cloud_eligible_families=['own-qf'],
            reference_lock_sha256=result['reference_lock_sha256'], full_bsc_packet_bytes=12266900,
            validated_selected_representations=21, native_probe_execution_enabled=False)
        need(validation == dict(status='PASS', **expected), 'host artifact validation context differs')
        expected['native_probe_execution_enabled'] = True
        need(admission_record == dict(status='PASS', **expected), 'native execution admission context differs')
        gates = self.json('byte-gates.json')
        need(gates['status'] == 'PASS' and len(gates['families']) == 2, 'host byte gate summary differs')
        for index, stem in enumerate(('own-v3', 'own-qf')):
            row = gates['families'][index]
            own_bytes = sum(self.records[p, stem]['packet_bytes'] for p in PIECES)
            need(row['stem'] == stem and row['entropy_id'] == index and row['own_packet_bytes'] == own_bytes and
                 row['bsc_packet_bytes'] == 12266900 and row['passed'] is (200 * own_bytes <= 201 * 12266900),
                 'host exact aggregate byte gate differs')
            need(len(row['pieces']) == 7, 'host byte gate piece count differs')
            for piece, item in zip(PIECES, row['pieces']):
                actual = self.records[piece, stem]
                need(item == dict(piece=piece, original_bytes=actual['original_bytes'],
                    own_packet_bytes=actual['packet_bytes'], bsc_packet_bytes=self.records[piece, 'bsc']['packet_bytes'],
                    selected_filter=actual['filter'], transformed_bytes=actual['transformed_bytes']),
                    'host byte gate per-piece statistics differ')
        self.cloud_result = result
        return dict(status='PASS', source_sha=CLOUD_SOURCE, calibration_commit=CALIBRATION,
            artifact_sha256=identity['artifacts_sha256'], reference_lock_sha256=result['reference_lock_sha256'],
            reference_packet_bytes=result['reference_packet_bytes'], comparisons=result['comparisons'],
            eligible_families=result['eligible_families'], independent_cloud_file_inventory=inventory.records)

    def expected_pairs(self):
        result = {}
        for piece in PIECES:
            for number in (1, 2, 3):
                key = 'archive-aa-%s-p%d' % (piece.replace('_', '-'), number)
                result[key] = dict(kind='aa', piece=piece, stem='bsc', pass_number=number,
                                   lanes=['a', 'b'] if number % 2 else ['b', 'a'])
        grid = [(piece, 'own-qf') for piece in PIECES]
        for number in (1, 2, 3):
            ordered = grid if number == 1 else list(reversed(grid)) if number == 2 else grid[3:] + grid[:3]
            for index, (piece, stem) in enumerate(ordered):
                key = 'archive-main-p%d-%s-%s' % (number, piece.replace('_', '-'), stem)
                result[key] = dict(kind='main', piece=piece, stem=stem, pass_number=number,
                    lanes=['reference', 'candidate'] if (number + index) % 2 else ['candidate', 'reference'])
        return result

    def validate_cell(self, cell, spec):
        need(cell['id'] in spec['lanes'] and cell['kind'] == 'archive' and cell['piece'] == spec['piece'],
             'archive cell identity differs')
        role = 'bsc' if spec['kind'] == 'aa' or cell['id'] == 'reference' else spec['stem']
        packet = self.records[spec['piece'], role]
        n = self.inputs[spec['piece']]['bytes']
        repeats = BUDGET // n
        need(cell['codec'] == role and cell['lane'] == ('reference' if role == 'bsc' else 'candidate') and
             type(cell['bytes']) is int and cell['bytes'] == n and type(cell['repeats']) is int and
             cell['repeats'] == repeats and cell['decoded_bytes'] == BUDGET and
             cell['representation_bytes'] == packet['packet_bytes'] and
             cell['packet_sha256'] == packet['packet_sha256'] and
             cell['original_sha256'] == self.inputs[spec['piece']]['sha256'] and
             cell['probe_sha256'] == self.cloud_result['binary_hashes']['crown2_h23_probe']['sha256'],
             'archive cell codec/input/packet/budget hash differs')
        expected_probe = self.original + '/artifacts/bin/crown2_h23_probe'
        expected_packet = self.original + '/artifacts/' + packet['packet']
        expected_original = self.original + '/artifacts/prepared/' + spec['piece'] + '/original.bin'
        need(cell['probe'] == expected_probe and cell['packet'] == expected_packet and
             cell['original'] == expected_original and
             cell['command'] == ['taskset', '-c', '0', expected_probe, 'bench', expected_packet,
                                 expected_original, str(repeats), role, 'ace-core'],
             'archive cell native command/scope differs')

    def native(self, row, cell):
        need(set(row) == {'event', 'codec', 'original_bytes', 'archive_bytes', 'repeats',
                         'decoded_bytes', 'untimed_warmups', 'archive_ns', 'roundtrip'} and
             row['event'] == 'archive_bench_complete' and row['codec'] == cell['codec'] and
             row['roundtrip'] is True and type(row['original_bytes']) is int and
             row['original_bytes'] == cell['bytes'] and type(row['archive_bytes']) is int and
             row['archive_bytes'] == cell['representation_bytes'] and type(row['repeats']) is int and
             row['repeats'] == cell['repeats'] and type(row['decoded_bytes']) is int and
             row['decoded_bytes'] == BUDGET and type(row['untimed_warmups']) is int and
             row['untimed_warmups'] == 1 and type(row['archive_ns']) is int and row['archive_ns'] > 0,
             'native full-archive nine-field row differs')

    def receipt(self, relative, cell):
        value = self.json(relative)
        need(value['schema'] == 'crown2-h23-host-attempt-v1' and value['cell'] == cell and
             value['command'] == cell['command'] and
             value['status'] in ('CLEAN', 'LOADED', 'WAITING', 'ERROR') and
             type(value['command_started']) is bool, 'archive attempt identity/status differs')
        self.attempts.append(dict(path=relative, status=value['status'], command_started=value['command_started'],
                                  pair=PurePosixPath(relative).parts[1], cell=cell['id']))
        folder = str(PurePosixPath(relative).parent)
        begin, finish = instant(value['start_utc']), instant(value['end_utc'])
        need(begin <= finish, 'attempt UTC interval is reversed')
        streams = {}
        for name in ('stdout', 'stderr'):
            streams[name] = self.read(folder + '/' + name)
            need(self.inventory[folder + '/' + name]['sha256'] == value[name + '_sha256'],
                 'attempt native stream SHA differs')
        passed = admission(value['admission'], self.baseline) if 'admission' in value else False
        if value['command_started']:
            started = self.json(folder + '/started.json')
            need(type(value['worker_pid']) is int and value['worker_pid'] > 0 and
                 started['pid'] == value['worker_pid'] and started['command'] == cell['command'] and
                 begin <= instant(started['utc']) <= finish, 'native started receipt differs')
        else:
            need(not self.path(folder + '/started.json').exists(), 'unstarted attempt has a worker-start receipt')
        if value['status'] in ('CLEAN', 'LOADED'):
            need(value['command_started'] is True and value['returncode'] == 0 and passed,
                 'CLEAN/LOADED attempt did not execute after quiet admission')
            start_load = check_boundary(value['start'], self.baseline)
            end_load = check_boundary(value['end'], self.baseline)
            need(start_load <= 1 and begin <= instant(value['start']['utc']) <=
                 instant(started['utc']) <= instant(value['end']['utc']) <= finish,
                 'timed attempt boundary/admission interval differs')
            loaded = start_load > 2 or end_load > 2
            need(value['loaded'] is loaded and value['status'] == ('LOADED' if loaded else 'CLEAN'),
                 'LOADED decision does not use only load1>2')
            other_cpu(value)
            lines = streams['stdout'].splitlines()
            need(len(lines) == 1, 'archive worker emitted multiple/missing native rows')
            native = json.loads(lines[0])
            need(native == value['result'], 'archive receipt result differs from native stdout')
            self.native(native, cell)
        elif value['status'] == 'WAITING':
            need(value['command_started'] is False and not streams['stdout'] and not streams['stderr'],
                 'WAITING attempt executed or produced native output')
            if 'start' in value:
                need(passed and check_boundary(value['start'], self.baseline) > 1,
                     'WAITING after admission has no start-boundary load change')
            else:
                need(not passed, 'WAITING attempt has passing admission')
        else:
            need('error' in value, 'ERROR attempt lacks diagnostic')
        return value

    def event_audit(self):
        data = self.read('events.jsonl')
        self.events = [json.loads(line) for line in data.splitlines() if line.strip()]
        expected = self.expected_pairs()
        waits, acquired, finished = {}, {}, {}
        first_main, last_aa = None, None
        for index, row in enumerate(self.events):
            instant(row['utc'])
            event = row['event']
            pair = row.get('pair')
            if pair is not None:
                need(pair in expected, 'event refers to an unregistered pair')
                if expected[pair]['kind'] == 'aa':
                    last_aa = index
                elif first_main is None:
                    first_main = index
            if event == 'admission':
                admission(row['observation'], self.baseline)
            elif event == 'pair_lock_wait':
                command = row['command']
                need(len(command) == 7 and command[:2] == ['flock', LOCK] and command[3] == '-B' and
                     PurePosixPath(command[4]).name == 'run_host.py' and command[5] == '_locked-pair' and
                     self.saved_relative(command[6]) == 'pairs/' + pair + '/request.json',
                     'outer OVH flock command differs')
                waits.setdefault(pair, []).append(index)
            elif event == 'pair_lock_acquired':
                fields = row['proc_lock_record'].split()
                need(len(fields) >= 6 and fields[1:4] == ['FLOCK', 'ADVISORY', 'WRITE'] and
                     int(fields[4]) > 0 and int(fields[5].rsplit(':', 1)[-1]) > 0 and
                     pair in waits and waits[pair][-1] < index, 'actual /proc/locks FLOCK proof differs')
                acquired.setdefault(pair, []).append(index)
            elif event == 'cell_finished':
                relative = self.saved_relative(row['receipt'])
                need(relative.startswith('pairs/' + pair + '/' + row['cell'] + '/attempt-') and
                     relative.endswith('/receipt.json') and relative not in finished,
                     'duplicate/wrong cell-finished event')
                finished[relative] = row['status']
        need(first_main is not None and last_aa is not None and last_aa < first_main,
             'primary pair work began before all A/A pair work ended')
        need(set(acquired) == set(expected), 'some pair has no observed external OVH FLOCK')
        self.lock_events = acquired
        for row in self.attempts:
            need(finished.get(row['path']) == row['status'], 'attempt lacks matching cell-finished event')
        need(set(finished) == {row['path'] for row in self.attempts},
             'cell-finished events and physical attempt receipts differ')
        for key, pair in self.pairs.items():
            interruptions = sum(row.get('event') == 'pair_interrupted' and row.get('pair') == key
                                for row in self.events)
            need(pair['result']['interruptions'] == interruptions and
                 len(acquired[key]) == len(waits[key]) == interruptions + 1,
                 'pair interruption count differs from retained events')

    def known(self):
        receipt = self.json('reused-known-answer.json')
        need(receipt['status'] == 'PASS' and receipt['reused'] is True and
             receipt['no_silesia_read_or_retiming'] is True and receipt['source_commit'] == LEGACY_SOURCE and
             receipt['current_turbobench_sha256'] == TB_SHA and
             receipt['matched_host'] == {key: self.baseline[key] for key in HOST_KEYS},
             'reused known-answer proof identity differs')
        source_work = Path(receipt['source_work'])
        need(source_work.is_absolute() and source_work.resolve() == source_work and source_work.is_dir(),
             'retained known-answer source work is unavailable')
        legacy = old.Audit(source_work)
        legacy.original = str(source_work)
        status = legacy.json('status.json')
        known = legacy.json('known-answer.json')
        need(legacy.inventory['status.json']['sha256'] == receipt['status_sha256'] and
             legacy.inventory['known-answer.json']['sha256'] == receipt['known_answer_sha256'] and
             status['status'] == 'COMPLETE' and status['identity']['harness_source_sha'] == LEGACY_SOURCE and
             status['identity']['preregistration_commit'] == LEGACY_CAL and
             status['identity']['run_host_sha256'] == LEGACY_CONTROLLER_SHA and
             known['status'] == 'PASS' and len(known['trials']) == known['selected_trial'] and
             known['selected_trial'] in (1, 2) and len(receipt['trials']) == len(known['trials']),
             'retained H21 known-answer source/summary changed')
        need(self.source_blob(LEGACY_SOURCE, 'run_host.py', LEGACY_CONTROLLER_SHA) is not None,
             'legacy known-answer controller source unavailable')
        for number, (trial, verified) in enumerate(zip(known['trials'], receipt['trials']), 1):
            need(legacy.json('known-answer-trial-%d.json' % number) == trial and trial['trial'] == number and
                 trial['archive_bytes'] == 50266774 and len(trial['passes']) == 3 and len(verified['passes']) == 3,
                 'known-answer trial structure differs')
            speeds = []
            for p, (selected, proof) in enumerate(zip(trial['passes'], verified['passes']), 1):
                relative = legacy.saved_relative(selected['receipt'])
                need(relative.startswith('pairs/known-t%d-p%d/bsc/attempt-' % (number, p)) and
                     proof['receipt'] == selected['receipt'] and
                     proof['receipt_sha256'] == selected['receipt_sha256'],
                     'known-answer selected pass proof differs')
                attempt = legacy.json(relative)
                need(legacy.inventory[relative]['sha256'] == selected['receipt_sha256'] and
                     attempt['status'] == 'CLEAN' and attempt['command_started'] is True and
                     attempt['returncode'] == 0 and attempt['loaded'] is False and
                     attempt['result'] == selected['result'] and attempt['cell'] == selected['cell'],
                     'known-answer selected receipt is not the retained CLEAN result')
                need(admission(attempt['admission'], self.baseline), 'known-answer admission did not pass')
                command = attempt['command']
                need(command == selected['cell']['command'] and command[:3] == ['taskset', '-c', '0'] and
                     command[4:-1] == ['-ebsc,0e0', '-b1073741824B', '-B211947520B',
                                       '-i0,0', '-C3', '-D', '-V0', '-v0'] and
                     PurePosixPath(command[-1]).name == 'silesia.ref.tar',
                     'retained known-answer command differs')
                need(check_boundary(attempt['start'], self.baseline) <= 1 and
                     check_boundary(attempt['end'], self.baseline) <= 2, 'known-answer load corridor differs')
                folder = str(PurePosixPath(relative).parent)
                for suffix in ('stdout', 'stderr'):
                    legacy.read(folder + '/' + suffix)
                    need(legacy.inventory[folder + '/' + suffix]['sha256'] == attempt[suffix + '_sha256'],
                         'known-answer native stream changed')
                speed = legacy.known_result(folder, attempt)
                need(proof['native_tbb_sha256'] == attempt['native_tbb_sha256'],
                     'reused known-answer native TB SHA differs')
                speeds.append(speed)
                target = legacy.path(str(PurePosixPath(relative).parent.parent))
                attempts = sorted(target.glob('attempt-*/receipt.json'))
                need([x.parent.name for x in attempts] == ['attempt-%04d' % i for i in range(1, len(attempts) + 1)] and
                     legacy.path(relative) == attempts[-1], 'known-answer CLEAN was retaken or numbering differs')
                prior = [legacy.json(x.relative_to(source_work).as_posix()) for x in attempts]
                need(all(r['status'] in ('WAITING', 'LOADED') for r in prior[:-1]) and
                     sum(r['command_started'] for r in prior) <= 3, 'known-answer retained retry policy differs')
            median = statistics.median(speeds)
            accepted = Fraction(70) <= median <= Fraction(82)
            need(trial['accepted'] is accepted and accepted is (number == known['selected_trial']) and
                 verified['trial'] == number and verified['accepted'] is accepted and
                 verified['median_MBps'] == trial['median_MBps'], 'known-answer interval/repeat verdict differs')
        self.legacy_inventory = legacy.inventory
        return receipt

    def controls(self):
        saved = self.json('archive-aa-control.json')
        need(saved['status'] == 'PASS' and len(saved['pieces']) == 7, 'A/A summary is not PASS')
        rows = []
        for piece in PIECES:
            lanes = {name: [] for name in ('a', 'b')}
            for number in (1, 2, 3):
                pair = self.pairs['archive-aa-%s-p%d' % (piece.replace('_', '-'), number)]
                for name in lanes:
                    lanes[name].append(pair['accepted'][name]['record']['result']['archive_ns'])
            medians = {name: statistics.median(values) for name, values in lanes.items()}
            difference = Fraction(max(medians.values()), min(medians.values())) - 1
            need(difference < Fraction(1, 20), 'full reference A/A is not strictly below 5%')
            actual = dict(piece=piece, lane_ns=lanes, medians_ns=medians, passed=True,
                          relative_difference=exact(difference))
            item = saved['pieces'][PIECES.index(piece)]
            need(item['piece'] == piece and item['lane_ns'] == lanes and item['medians_ns'] == medians and
                 item['passed'] is True and self.json('archive-aa-' + piece + '.json') == item,
                 'saved A/A cells/medians differ')
            rows.append(actual)
        return dict(status='PASS', pieces=rows,
                    maximum_relative_difference=exact(max(old.fraction(r['relative_difference']) for r in rows)))

    def primary(self):
        rows = []
        product, minimum = Fraction(1), None
        own_sum = reference_sum = 0
        own_volume_ns = reference_volume_ns = Fraction(0)
        for piece in PIECES:
            passes = []
            for number in (1, 2, 3):
                key = 'archive-main-p%d-%s-own-qf' % (number, piece.replace('_', '-'))
                pair = self.pairs[key]
                passes.append(dict(pass_number=number, pair=key,
                    reference_ns=pair['accepted']['reference']['record']['result']['archive_ns'],
                    own_ns=pair['accepted']['candidate']['record']['result']['archive_ns']))
            reference_ns = statistics.median(v['reference_ns'] for v in passes)
            own_ns = statistics.median(v['own_ns'] for v in passes)
            ratio = Fraction(reference_ns, own_ns)
            product *= ratio
            minimum = ratio if minimum is None else min(minimum, ratio)
            n = self.inputs[piece]['bytes']
            repeats = BUDGET // n
            own_sum += own_ns; reference_sum += reference_ns
            own_volume_ns += Fraction(own_ns, repeats)
            reference_volume_ns += Fraction(reference_ns, repeats)
            own, reference = self.records[piece, 'own-qf'], self.records[piece, 'bsc']
            rows.append(dict(piece=piece, stem='own-qf', original_bytes=n, repeats=repeats,
                own_packet_bytes=own['packet_bytes'], reference_packet_bytes=reference['packet_bytes'],
                selected_filter=own['filter'], transformed_bytes=own['transformed_bytes'],
                reference_median_ns=reference_ns, own_median_ns=own_ns, ratio=exact(ratio),
                reference_MBps=exact(Fraction(BUDGET * 1000, reference_ns)),
                own_MBps=exact(Fraction(BUDGET * 1000, own_ns)), passes=passes))
        floor_pass = minimum >= Fraction(19, 20)
        hit = floor_pass and product > 1
        volume = sum(self.inputs[p]['bytes'] for p in PIECES)
        return dict(stem='own-qf', rows=rows, ratio_product=exact(product),
            geometric_mean_ratio=old.geometric_presentation(product), minimum_ratio=exact(minimum),
            minimum_095_pass=floor_pass, strictly_faster_geomean=product > 1,
            verdict='HIT' if hit else 'MISS',
            fixed_batches=dict(decoded_bytes=7 * BUDGET, own_ns=own_sum, reference_ns=reference_sum,
                own_MBps=exact(Fraction(7 * BUDGET * 1000, own_sum)),
                reference_MBps=exact(Fraction(7 * BUDGET * 1000, reference_sum))),
            original_volume=dict(decoded_bytes=volume, own_ns=exact(own_volume_ns), reference_ns=exact(reference_volume_ns),
                own_MBps=exact(Fraction(volume * 1000) / own_volume_ns),
                reference_MBps=exact(Fraction(volume * 1000) / reference_volume_ns)))

    def raw_inventory(self):
        for number, path in enumerate(self.work.rglob('*'), 1):
            need(number <= 10000 and not path.is_symlink(), 'excessive or symlink host evidence')
            if path.is_file():
                relative = path.relative_to(self.work).as_posix()
                if relative.split('/')[0] == 'artifacts':
                    continue
                need(path.stat().st_size <= 16 * 1024 * 1024, 'raw host evidence file exceeds bound')
                self.read(relative)

    def run(self):
        status = self.json('status.json')
        need(status['schema'] == 'crown2-h23-host-status-v1' and status['status'] == 'COMPLETE' and
             status['no_silesia_read_or_retiming'] is True and status['benchmark_lock'] == LOCK and
             status['aa_started'] is True and status['aa_performed'] is True and status['timing_started'] is True,
             'H23 host run is not COMPLETE with registered controls')
        self.original, self.ident = status['own_work'], status['identity']
        need(PurePosixPath(self.original).is_absolute(), 'saved original work root is not absolute')
        self.validate_source_proof(self.ident)
        self.baseline = self.json('host-start.json')
        end = self.json('host-end.json')
        check_boundary(self.baseline)
        check_boundary(end, self.baseline)
        need(instant(status['utc_start']) <= instant(self.baseline['utc']) <= instant(end['utc']) <=
             instant(status['utc_end']), 'overall host UTC boundaries differ')
        cloud_result = self.cloud_data(self.ident)
        known = self.known()
        super().read_pairs(dict(run_host_sha256=self.ident['source_sha256']['run_host.py']))
        need(set(self.pairs) == set(self.expected_pairs()) and
             all(value['result'] is not None for value in self.pairs.values()) and
             not self.missing and not self.interrupted_attempts, 'H23 pair/attempt evidence is incomplete')
        self.event_audit()
        aa = self.controls()
        primary = self.primary()
        saved = self.json('RESULTS.json')
        need(saved['status'] == 'COMPLETE' and saved['byte_gate'] == 'PASS' and
             saved['hypothesis_verdict'] == primary['verdict'] and
             saved['speed_gate'] == ('PASS' if primary['verdict'] == 'HIT' else 'SPEED_MISS') and
             saved['selected_family'] == ('own-qf' if primary['minimum_095_pass'] else None) and
             len(saved['families']) == 1, 'controller final full-reader verdict differs')
        family = saved['families'][0]
        need(family['stem'] == 'own-qf' and
             Fraction(int(family['score_product_numerator']), int(family['score_product_denominator'])) ==
             old.fraction(primary['ratio_product']) and
             Fraction(int(family['minimum_ratio_exact']['numerator']), int(family['minimum_ratio_exact']['denominator'])) ==
             old.fraction(primary['minimum_ratio']) and family['minimum_095_pass'] is primary['minimum_095_pass'] and
             family['hypothesis_hit'] is (primary['verdict'] == 'HIT'), 'controller exact score/minimum differs')
        progress = self.json('primary-progress.json')
        expected_primary = {key for key, spec in self.expected_pairs().items() if spec['kind'] == 'main'}
        need(progress['status'] == 'IN_PROGRESS' and len(progress['observations']) == 21 and
             {r['pair_id'] for r in progress['observations']} == expected_primary,
             'primary progress grid differs')
        for row in progress['observations']:
            pair = self.pairs[row['pair_id']]
            need(pair['spec']['kind'] == 'main' and row['piece'] == pair['spec']['piece'] and
                 row['stem'] == 'own-qf' and row['pass_number'] == pair['spec']['pass_number'] and
                 row['reference_ns'] == pair['accepted']['reference']['record']['result']['archive_ns'] and
                 row['own_ns'] == pair['accepted']['candidate']['record']['result']['archive_ns'] and
                 row['interruptions'] == pair['result']['interruptions'] and
                 self.saved_relative(row['result_path']) == 'pairs/' + row['pair_id'] + '/result.json' and
                 row['result_sha256'] == self.inventory['pairs/' + row['pair_id'] + '/result.json']['sha256'],
                 'progress observation differs from physical selected pair evidence')
        counts = self.counts()
        need(counts['statuses']['ERROR'] == 0 and counts['statuses']['CLEAN'] == 84 and
             status['primary_pairs'] == 21 and status['aa_pairs'] == 21 and
             status['timed_pairs'] == 42 and status['timed_commands'] == 84 and
             status['interrupted_pairs'] == sum(self.pairs[key]['result']['interruptions'] > 0
                                                for key in expected_primary) and
             status['hypothesis_verdict'] == primary['verdict'] and
             status['speed_gate'] == saved['speed_gate'] and status['selected_family'] == saved['selected_family'],
             'host selected-command or final status accounting differs')
        self.raw_inventory()
        product = old.fraction(primary['ratio_product'])
        forecasts = [
            dict(event='ace-core speed HIT conditional on byte admission', probability_percent=20,
                 evaluated=True, hit=primary['verdict'] == 'HIT'),
            dict(event='joint full-byte and ace-core speed HIT', probability_percent=12,
                 evaluated=True, hit=primary['verdict'] == 'HIT'),
            dict(event='largest byte-admitted geometric speed ratio in [0.70,1.15]', probability_percent=60,
                 evaluated=True, hit=Fraction(7, 10) ** 7 <= product <= Fraction(23, 20) ** 7),
        ]
        return dict(schema='crown2-h23-host-saved-analysis-v1', status='COMPLETE', identity=self.ident,
            host_run_status=status, cloud=cloud_result, known_answer=known, aa=aa, primary=primary,
            rows=primary['rows'], verdict=primary['verdict'], forecasts=forecasts, attempts=counts,
            source_inventory=self.sources, legacy_known_file_inventory=self.legacy_inventory,
            measured_host='ace-core AMD EPYC 4344P', input_residency='RAM', pinned_cpu=0, timed_threads=1,
            no_new_silesia_read_or_retiming=True, whole_silesia_crown='NOT ESTABLISHED',
            raw_inventory_scope='All current host evidence except physical artifacts/ corpus, packet and ELF files; cloud inventory separately SHA-bound.',
            missing_evidence=self.missing)


def csv_text(rows):
    fields = ('piece', 'stem', 'original_bytes', 'repeats', 'own_packet_bytes', 'reference_packet_bytes',
              'selected_filter', 'transformed_bytes', 'reference_median_ns', 'own_median_ns',
              'reference_MBps', 'own_MBps', 'ratio', 'reference_pass_ns', 'own_pass_ns')
    stream = io.StringIO(newline='')
    writer = csv.DictWriter(stream, fieldnames=fields, lineterminator='\n')
    writer.writeheader()
    for row in rows:
        value = {key: row.get(key) for key in fields}
        for key in ('reference_MBps', 'own_MBps', 'ratio'):
            value[key] = old.presentation(old.fraction(row[key]), 9)
        value['reference_pass_ns'] = ';'.join(str(p['reference_ns']) for p in row['passes'])
        value['own_pass_ns'] = ';'.join(str(p['own_ns']) for p in row['passes'])
        writer.writerow(value)
    return stream.getvalue()


def markdown(result):
    lines = [old.SIGNATURE, '', '# CROWN-2 H23: independent saved whole-reader host audit', '',
             'STATUS: ' + result['status'], '']
    if result['status'] != 'COMPLETE':
        return '\n'.join(lines + ['Audit error: ' + result.get('reason', 'unknown'), ''])
    primary = result['primary']
    lines += ['Measured scope: ace-core AMD EPYC 4344P, CPU0, one thread, RAM inputs;',
              'seven fixed DEV-2 pieces, three paired round-robin passes. Every actual complete',
              'decoder call includes integrity/parsing, entropy models, libsais workspace/inverse,',
              'inverse preprocessing and release. Byte equality is outside the native timer.', '',
              '| Piece | Own / bsc B | Own / bsc MB/s | Own/bsc throughput (t_bsc/t_own) | Filter |',
              '|---|---:|---:|---:|---|']
    for row in result['rows']:
        lines.append('| ' + row['piece'] + ' | ' + str(row['own_packet_bytes']) + ' / ' +
            str(row['reference_packet_bytes']) + ' | ' + old.presentation(old.fraction(row['own_MBps'])) +
            ' / ' + old.presentation(old.fraction(row['reference_MBps'])) + ' | ' +
            old.presentation(old.fraction(row['ratio']), 9) + ' | ' + str(row['selected_filter']) + ' |')
    lines += ['', 'QF geometric own/bsc throughput ratio (t_bsc/t_own): **' + primary['geometric_mean_ratio'] + '**; minimum piece: **' +
              old.presentation(old.fraction(primary['minimum_ratio']), 9) + '**; verdict **' + primary['verdict'] + '**.',
              'Selection uses the exact product and every-piece >=19/20 guard before rounding.', '',
              '| Aggregate | Own MB/s | bsc MB/s |', '|---|---:|---:|']
    for key, label in (('fixed_batches', 'Seven equal 64-MiB original-byte batches'),
                       ('original_volume', 'Original 41,943,040-byte piece volume')):
        row = primary[key]
        lines.append('| ' + label + ' | ' + old.presentation(old.fraction(row['own_MBps'])) + ' | ' +
                     old.presentation(old.fraction(row['reference_MBps'])) + ' |')
    lines += ['', 'A/A maximum relative difference: ' +
              old.presentation(100 * old.fraction(result['aa']['maximum_relative_difference'])) + '%; strict <5% PASS.',
              '| Preregistered event | Probability | Fact |', '|---|---:|---|']
    for row in result['forecasts']:
        lines.append('| ' + row['event'] + ' | ' + str(row['probability_percent']) + '% | ' +
                     ('HIT' if row['hit'] else 'MISS') + ' |')
    counts = result['attempts']
    lines += ['', 'Attempts retained: ' + json.dumps(counts['statuses'], sort_keys=True) +
              '; timed attempts ' + str(counts['timed_attempts']) + '. Only CLEAN receipts are selected.',
              'All native streams, boundaries, source identities and actual external OVH FLOCK records are checked.',
              'Other-core utilization is observational and never decides inclusion.',
              'The H21 known-answer proof is reused through its original SHA-bound logs; no Silesia rerun.',
              'This DEV-2 result establishes no whole-Silesia crown. Full raw logs/inventories stay private.',
              'Host source ' + HOST_SOURCE + '; cloud source ' + CLOUD_SOURCE + '; calibration ' + CALIBRATION + '.', '']
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    work, output = args.work.absolute(), args.output.absolute()
    need(work.is_dir() and work.resolve() == work and not output.exists() and
         not output.is_relative_to(work), 'canonical work and fresh external audit output required')
    audit = Audit(work)
    try:
        result = audit.run()
    except (old.InvalidEvidence, old.MissingEvidence, cloud.Invalid, KeyError, TypeError, ValueError,
            OSError, ArithmeticError, AttributeError, IndexError, subprocess.SubprocessError) as error:
        result = dict(schema='crown2-h23-host-saved-analysis-v1', status='ERROR', reason=repr(error),
                      rows=[], attempts=audit.counts(), missing_evidence=audit.missing)
    result.update(analyzer_sha256=old.digest_bytes(Path(__file__).read_bytes()),
                  saved_file_inventory=audit.inventory)
    output.mkdir(parents=True, exist_ok=False)
    (output / 'analysis.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n', encoding='utf-8')
    (output / 'RESULTS.md').write_text(markdown(result), encoding='utf-8')
    (output / 'TABLE.csv').write_text(csv_text(result['rows']), encoding='utf-8', newline='')
    (output / 'SHA256SUMS.txt').write_text(''.join(row['sha256'] + ' *' + name + '\n'
        for name, row in sorted(audit.inventory.items())), encoding='utf-8')
    print(json.dumps(dict(status=result['status'], verdict=result.get('verdict'), output=str(output))))
    return 0 if result['status'] == 'COMPLETE' else 1


if __name__ == '__main__':
    raise SystemExit(main())
