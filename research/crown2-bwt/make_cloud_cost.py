#!/usr/bin/env python3
"""Estimate one already-deleted own VM from saved data only, never an invoice.

No subprocess, SDK, network, codec or timer is invoked. The selected retained
artifact contributes its payload bytes once, not a whole-VM network TX meter.
"""

import argparse
import datetime as dt
from decimal import Decimal, localcontext
import hashlib
import ipaddress
import json
from pathlib import Path
import re


def need(condition, message):
    if not condition:
        raise ValueError(message)


def fingerprint(path):
    info = path.stat()
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns


def regular(path):
    need(path.is_file() and not path.is_symlink() and path.resolve() == path.absolute(),
         'input must be a regular nonsymlink file: ' + str(path))


def read_saved(path):
    regular(path)
    before = fingerprint(path)
    data = path.read_bytes()
    need(before == fingerprint(path), 'input changed while reading: ' + str(path))
    return data, before, dict(path=str(path), bytes=len(data), sha256=hashlib.sha256(data).hexdigest())


def hash_saved(path):
    regular(path)
    before = fingerprint(path)
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(4 * 1024 * 1024), b''):
            digest.update(block)
    need(before == fingerprint(path), 'artifact changed while hashing')
    return before, dict(path=str(path), bytes=before[2], sha256=digest.hexdigest())


def instant(value):
    need(isinstance(value, str), 'missing timestamp')
    parsed = dt.datetime.fromisoformat(value.replace('Z', '+00:00'))
    need(parsed.tzinfo is not None, 'timestamp has no explicit time zone')
    return parsed.astimezone(dt.timezone.utc)


def nonnegative_integer(value, label):
    need(type(value) is int or isinstance(value, str) and re.fullmatch('[0-9]+', value),
         'invalid integer: ' + label)
    value = int(value)
    need(0 <= value <= (1 << 63) - 1, 'out-of-range integer: ' + label)
    return value


def quoted_rate(rates, key):
    raw = rates['components'][key]['usd_per_quantity_hour']
    need(isinstance(raw, str), 'quoted rate must retain its original decimal string')
    value = Decimal(raw)
    need(value.is_finite() and value > 0, 'invalid quoted rate: ' + key)
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--lifecycle', type=Path, required=True)
    parser.add_argument('--artifact', type=Path, required=True)
    parser.add_argument('--source-sha', required=True)
    parser.add_argument('--rates', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    need(re.fullmatch('[0-9a-f]{40}', args.source_sha), 'full source SHA required')
    lifecycle, artifact, rate_path, output = (path.absolute() for path in
                                            (args.lifecycle, args.artifact, args.rates, args.output))
    need(not output.exists() and output.resolve() == output, 'output must be a new nonsymlink path')
    lifecycle_data, lifecycle_fp, lifecycle_rec = read_saved(lifecycle)
    rates_data, rates_fp, rates_rec = read_saved(rate_path)
    artifact_fp, artifact_rec = hash_saved(artifact)
    rows = [json.loads(line) for line in lifecycle_data.splitlines() if line.strip()]
    rates = json.loads(rates_data)
    need(rows and rates['status'] == 'ESTIMATE_NOT_INVOICE' and rates['currency'] == 'USD',
         'missing own lifecycle or supported verified USD rates')
    identities = {(r.get('project'), r.get('zone'), r.get('name'), r.get('token')) for r in rows}
    need(len(identities) == 1, 'lifecycle mixes multiple VM/resource identities')
    project, zone, name, token = identities.pop()
    need(project == 'aceapex-bench' and isinstance(zone, str) and
         isinstance(name, str) and re.fullmatch(r'crown2-bwt-[a-z0-9-]{1,52}', name) and
         isinstance(token, str) and re.fullmatch('[a-z0-9]{12,40}', token) and token[:8] in name,
         'lifecycle is not an explicitly named own CROWN-2 resource')
    need(zone.rsplit('-', 1)[0] == rates['zone'].rsplit('-', 1)[0] and
         rates['machine'] == 'c4-standard-4', 'rate region/machine differs from own VM')
    expected_labels = {'owner': 'hw', 'task': 'crown2-bwt', 'crown2-token': token,
                       'source-sha': args.source_sha}
    snapshots = [r for r in rows if r.get('instance_id') is not None]
    created = [r for r in rows if r.get('event') == 'created_validated']
    absent = [r for r in rows if r.get('event') == 'deleted_verified']
    need(created and absent and snapshots, 'missing validated creation or confirmed deletion')
    need(len({r['instance_id'] for r in snapshots}) == 1 and
         len({r.get('boot_disk_id') for r in snapshots}) == 1 and
         snapshots[0].get('boot_disk_id') is not None, 'multiple/missing VM or disk IDs')
    for row in rows:
        if 'labels' in row:
            need(all(row['labels'].get(k) == v for k, v in expected_labels.items()),
                 'foreign owner/token/source label in lifecycle')
        if 'source_sha' in row:
            need(row['source_sha'] == args.source_sha, 'lifecycle source differs')
    for row in snapshots:
        need(all(row.get('labels', {}).get(k) == v for k, v in expected_labels.items()) and
             row.get('boot_disk') == name and row.get('price', {}).get('machine') == 'c4-standard-4',
             'VM snapshot lacks own validated labels/machine/disk')
    need(all(row.get('vm_absent') is True and row.get('boot_disk_absent') is True for row in absent),
         'VM and boot disk must both be confirmed absent')
    after_creation = [row for row in absent if rows.index(row) > rows.index(created[0])]
    need(after_creation, 'missing post-creation absence receipt')
    # Repeated idempotent cleanup confirmations must not extend the cost window.
    last = after_creation[0]
    created_time = instant(created[0]['creation_utc'])
    need(all(instant(r['creation_utc']) == created_time for r in snapshots),
         'VM creation timestamp changed across lifecycle')
    need(last.get('creation_utc') and instant(last['creation_utc']) == created_time,
         'deletion receipt is not bound to the validated creation')
    end = instant(last['end_utc'])
    need(end > created_time and rows.index(created[0]) < rows.index(last), 'invalid lifecycle order/duration')
    need(not any(r.get('event') in ('created_validated', 'existing_owned_vm')
                 for r in rows[rows.index(last) + 1:]), 'VM recreated after confirmed deletion')
    retained = [r for r in rows[:rows.index(last)] if r.get('event') == 'artifacts_retained_before_delete'
                and r.get('sha256') == artifact_rec['sha256'] and r.get('bytes') == artifact_rec['bytes']]
    need(retained, 'artifact SHA/length is not bound to a pre-deletion retention receipt')
    disk_states = set()
    ip_counts = set()
    for row in snapshots:
        price = row['price']
        size = row.get('boot_disk_size_gib', price.get('disk_gib'))
        disk_states.add((nonnegative_integer(size, 'disk GiB'),
                        nonnegative_integer(row.get('boot_disk_provisioned_iops'), 'provisioned IOPS'),
                        nonnegative_integer(row.get('boot_disk_provisioned_throughput'), 'provisioned throughput')))
        ips = row.get('external_ipv4')
        need(isinstance(ips, list) and len(ips) <= 1 and len(set(ips)) == len(ips), 'unexpected IPv4 snapshot')
        for address in ips:
            ipaddress.IPv4Address(address)
        ip_counts.add(len(ips))
    need(len(disk_states) == 1 and len(ip_counts) == 1, 'disk performance or address count changed; need segmented accounting')
    disk_gib, iops, throughput = disk_states.pop()
    baseline_iops = nonnegative_integer(rates['disk']['baseline_iops_included'], 'included IOPS')
    baseline_throughput = nonnegative_integer(rates['disk']['baseline_throughput_mib_s_included'], 'included throughput')
    quantities = dict(compute=1, disk_gib=disk_gib, disk_extra_iops=max(0, iops-baseline_iops),
                      disk_extra_throughput=max(0, throughput-baseline_throughput), spot_ipv4=ip_counts.pop())
    with localcontext() as context:
        context.prec = 50
        delta = end - created_time
        seconds = Decimal(delta.days*86400 + delta.seconds) + Decimal(delta.microseconds)/Decimal(1000000)
        hours = seconds/Decimal(3600)
        components = {key: dict(quantity=amount, usd_per_quantity_hour=str(quoted_rate(rates, key)),
                      usd_estimate=str(quoted_rate(rates, key)*amount*hours)) for key, amount in quantities.items()}
        infrastructure = sum(Decimal(row['usd_estimate']) for row in components.values())
        artifact_gib = Decimal(artifact_rec['bytes'])/Decimal(1073741824)
        egress_rate = Decimal('0.12')
        egress = artifact_gib*egress_rate
        record = dict(schema='crown2-cloud-cost-estimate-v1', status='ESTIMATE_NOT_INVOICE',
            source_sha=args.source_sha, project=project, zone=zone, machine='c4-standard-4',
            instance=name, instance_id=snapshots[0]['instance_id'], boot_disk_id=snapshots[0]['boot_disk_id'],
            currency='USD', arithmetic='Decimal precision50; quoted rates retained as decimal strings',
            input_files=dict(lifecycle=lifecycle_rec, artifact=artifact_rec, rates=rates_rec),
            estimator_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
            lifecycle=dict(creation_utc=created_time.isoformat(), absence_verified_utc=end.isoformat(),
                allocation_window_seconds=str(seconds), allocation_window_hours=str(hours),
                vm_absent=True, boot_disk_absent=True),
            disk=dict(gib=disk_gib, gib_source='explicit snapshot size or controller-validated price.disk_gib',
                provisioned_iops=iops, baseline_iops_included=baseline_iops,
                extra_billable_iops=quantities['disk_extra_iops'], provisioned_throughput_mib_s=throughput,
                baseline_throughput_mib_s_included=baseline_throughput,
                extra_billable_throughput_mib_s=quantities['disk_extra_throughput']),
            components=components, infrastructure_usd_estimate=str(infrastructure),
            artifact_egress=dict(bytes=artifact_rec['bytes'], gib=str(artifact_gib), destination='ace-core, Europe',
                tier='Premium', usd_per_gib_assuming_no_remaining_free_tier=str(egress_rate),
                usd_payload_estimate=str(egress), full_network_tx_bytes_measured=False,
                matching_retention_records=len(retained)),
            infrastructure_plus_artifact_payload_usd_estimate=str(infrastructure+egress),
            price_sources=rates['price_sources'],
            limitations=['Public list-price estimate, not an invoice or contract-specific price.',
                'Common VM creation-to-confirmed-absence allocation window; exact individual SKU metering timestamps unavailable.',
                'Sub-minute billing minimums/Spot preemption waivers are not resolved by these saved operational timestamps.',
                'Counts selected retained artifact payload once, not SSH/TCP overhead, retries, control traffic or full network TX.',
                'No remaining free tier, credits, negotiated discounts or tax assumed.'])
    for path, expected in ((lifecycle, lifecycle_fp), (artifact, artifact_fp), (rate_path, rates_fp)):
        need(fingerprint(path) == expected, 'input changed during cost calculation: ' + str(path))
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open('x', encoding='utf-8') as stream:
        json.dump(record, stream, sort_keys=True, indent=2)
        stream.write('\n')
    print(json.dumps(dict(status=record['status'], output=str(output),
                         estimated_usd=record['infrastructure_plus_artifact_payload_usd_estimate'])))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
