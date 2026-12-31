#!/usr/bin/env python3
"""Costean OS D1: prepare the build overlay from this repository plus the user's own stock firmware.

The repository ships only Costean OS files. Four files in the finished image are
stock VolcMiner files with small Costean OS edits, and one is the stock web page
kept under a new name. This script recreates those five files from the stock
initramfs that the user supplies, so no stock VolcMiner file is distributed here.

Usage: prepare_overlay.py STOCK_INITRAMFS OUT_OVERLAY
  STOCK_INITRAMFS  initramfs.bin.SD from the stock VolcMiner D1 MINI 2025-11-10 package
                   (or the stock uramdisk.image.gz, same format)
"""
import gzip, hashlib, os, shutil, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import newc

STOCK_INITRAMFS_SHA256 = "aa84805c60708c03009951d38625498daee59970dc4f8f52b59dfb89b11a1d3a"

def die(msg):
    sys.exit("prepare_overlay: " + msg)


def read_stock(path):
    raw = open(path, "rb").read()
    if raw[:2] == b"\x1f\x8b":
        body = raw
    elif raw[:4] == b"\x27\x05\x19\x56":
        body = raw[64:]
    else:
        die("not a gzip initramfs or a u-boot ramdisk: " + path)
    try:
        cpio = gzip.decompress(body)
    except Exception as e:
        die("cannot decompress stock initramfs: %s" % e)
    tmp = path + ".costean-tmp.cpio"
    open(tmp, "wb").write(cpio)
    try:
        ents, _ = newc.read(tmp)
    finally:
        os.remove(tmp)
    return {e["name"]: e["data"] for e in ents}


def replace_once(data, old, new, what):
    n = data.count(old)
    if n != 1:
        die("%s: expected exactly one match, found %d (is this the 2025-11-10 stock firmware?)" % (what, n))
    return data.replace(old, new)


def edit_cgminer_sh(d):
    anchor = b'\tPARAMS="--version-file /usr/bin/compile_time "\n'
    insert = (
        b"\t# Split On: append --load-balance so strategy is 3 even if the JSON\n"
        b"\t# key is ignored. Split Off (the default): PARAMS stay exactly stock.\n"
        b"\tif [ -f /usr/lib/costean/cgminer-params.sh ]; then\n"
        b"\t\t. /usr/lib/costean/cgminer-params.sh\n"
        b"\t\tcostean_cgminer_extra\n"
        b"\t\tif [ -n \"$COSTEA_CGMINER_EXTRA\" ]; then\n"
        b"\t\t\tPARAMS=\"$PARAMS$COSTEA_CGMINER_EXTRA \"\n"
        b"\t\tfi\n"
        b"\tfi\n"
    )
    d = replace_once(d, anchor, anchor + insert, "etc/init.d/cgminer.sh")
    # Standby and safe shut down: leave cgminer stopped until mining resumes.
    anchor = b"do_start() {\n\n\tNIC=eth0\n"
    insert = (
        b"\t# Costean OS c17: do not start mining while in standby or safe shut down\n"
        b"\tif [ -f /tmp/costean-power.state ]; then\n"
        b"\t\t_pstate=$(sed -n 's/^STATE=\"\\([^\"]*\\)\"/\\1/p' /tmp/costean-power.state 2>/dev/null)\n"
        b"\t\tcase \"$_pstate\" in\n"
        b"\t\t\tstandby|cooling|safe_unplug)\n"
        b"\t\t\t\techo \"Costean OS: skipping cgminer start (power state=$_pstate)\"\n"
        b"\t\t\t\treturn 0\n"
        b"\t\t\t\t;;\n"
        b"\t\tesac\n"
        b"\tfi\n"
    )
    d = replace_once(d, anchor, b"do_start() {\n" + insert + b"\n\tNIC=eth0\n", "etc/init.d/cgminer.sh")
    return d


def blank_pools(d, what):
    # Blank the stock factory pool URL, worker and password. Only the first
    # pool block carries values in the stock files; match by key, and refuse
    # if the result still contains a non-empty pool field.
    import re
    out = d
    for key in (b"url", b"user", b"pass"):
        out = re.sub(rb'("' + key + rb'"\s*:\s*")[^"]+(")', rb"\1\2", out)
    for key in (b"url", b"user", b"pass"):
        if re.search(rb'"' + key + rb'"\s*:\s*"[^"]+"', out):
            die(what + ": could not blank all pool fields")
    if out == d:
        die(what + ": nothing was blanked (unexpected stock file)")
    return out


def main():
    if len(sys.argv) != 3:
        die(__doc__)
    stock_path, out = sys.argv[1], sys.argv[2]
    digest = hashlib.sha256(open(stock_path, "rb").read()).hexdigest()
    if digest != STOCK_INITRAMFS_SHA256:
        print("warning: %s sha256 %s is not the stock D1 MINI 2025-11-10 initramfs (%s);"
              " continuing, the edits below will refuse if the stock files differ" % (stock_path, digest, STOCK_INITRAMFS_SHA256),
              file=sys.stderr)
    stock = read_stock(stock_path)
    repo_overlay = os.path.join(os.path.dirname(HERE), "overlay")
    if os.path.exists(out):
        shutil.rmtree(out)
    shutil.copytree(repo_overlay, out)

    need = ["etc/init.d/cgminer.sh", "etc/cgminer.conf.factory",
            "www/pages/cgi-bin/get_miner_conf.cgi", "www/pages/index.html",
            "usr/bin/netmonitor", "usr/bin/poolConnect"]
    for n in need:
        if n not in stock:
            die("stock initramfs has no " + n)

    edits = {
        "etc/init.d/cgminer.sh": edit_cgminer_sh(stock["etc/init.d/cgminer.sh"]),
        "etc/cgminer.conf.factory": blank_pools(stock["etc/cgminer.conf.factory"], "etc/cgminer.conf.factory"),
        "www/pages/cgi-bin/get_miner_conf.cgi": blank_pools(stock["www/pages/cgi-bin/get_miner_conf.cgi"], "get_miner_conf.cgi"),
        "www/pages/stock.html": stock["www/pages/index.html"],
    }
    for name, data in edits.items():
        p = os.path.join(out, name)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, "wb").write(data)
    print("overlay prepared in", out)


if __name__ == "__main__":
    main()
