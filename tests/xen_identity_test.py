#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""FM-1 Xenosynth's package identity, without JieLi's toolchain: run from the repo root,
  python3 tests/xen_identity_test.py
- tools/build.py: FM-1_47 and the release's X, Y, Z (1.8.6-xen -> FM-1_47186, xenosynth-1.8.6.fwsc), FM-1_47000 for
  other builds; Felucca's FM-1_9XY / FM-1_900 with FELUCCA_XENOSYNTH=0 or FELUCCA_XEN=0
- tools/fm1pkg_make.py writes it in the marker of a package (a dummy app and loader); make_site.py, fm1_install.py and
  web/fm1pkg.js read it back
- web/make_site.py publishes it as firmware/xenosynth-X.Y.Z.fwsc with the identity the installer checks after the install
The handshake's answers (bsp/chip/ota.c) are tests/xen_identity_test.c."""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "web"))
import fm1_install  # noqa: E402
import fm1pkg_make  # noqa: E402
import make_site  # noqa: E402

failed = 0


def ok(cond, what):
    global failed
    print(f"{what:<64} {'ok' if cond else 'FAIL'}")
    failed += not cond


def product_in_build(env, release=None):
    """tools/build.py's identity (and package name) for a release, with these environment variables"""
    code = ("import sys; sys.path.insert(0, 'tools'); import build\n"
            "r = sys.argv[1] if len(sys.argv) > 1 else None\n"
            "print(build.PRODUCT if not r else ' '.join(build.xen_release(r)) if build.XENOSYNTH else 'felucca')")
    return subprocess.run([sys.executable, "-c", code, *([release] if release else [])], cwd=ROOT, env=env,
                          capture_output=True, text=True, check=True).stdout.strip()


def build_identity():
    base = {"PATH": "/usr/bin:/bin"}
    ok(product_in_build(base) == "FM-1_47000", "build.py: FM-1_47000 for other builds")
    for rel, want in (("1.8.6-xen", "FM-1_47186 xenosynth-1.8.6.fwsc"), ("1.8.6", "FM-1_47186 xenosynth-1.8.6.fwsc"),
                      ("1.9-xen", "FM-1_47190 xenosynth-1.9.fwsc"), ("2.0.1.3-rc1", "FM-1_47201 xenosynth-2.0.1.3-rc1.fwsc")):
        ok(product_in_build(base, rel) == want, f"build.py --release {rel}: {want}")
    ok(product_in_build({**base, "FELUCCA_XENOSYNTH": "0"}) == "FM-1_900", "build.py, FELUCCA_XENOSYNTH=0: Felucca's FM-1_900")
    ok(product_in_build({**base, "FELUCCA_XEN": "0"}) == "FM-1_900", "build.py, FELUCCA_XEN=0: Felucca's FM-1_900")
    src = (ROOT / "firmware/loader/loader.c").read_text()
    ok('#define FELUCCA_ID "ota-FM-1_900"' in src, "the update loader keeps Felucca's ota-FM-1_900")


def package(product):
    """a package from a dummy app and loader (the loader marker in it, as make_site.py wants)"""
    flash = bytes((i * 7) & 0xFF for i in range(0x6000))
    ota = b"\0" * 64 + b"FELUCCA-LOADER-1" + bytes(range(256)) * 4
    return fm1pkg_make.ufw(flash, ota, product)


def marker():
    for product in ("FM-1_47186", "FM-1_47000", "FM-1_47999", "FM-1_900"):
        raw = package(product)
        ok(make_site.product_of(raw) == product and fm1_install.product_of(raw) == product,
           f"fm1pkg_make.py marker: {product} (make_site.py, fm1_install.py)")
    raw = package("FM-1_47186")
    ok(len(fm1_install.logical_image(raw)) == len(raw) - 20, "the marker: 20 bytes, out of the logical image")
    if shutil.which("node"):
        js = ("import { productOf } from %r; import { readFileSync } from 'node:fs';"
              "process.stdout.write(productOf(readFileSync(process.argv[1])));") % str(ROOT / "web/fm1pkg.js")
        with tempfile.NamedTemporaryFile(suffix=".fwsc") as f:
            f.write(raw)
            f.flush()
            r = subprocess.run(["node", "--input-type=module", "-e", js, f.name], capture_output=True, text=True)
        ok(r.stdout == "FM-1_47186", "web/fm1pkg.js productOf: FM-1_47186")
    else:
        print("web/fm1pkg.js productOf: skipped (needs node)")


def site():
    tmp = Path(tempfile.mkdtemp(prefix="xen-site-"))
    try:
        pkg = tmp / "xenosynth-1.8.6.fwsc"
        pkg.write_bytes(package("FM-1_47186"))
        make_site.main(pkg, "1.8.6", tmp / "site")
        fw = sorted(p.name for p in (tmp / "site/firmware").glob("*.fwsc"))
        html = (tmp / "site/webapp/installer/index.html").read_text(encoding="utf-8")
        meta = json.loads(re.search(r'\{"version": .*?\}', html)[0])
        ok(fw == ["xenosynth-1.8.6.fwsc"], "make_site.py: firmware/xenosynth-1.8.6.fwsc, the only package")
        ok(meta == {"version": "1.8.6", "product": "FM-1_47186", "pkg": "../../firmware/xenosynth-1.8.6.fwsc"},
           "make_site.py: the installer checks FM-1_47186 after the install")
        ok("HS_FULL" in html, "make_site.py: the installer asks for the whole identity (HS_FULL)")
        felucca = tmp / "felucca.fwsc"
        felucca.write_bytes(package("FM-1_918"))
        make_site.main(felucca, "1.8.6", tmp / "site")
        fw = sorted(p.name for p in (tmp / "site/firmware").glob("*.fwsc"))
        ok(fw == ["felucca-1.8.6.fwsc"], "make_site.py: Felucca's FM-1_918 (FELUCCA_XENOSYNTH=0) as felucca-1.8.6.fwsc")
        for bad in ("FM-1_015", "FM-1_4718", "FM-1_471860"):
            p = tmp / "bad.fwsc"
            p.write_bytes(package(bad))
            try:
                make_site.main(p, "1.8.6", tmp / "bad")
                ok(False, f"make_site.py refuses {bad}")
            except SystemExit as e:
                ok("identity" in str(e), f"make_site.py refuses {bad}")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


build_identity()
marker()
site()
print(f"XEN IDENTITY TESTS FAILED ({failed})" if failed else "xen identity tests passed")
sys.exit(1 if failed else 0)
