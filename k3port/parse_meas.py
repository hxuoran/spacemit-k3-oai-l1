#!/usr/bin/env python3
"""Parse nr_ulsim / nr_dlsim -P output and judge a verify.sh table.

Reads result text. Does not run simulators and does not modify OAI sources.
"""
import argparse
import os
import sys
from decimal import Decimal, InvalidOperation

COLS = [
    "name",
    "cluster",
    "kind",
    "exit_code",
    "round1_errors",
    "round1_trials",
    "total_phy_proc_rx_us",
    "rx_pusch_us",
    "ulsch_channel_estimation_us",
    "rx_pusch_symbol_processing_us",
    "ulsch_total_decoding_us",
    "ulsch_segments_decoding_us",
    "n_codeblocks",
    "phy_proc_tx_us",
    "dlsch_encoding_us",
    "rx_dft_stats_us",
    "compare_us",
    "ofdm_demod_us",
    "ul_chain_us",
]

STAT_LABELS = {
    "total_phy_proc_rx_us": "Total PHY proc rx",
    "rx_pusch_us": "RX PUSCH time",
    "ulsch_channel_estimation_us": "ULSCH channel estimation time",
    "rx_pusch_symbol_processing_us": "RX PUSCH Symbol Processing time",
    "ulsch_total_decoding_us": "ULSCH total decoding time",
    "ulsch_segments_decoding_us": "ULSCH segments decoding time",
    "phy_proc_tx_us": "PHY proc tx",
    "dlsch_encoding_us": "DLSCH encoding time",
    "rx_dft_stats_us": "RX_DFT_STATS",
    "ofdm_demod_us": "gNB OFDM demod + RX rotation",
}


def last_stats(text):
    """Return label -> (value_string, trials_or_None), last occurrence wins."""
    import re

    found = {}
    # printStatIndent uses (%3d trials), so small counts are padded: "(  0 trials)".
    pat = re.compile(
        r"^(?:\|__\s+)*(.+?)\s{2,}([0-9]+(?:\.[0-9]+)?)\s+us(?:\s+\(\s*([0-9]+)\s+trials\))?"
    )
    for raw in text.splitlines():
        s = raw.strip().replace("\t", " ")
        m = pat.match(s)
        if not m:
            continue
        label = m.group(1).strip()
        trials = int(m.group(3)) if m.group(3) else None
        found[label] = (m.group(2), trials)
    return found


def round1(text):
    """First HARQ round of each SNR line. Missing -> ('', '')."""
    import re

    pairs = re.findall(r"n_errors \((\d+)/(\d+)", text)
    if not pairs:
        return "", ""
    bad = [p for p in pairs if int(p[0]) != 0]
    if bad:
        worst = max(bad, key=lambda p: int(p[0]))
        return worst[0], worst[1]
    return pairs[-1][0], pairs[-1][1]


def codeblocks(text, stats):
    import re

    seg = stats.get("ULSCH segments decoding time")
    tot = stats.get("ULSCH total decoding time")
    if seg and tot and seg[1] and tot[1]:
        if seg[1] % tot[1] == 0:
            return str(seg[1] // tot[1])
        return format(Decimal(seg[1]) / Decimal(tot[1]), "f")
    m = re.search(r",\s*C\s+(\d+)\s*,", text)
    if m:
        return m.group(1)
    return ""


def parse_raw(text, name, cluster, kind, exit_code):
    stats = last_stats(text)
    err, trials = round1(text)
    row = {c: "" for c in COLS}
    row["name"] = name
    row["cluster"] = cluster
    row["kind"] = kind
    row["exit_code"] = str(exit_code)
    row["round1_errors"] = err
    row["round1_trials"] = trials
    for col, label in STAT_LABELS.items():
        if label in stats:
            row[col] = stats[label][0]
    row["n_codeblocks"] = codeblocks(text, stats)
    if kind == "dl":
        row["compare_us"] = row["phy_proc_tx_us"]
    else:
        row["compare_us"] = row["total_phy_proc_rx_us"]
    # Reported only. compare_us stays Total PHY proc rx (ul) or PHY proc tx (dl).
    if kind == "ul" and row["total_phy_proc_rx_us"] != "" and row["ofdm_demod_us"] != "":
        row["ul_chain_us"] = sum_us(row["total_phy_proc_rx_us"], row["ofdm_demod_us"])
    return row


def format_row(row):
    return "\t".join(row.get(c, "") for c in COLS)


def read_tsv(path):
    rows = []
    header = None
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            line = line.rstrip("\r\n")
            if not line or line.startswith("#"):
                continue
            parts = line.split("\t")
            if header is None:
                header = parts
                continue
            rec = {header[i]: (parts[i] if i < len(parts) else "") for i in range(len(header))}
            rows.append(rec)
    return rows


def dec(value):
    try:
        return Decimal(value)
    except (InvalidOperation, TypeError):
        return None


def sum_us(left, right):
    """Add two printed microsecond fields. Empty or non-numeric returns ''."""
    a = dec(left)
    b = dec(right)
    if a is None or b is None:
        return ""
    return format(a + b, "f")


def judge(table_path, baseline_path, job_name, set_baseline):
    rows = read_tsv(table_path)
    base_rows = []
    if baseline_path and os.path.isfile(baseline_path):
        base_rows = read_tsv(baseline_path)
    base = {r.get("name", ""): r for r in base_rows}
    fails = []
    lines = ["名称\t基线\t本次\t比值"]
    have_base = bool(base_rows)
    if not set_baseline and not have_base:
        fails.append("no baseline.tsv")
    for row in rows:
        name = row.get("name", "")
        cluster = row.get("cluster", "")
        exit_code = row.get("exit_code", "")
        err = row.get("round1_errors", "")
        trials = row.get("round1_trials", "")
        cur = row.get("compare_us", "")
        functional_bad = False
        if exit_code != "0":
            fails.append("%s exit=%s" % (name, exit_code if exit_code != "" else "missing"))
            functional_bad = True
        elif err == "" or trials == "":
            fails.append("%s no n_errors line" % name)
            functional_bad = True
        elif int(err) != 0:
            fails.append("%s round1_errors=%s/%s" % (name, err, trials))
            functional_bad = True
        elif int(trials) <= 0:
            fails.append("%s round1_trials=%s" % (name, trials))
            functional_bad = True
        bval = ""
        ratio = "-"
        if have_base:
            brow = base.get(name)
            if brow is None:
                fails.append("%s missing from baseline" % name)
            else:
                bval = brow.get("compare_us", "")
                bnum = dec(bval)
                cnum = dec(cur)
                if not functional_bad:
                    if cnum is None:
                        fails.append("%s missing compare metric" % name)
                    elif bnum is None or bnum == 0:
                        fails.append("%s bad baseline compare" % name)
                    else:
                        rel = (cnum - bnum) / bnum
                        limit = Decimal("0.15") if cluster == "a100" else Decimal("0.05")
                        ratio = format(cnum / bnum, ".6f")
                        if rel > limit:
                            fails.append(
                                "%s compare %s / baseline %s = %s (limit %s, %s)"
                                % (name, cur, bval, ratio, format(Decimal(1) + limit, "f"), cluster)
                            )
        else:
            if not functional_bad and dec(cur) is None:
                fails.append("%s missing compare metric" % name)
        lines.append("%s\t%s\t%s\t%s" % (name, bval if bval != "" else "-", cur if cur != "" else "-", ratio))
    if fails:
        # one physical line; reasons themselves have no newlines
        verdict = "VERIFY %s FAIL: %s" % (job_name, "; ".join(fails))
        code = 1
    else:
        verdict = "VERIFY %s PASS" % job_name
        code = 0
    lines.append(verdict)
    sys.stdout.write("\n".join(lines) + "\n")
    return code


def repeat(rundirs_path):
    order = []
    series = {}
    clusters = {}
    wanted = ["t0a_run1", "t0a_run2", "t0a_run3"]
    found = {}
    with open(rundirs_path, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            parts = line.split()
            if len(parts) < 2:
                continue
            tag, rundir = parts[0], parts[1]
            if tag in wanted:
                found[tag] = rundir
    for tag in wanted:
        rundir = found.get(tag)
        if not rundir:
            continue
        table = os.path.join(rundir, "table.tsv")
        if not os.path.isfile(table):
            continue
        for row in read_tsv(table):
            name = row.get("name", "")
            if name not in series:
                order.append(name)
                series[name] = {}
                clusters[name] = row.get("cluster", "")
            series[name][tag] = row.get("compare_us", "")
    out = [
        "name\tcluster\trun1_us\trun2_us\trun3_us\tmin_us\tmax_us\trel_dev_pct",
    ]
    x100_max = None
    x100_max_name = ""
    for name in order:
        vals = []
        cells = []
        ok = True
        for tag in wanted:
            raw = series[name].get(tag, "")
            cells.append(raw)
            num = dec(raw)
            if num is None:
                ok = False
            else:
                vals.append(num)
        if ok and vals and min(vals) > 0:
            lo = min(vals)
            hi = max(vals)
            rel = (hi - lo) / lo * Decimal(100)
            rel_s = format(rel, ".4f")
            if clusters.get(name) == "x100":
                if x100_max is None or rel > x100_max:
                    x100_max = rel
                    x100_max_name = name
            out.append(
                "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s"
                % (
                    name,
                    clusters.get(name, ""),
                    cells[0],
                    cells[1],
                    cells[2],
                    format(lo, "f"),
                    format(hi, "f"),
                    rel_s,
                )
            )
        else:
            out.append(
                "%s\t%s\t%s\t%s\t%s\t\t\tNA"
                % (name, clusters.get(name, ""), cells[0] if len(cells) > 0 else "", cells[1] if len(cells) > 1 else "", cells[2] if len(cells) > 2 else "")
            )
    if x100_max is None:
        out.append("# x100_max_rel_pct=NA")
    else:
        out.append("# x100_max_rel_pct=%s name=%s" % (format(x100_max, ".4f"), x100_max_name))
    out.append("# rel_dev_pct=(max-min)/min*100 of compare_us; x100 gate in the task card is 3; a100 is reported only")
    sys.stdout.write("\n".join(out) + "\n")
    return 0


def write_tsv(path, comment, rows):
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        if comment:
            fh.write(comment + "\n")
        fh.write("\t".join(COLS) + "\n")
        for row in rows:
            fh.write(format_row(row) + "\n")


def row_of(name, cluster, kind, exit_code, errors, trials, compare, phy_tx=""):
    row = {c: "" for c in COLS}
    row.update(
        {
            "name": name,
            "cluster": cluster,
            "kind": kind,
            "exit_code": str(exit_code),
            "round1_errors": errors,
            "round1_trials": trials,
            "compare_us": compare,
            "phy_proc_tx_us": phy_tx,
            "total_phy_proc_rx_us": "" if kind == "dl" else compare,
        }
    )
    return row


def self_test():
    root = "/opt/oai/k3_port/results/judge_selftest"
    os.makedirs(root, exist_ok=True)
    base = os.path.join(root, "baseline.tsv")
    cur = os.path.join(root, "current.tsv")

    def run_case(tag, rows, baseline_rows, set_baseline, expect_pass, verdict_has, verdict_lacks):
        write_tsv(cur, "# machine=k3 kernel=selftest date=selftest cmd: selftest %s" % tag, rows)
        if baseline_rows is None:
            if os.path.exists(base):
                os.remove(base)
        else:
            write_tsv(base, "# machine=k3 kernel=selftest date=selftest cmd: selftest baseline", baseline_rows)
        from io import StringIO

        buf = StringIO()
        old = sys.stdout
        sys.stdout = buf
        try:
            code = judge(cur, base, "selftest", set_baseline)
        finally:
            sys.stdout = old
        text = buf.getvalue()
        last = text.strip().splitlines()[-1]
        ok = (code == 0) if expect_pass else (code == 1)
        if not ok or not last.startswith("VERIFY selftest "):
            raise SystemExit("selftest %s: code/last=%s %s\n%s" % (tag, code, last, text))
        if expect_pass and last != "VERIFY selftest PASS":
            raise SystemExit("selftest %s: %s" % (tag, last))
        if not expect_pass and last == "VERIFY selftest PASS":
            raise SystemExit("selftest %s unexpectedly passed" % tag)
        for piece in verdict_has:
            if piece not in last:
                raise SystemExit("selftest %s: missing %r in %s" % (tag, piece, last))
        for piece in verdict_lacks:
            if piece in last:
                raise SystemExit("selftest %s: unexpectedly saw %r in %s" % (tag, piece, last))

    good = [row_of("p", "x100", "ul", 0, "0", "100", "1000.00")]
    run_case("establish", good, None, True, True, [], [])
    run_case("no-base", good, None, False, False, ["no baseline.tsv"], [])
    base_rows = [row_of("p", "x100", "ul", 0, "0", "100", "1000.00")]
    run_case("exact5", [row_of("p", "x100", "ul", 0, "0", "100", "1050.00")], base_rows, False, True, [], [])
    run_case("over5", [row_of("p", "x100", "ul", 0, "0", "100", "1050.01")], base_rows, False, False, ["1050.01"], [])
    run_case("exact15", [row_of("p", "a100", "ul", 0, "0", "100", "1150.00")], [row_of("p", "a100", "ul", 0, "0", "100", "1000.00")], False, True, [], [])
    run_case("over15", [row_of("p", "a100", "ul", 0, "0", "100", "1150.01")], [row_of("p", "a100", "ul", 0, "0", "100", "1000.00")], False, False, ["1150.01"], [])
    run_case("faster", [row_of("p", "x100", "ul", 0, "0", "100", "900.00")], base_rows, False, True, [], [])
    run_case("exit", [row_of("p", "x100", "ul", 134, "", "", "4242.42")], base_rows, False, False, ["exit=134"], ["4242.42"])
    run_case("bler", [row_of("p", "x100", "ul", 0, "2", "100", "4242.42")], base_rows, False, False, ["round1_errors=2/100"], ["4242.42"])

    samples = [
        (
            "/opt/oai/k3_results_20261114/ulsim_106prb_rvv.txt",
            "ul106_rvv",
            "x100",
            "ul",
            {
                "compare_us": "3009.60",
                "round1_errors": "0",
                "round1_trials": "100",
                "rx_pusch_us": "1171.46",
                "ulsch_channel_estimation_us": "368.62",
                "rx_pusch_symbol_processing_us": "774.55",
                "ulsch_total_decoding_us": "1837.03",
                "ulsch_segments_decoding_us": "281.60",
                "n_codeblocks": "5",
                "phy_proc_tx_us": "",
                "rx_dft_stats_us": "",
                "ofdm_demod_us": "",
                "ul_chain_us": "",
            },
        ),
        (
            "/opt/oai/k3_results_20261114/dlsim_106prb_simde.txt",
            "dl106",
            "x100",
            "dl",
            {
                "compare_us": "572.87",
                "phy_proc_tx_us": "572.87",
                "dlsch_encoding_us": "369.80",
                "rx_dft_stats_us": "205.58",
                "n_codeblocks": "5",
                "round1_errors": "0",
                "round1_trials": "100",
                "total_phy_proc_rx_us": "",
                "ofdm_demod_us": "",
                "ul_chain_us": "",
            },
        ),
        (
            "/opt/oai/k3_results_20261114/ulsim_106prb_rvv_a100.txt",
            "ul106_rvv_a100",
            "a100",
            "ul",
            {
                "compare_us": "15269.81",
                "round1_errors": "0",
                "n_codeblocks": "5",
                "ofdm_demod_us": "",
                "ul_chain_us": "",
            },
        ),
    ]
    for path, name, cluster, kind, expect in samples:
        if not os.path.isfile(path):
            raise SystemExit("missing sample %s" % path)
        text = open(path, "r", encoding="utf-8", errors="replace").read()
        got = parse_raw(text, name, cluster, kind, 0)
        for key, val in expect.items():
            if got.get(key) != val:
                raise SystemExit("parse %s %s: got %r want %r\n%s" % (name, key, got.get(key), val, format_row(got)))
    # leave the directory; it is not a sim result. Remove the tsv so it cannot be mistaken for baseline.
    for fn in (base, cur):
        if os.path.exists(fn):
            os.remove(fn)
    sys.stdout.write("SELFTEST PASS\n")
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--header", action="store_true")
    ap.add_argument("--row", action="store_true")
    ap.add_argument("--judge", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--repeat", metavar="RUNDIRS")
    ap.add_argument("--name", default="")
    ap.add_argument("--cluster", default="")
    ap.add_argument("--kind", default="")
    ap.add_argument("--exit", dest="exit_code", default="0")
    ap.add_argument("--raw", default="")
    ap.add_argument("--table", default="")
    ap.add_argument("--baseline", default="")
    ap.add_argument("--job-name", default="")
    ap.add_argument("--set-baseline", action="store_true")
    args = ap.parse_args()
    if args.header:
        sys.stdout.write("\t".join(COLS) + "\n")
        return 0
    if args.row:
        text = open(args.raw, "r", encoding="utf-8", errors="replace").read()
        row = parse_raw(text, args.name, args.cluster, args.kind, args.exit_code)
        sys.stdout.write(format_row(row) + "\n")
        return 0
    if args.judge:
        return judge(args.table, args.baseline, args.job_name, args.set_baseline)
    if args.repeat:
        return repeat(args.repeat)
    if args.self_test:
        return self_test()
    ap.error("choose --header, --row, --judge, --repeat, or --self-test")
    return 2


if __name__ == "__main__":
    sys.exit(main())
