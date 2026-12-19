"""Claims head_perfguard_speed (+ control), ZCHKD-SPEED-1 (2.10): a decode slowdown declared to the performance guard
(label speed-change + PERFGUARD-SPEED-CHANGES) passes only up to its declared percent plus the run's A/A noise; an
undeclared level fails as before at max(3 %, 2 x A/A). Rounds as PR #130 level 13 measured them: -6.13 %, A/A 0.89 %.
Control: a declaration of -3 % for the same -6.13 % must fail."""
import sys
sys.path.insert(0, "scripts")
from perfguard import approved_speed, speed_result  # noqa: E402

def rounds(change, aa=0.0089, base=1189.1):
    return [(base * (1 + aa / 2), base * (1 + change), base * (1 - aa / 2)) for _ in range(5)]

def pr(body):
    return {"pull_request": {"labels": [{"name": "speed-change"}], "body": body}}

decl = approved_speed(pr("PERFGUARD-SPEED-CHANGES: 13 D -6.5% reason=zstd-content-checksum"), "")[13]
checks = {
    "undeclared -6.13 % fails": speed_result(rounds(-0.0613))["state"] == "FAIL",
    "declared -6.5 %, measured -6.13 % passes": speed_result(rounds(-0.0613), declared=decl)["state"] == "DECLARED",
    "declared -6.5 %, measured -7.6 % fails (beyond -6.5 % - A/A 0.89 %)": speed_result(rounds(-0.076), declared=decl)["state"] == "FAIL",
    "declared, measured -1 % stays WATCH": speed_result(rounds(-0.01), declared=decl)["state"] == "WATCH",
    "no label: declaration ignored": approved_speed({"pull_request": {"labels": [], "body": "PERFGUARD-SPEED-CHANGES: 13 D -6.5% reason=x"}}, "") == {},
}
ok = sum(checks.values())
print("head_perfguard_speed\t%s\t%d/%d: %s" % ("pass" if ok == len(checks) else "fail", ok, len(checks),
      "; ".join(("" if v else "NOT ") + k for k, v in checks.items())))
ctl = approved_speed(pr("PERFGUARD-SPEED-CHANGES: 13 D -3% reason=zstd-content-checksum"), "")[13]
st = speed_result(rounds(-0.0613), declared=ctl)["state"]
print("head_perfguard_speed_control\t%s\tdeclared -3 %%, measured -6.13 %%: %s" % ("pass" if st == "FAIL" else "fail", st))
