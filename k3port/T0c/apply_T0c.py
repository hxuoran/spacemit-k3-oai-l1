#!/usr/bin/env python3
"""Idempotent patch: time gNB OFDM demod in nr_ulsim (ulsim.c only).

Do not run this during the offline phase. On k3 it edits
openair1/SIMULATION/NR_PHY/ulsim.c and nothing else.

The timer is a local time_stats_t, same {0} initializer as channel_stats.
It is reset at the start of each SNR point, next to phy_proc_rx, because the
new line is printed beside "Total PHY proc rx" and later added to that
number. channel_stats itself is not reset; copying that would mix SNR points
into the last printed line while phy_proc_rx would not. reset_meas on a
zeroed time_stats_t is safe: the sorted-list reset returns immediately when
the list was never initialized, and printStatIndent does not read that list.

start_meas/stop_meas wrap the single nr_ofdm_demod_and_rx_rotation call.
printStatIndent uses the same microsecond conversion as the neighboring
lines and as printDistribution's mean: diff/trials/1000 (clock is nanoseconds).
The fixed label is "gNB OFDM demod + RX rotation".

Anchors are exact text, not line numbers. A missing anchor or a half-applied
patch exits without writing. A complete patch is left untouched, so an
existing .orig_k3 backup is not overwritten.
"""
import os
import shutil
import sys


def indent(n):
    return " " * n


def load(path):
    try:
        raw = open(path, "r", encoding="utf-8", newline="").read()
    except OSError as exc:
        sys.exit("cannot read %s: %s" % (path, exc))
    if "\0" in raw:
        sys.exit("binary file; not patching")
    if "\r\n" in raw:
        return raw.replace("\r\n", "\n"), "\r\n"
    if "\r" in raw:
        sys.exit("CR-only line endings; not patching")
    return raw, "\n"


def main():
    if len(sys.argv) > 2:
        sys.exit("usage: apply_T0c.py [ulsim.c]")
    path = (
        sys.argv[1]
        if len(sys.argv) == 2
        else "/opt/oai/openairinterface5g/openair1/SIMULATION/NR_PHY/ulsim.c"
    )
    norm = os.path.abspath(path).replace("\\", "/")
    if "k3-oai-src" in norm:
        sys.exit("refusing to patch the read-only reference tree: %s" % path)
    if "board_snapshot_" in norm:
        sys.exit("refusing to patch an archive snapshot: %s" % path)
    if not os.path.isfile(path):
        sys.exit("not a file: %s" % path)

    src, nl = load(path)

    piece_decl = indent(2) + "time_stats_t ofdm_demod_stats = {0};\n"
    piece_reset = indent(4) + "reset_meas(&ofdm_demod_stats);\n"
    piece_start = indent(8) + "start_meas(&ofdm_demod_stats);\n"
    piece_stop = indent(8) + "stop_meas(&ofdm_demod_stats);\n"
    piece_print = indent(6) + 'printStatIndent(&ofdm_demod_stats, "gNB OFDM demod + RX rotation");\n'
    pieces = [piece_decl, piece_reset, piece_start, piece_stop, piece_print]
    found = [p for p in pieces if p in src]
    if len(found) == len(pieces):
        print("already patched:", path)
        return 0
    if found:
        sys.exit("partial T0c patch (%d/%d pieces); not modifying %s" % (len(found), len(pieces), path))

    call = "\n".join(
        [
            indent(8) + "nr_ofdm_demod_and_rx_rotation(rxdata,",
            indent(38) + "gNB->common_vars.rxdataF,",
            indent(38) + "&gNB->frame_parms,",
            indent(38) + "gNB->frame_parms.nb_antennas_rx,",
            indent(38) + "slot,",
            indent(38) + "0,",
            indent(38) + "link_type_ul,",
            indent(38) + "was_symbol_used);",
        ]
    )
    decl_old = indent(2) + "time_stats_t channel_stats = {0};\n"
    reset_old = indent(4) + "reset_meas(&gNB->phy_proc_rx);\n"
    print_old = indent(6) + 'printDistribution(&gNB->phy_proc_rx, "Total PHY proc rx");\n'
    anchors = [
        (decl_old, "channel_stats declaration"),
        (reset_old, "reset_meas(&gNB->phy_proc_rx)"),
        (call + "\n", "nr_ofdm_demod_and_rx_rotation call"),
        (print_old, "Total PHY proc rx print"),
    ]
    for old, name in anchors:
        n = src.count(old)
        if n != 1:
            sys.exit("%s found %d times; not patching" % (name, n))

    src = src.replace(decl_old, decl_old + piece_decl, 1)
    src = src.replace(reset_old, reset_old + piece_reset, 1)
    src = src.replace(call + "\n", piece_start + call + "\n" + piece_stop, 1)
    src = src.replace(print_old, print_old + piece_print, 1)

    for piece in pieces:
        if src.count(piece) != 1:
            sys.exit("internal patch error, not writing: %r" % piece)
    if src.count("nr_ofdm_demod_and_rx_rotation(") != 1:
        sys.exit("internal patch error: demod call count changed; not writing")

    out = src if nl == "\n" else src.replace("\n", "\r\n")
    bak = path + ".orig_k3"
    shutil.copy2(path, bak)
    try:
        fh = open(path, "w", encoding="utf-8", newline="")
    except OSError as exc:
        sys.exit("cannot write %s: %s" % (path, exc))
    with fh:
        fh.write(out)
    print("patched:", path, "(backup .orig_k3)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
