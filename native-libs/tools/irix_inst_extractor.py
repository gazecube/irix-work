#!/usr/bin/env python3
"""
IRIX inst payload extractor GUI/CLI v10

    irix_inst_extractor.py                      the window
    irix_inst_extractor.py DIST -o IRIX-TREE    unpack everything ("make tree" does this)

New in v10:
- Sets the permissions of the IDB (without setuid and setgid), so programs can be run.
- Creates the symbolic links of the IDB. Absolute ones are made relative, so that they stay inside the tree.
- Carries out one kind of command that packages run when installed: entries for the Icon Catalog (iconcatalogedit, by its
  older name iconbookedit), which are links, too.
- Several files at a time (--jobs); of several records for one destination (machine-specific files) the last one counts.
- The command line finds missing offsets, too, as the window did.

Critical fixes through v8:
- FIXED IDB ownership parsing: product.image.subsystem is recovered from
  the right side of the record, after optional attributes. It is NOT
  parts[6]. This was the reason x_eoe.sw.Xfonts was invisible.
- FIXED cmpsize(0): zero means the archive stores size() bytes directly;
  it must not be treated as a zero-length payload.

Earlier changes:
- size() and off() are required, but cmpsize() is optional.
  Some valid regular-file records are stored uncompressed and do not carry
  cmpsize(); those records were invisible to v5.
- Builds a distribution-wide archive index instead of only searching beside
  each IDB. This handles media layouts where .idb and payload images are in
  different sibling directories.
- Adds explicit Product / Image / Subsystem columns.
- Adds "Extract All Filtered..." so a subsystem such as x_eoe.sw.Xfonts can
  be reconstructed in one pass.
- Preserving IRIX destination paths is enabled by default.
- Prevents accidental basename collisions when path preservation is disabled.
- Reports product/subsystem counts after scanning, making missing subsystems
  obvious instead of silently hiding them.

No third-party Python packages are required. GUI uses tkinter and is loaded lazily.
"""

import os
import re
import shutil
import struct
import subprocess
import argparse
import sys
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path


SIZE_RE = re.compile(r'\bsize\((\d+)\)')
OFF_RE = re.compile(r'\boff\((\d+)\)')
CMPSIZE_RE = re.compile(r'\bcmpsize\((\d+)\)')
SYMVAL_RE = re.compile(r'\bsymval\(([^)]*)\)')


@dataclass
class Entry:
    idb_path: Path
    line_no: int
    dest: str
    src: str
    size: int
    off: int | None
    cmpsize: int | None
    product: str
    raw: str
    mode: int = 0o644
    link: str | None = None         # the target of a symbolic link

    @property
    def display_name(self):
        return os.path.basename(self.dest)

    @property
    def product_name(self):
        return self.product.split(".", 1)[0] if "." in self.product else self.product

    @property
    def image_name(self):
        parts = self.product.rstrip(".").split(".")
        return ".".join(parts[:2]) if len(parts) >= 2 else self.product

    @property
    def subsystem_name(self):
        parts = self.product.rstrip(".").split(".")
        return ".".join(parts[2:]) if len(parts) >= 3 else ""


def without_attributes(line: str):
    """The line without name(...) attributes. exitop("...") holds shell commands: quotes, spaces, parentheses, file names."""
    out = []
    i = 0
    while i < len(line):
        m = re.compile(r'\s\w+\(').match(line, i)
        if not m:
            out.append(line[i])
            i += 1
            continue
        i = m.end()
        quote = line[i] if i < len(line) and line[i] in "\"'" else None
        if quote:
            i += 1
            while i < len(line) and line[i] != quote:
                i += 2 if line[i] == "\\" else 1
        while i < len(line) and line[i] != ")":
            i += 1
        i += 1
        out.append(" ")
    return "".join(out)


def _product_token_from_parts(parts):
    """
    Return the product.image.subsystem ownership token.

    Real IRIX IDBs place attributes such as sum(), size(), off(), config(),
    cmpsize(), etc. BETWEEN source and the product token. The ownership token
    is therefore not parts[6]; in the supplied x_eoe.idb it is the final token,
    e.g.:

      f 0444 root sys DEST SRC sum(...) size(...) off(...) cmpsize(...)
          x_eoe.sw.Xfonts

    Scan from the right so optional trailing whitespace/attribute variation
    does not break ownership parsing.
    """
    for token in reversed(parts):
        if "(" in token or ")" in token:
            continue
        # Product ownership tokens are package identifiers, never paths.
        # Source/destination fields can contain dots (and variables such as
        # $rbase/usr/lib/CaseVision/system.launch), so do not mistake those
        # for product.image.subsystem.
        if "/" in token or "\\" in token:
            continue
        # Require at least product.image.subsystem.
        if token.count(".") >= 2:
            return token
    return None


def parse_idb_line(line: str, idb_path: Path, line_no: int):
    line = line.rstrip("\n")
    if not line or line.lstrip().startswith("#"):
        return None

    m_link = SYMVAL_RE.search(line)
    m_size = SIZE_RE.search(line)
    m_off = OFF_RE.search(line)
    is_link = m_link is not None and re.fullmatch(r'(?:\d+:)?l', line.split(None, 1)[0]) is not None
    if not m_size and not is_link:
        return None

    m_cmp = CMPSIZE_RE.search(line)

    parts = line.split()
    if len(parts) < 6:
        return None

    record_tag = parts[0]
    if not is_link and not re.fullmatch(r'(?:\d+:)?f', record_tag):
        return None
    if not re.fullmatch(r'[0-7]{3,4}', parts[1]):
        return None

    dest = parts[4]
    src = parts[5]
    product = _product_token_from_parts(without_attributes(line).split())
    if not product:
        # Older inst IDBs may omit product.image.subsystem on payload lines.
        # The IDB basename still identifies the owning image well enough for
        # archive lookup, so retain the record instead of making it invisible.
        product = idb_path.name[:-4] if idb_path.name.endswith(".idb") else idb_path.stem

    return Entry(
        idb_path=idb_path,
        line_no=line_no,
        dest=dest,
        src=src,
        size=int(m_size.group(1)) if m_size and not is_link else 0,
        off=int(m_off.group(1)) if m_off else None,
        cmpsize=int(m_cmp.group(1)) if m_cmp else None,
        product=product,
        raw=line,
        mode=int(parts[1], 8) & 0o777,
        link=m_link.group(1) if is_link else None,
    )

CATALOG_RE = re.compile(r'icon(?:book|catalog)edit\s+-add\s+\\?"Category:File Name:([^"\s\\]+)[^"]*"\s+-syspage\s+(\w+)')


def catalog_entries(line: str, idb_path: Path, line_no: int, owner: str):
    """Icon Catalog entries that an exitop() of this record adds: links from a page to the program."""
    return [
        Entry(idb_path=idb_path, line_no=line_no, src="", size=0, off=None, cmpsize=None, product=owner, raw=line.rstrip("\n"),
              dest=f"usr/lib/desktop/iconcatalog/pages/C/{page}/{os.path.basename(program)}", link=program)
        for program, page in CATALOG_RE.findall(line) if program.startswith("/")
    ]


def scan_idb_catalog(root: Path):
    """
    Scan every non-comment IDB line for ownership, regardless of record type.
    Uses the same right-to-left product-token recovery as parse_idb_line().
    """
    catalog = []
    for idb in sorted(root.rglob("*.idb")):
        try:
            with idb.open("r", errors="replace") as f:
                for i, line in enumerate(f, 1):
                    raw = line.rstrip("\n")
                    if not raw or raw.lstrip().startswith("#"):
                        continue
                    parts = raw.split()
                    if len(parts) < 7:
                        continue

                    product = _product_token_from_parts(without_attributes(raw).split())
                    if not product:
                        continue

                    catalog.append((
                        idb,
                        i,
                        parts[0],
                        parts[4] if len(parts) > 4 else "",
                        parts[5] if len(parts) > 5 else "",
                        product,
                        raw,
                    ))
        except OSError:
            pass
    return catalog

def catalog_matches(catalog, query: str):
    q = query.strip().lower()
    if not q:
        return []
    return [
        row for row in catalog
        if q in row[5].lower()
        or q in row[3].lower()
        or q in row[4].lower()
        or q in row[0].name.lower()
        or q in row[6].lower()
    ]


def scan_idbs(root: Path):
    entries = []
    for idb in sorted(root.rglob("*.idb")):
        try:
            with idb.open("r", errors="replace") as f:
                for i, line in enumerate(f, 1):
                    e = parse_idb_line(line, idb, i)
                    if e:
                        entries.append(e)
                    if "edit -add" in line or "edit  -add" in line:
                        entries += catalog_entries(line, idb, i, e.product if e else idb.stem)
        except OSError:
            pass
    return entries


def build_archive_index(root: Path):
    """
    Index payload image files by basename over the whole distribution root.

    IRIX media layouts are not guaranteed to keep every IDB directly beside
    every payload image, so v5's sibling-only resolver could miss valid images.
    """
    index = {}
    for p in root.rglob("*"):
        try:
            if not p.is_file() or p.suffix == ".idb":
                continue
        except OSError:
            continue
        index.setdefault(p.name, []).append(p.resolve())
    return index


def archive_name_from_product(entry: Entry):
    """
    product.image.subsystem -> product.image

      desktop_eoe.sw.envm          -> desktop_eoe.sw
      desktop_eoe.man.eoe          -> desktop_eoe.man
      x_eoe.sw.Xfonts              -> x_eoe.sw
      compiler_dev.sw64.lib        -> compiler_dev.sw64
    """
    parts = entry.product.rstrip(".").split(".")
    return ".".join(parts[:2]) if len(parts) >= 2 else None


def candidate_archive_paths(entry: Entry, archive_index):
    out = []
    wanted = archive_name_from_product(entry)

    if wanted:
        # with_name() rejects path-like strings. A malformed/legacy IDB line
        # must not abort a distribution-wide scan; only plain archive basenames
        # are eligible here.
        if "/" not in wanted and "\\" not in wanted and wanted not in (".", ".."):
            out.append(entry.idb_path.with_name(wanted))
            out.extend(archive_index.get(wanted, []))

    # Some media use foo.sw.idb next to foo.sw.
    stem = entry.idb_path.name
    if stem.endswith(".idb"):
        without_idb = stem[:-4]
        if "." in without_idb:
            out.append(entry.idb_path.with_name(without_idb))
            out.extend(archive_index.get(without_idb, []))

    # Component-boundary fallback for uncommon image names.
    for name, paths in archive_index.items():
        if entry.product == name or entry.product.startswith(name + "."):
            out.extend(paths)

    seen = set()
    uniq = []
    for p in out:
        try:
            key = p.resolve()
        except OSError:
            key = p
        if key not in seen:
            seen.add(key)
            uniq.append(p)
    return uniq


_resolved = {}


def resolve_archive(entry: Entry, archive_index):
    # The same for every file of a subsystem in one IDB.
    key = (id(archive_index), entry.idb_path, entry.product)
    if key not in _resolved:
        _resolved[key] = None
        for p in candidate_archive_paths(entry, archive_index):
            try:
                if p.is_file():
                    _resolved[key] = p.resolve()
                    break
            except OSError:
                pass
    return _resolved[key]


def populate_missing_offsets(entries, root: Path):
    """Recover offsets for older inst IDBs that omit off().

    Some IRIX media (including c++_eoe) store payload records sequentially in
    the image and omit off() from the IDB.  Each image begins with a short
    header, followed by repeated:

        be16(path_length), path_bytes, payload_bytes

    payload_bytes is cmpsize() when non-zero, otherwise size().
    """
    idx = build_archive_index(root)
    groups = {}
    for e in entries:
        if e.link is not None:
            continue
        arc = resolve_archive(e, idx)
        if arc is not None:
            groups.setdefault(arc, []).append(e)

    for arc, rows in groups.items():
        if not any(e.off is None for e in rows):
            continue
        rows.sort(key=lambda e: (str(e.idb_path), e.line_no))
        data = arc.read_bytes()
        pos = None
        # Find the first pathname record generically rather than assuming a
        # fixed image-header length.
        first = rows[0].dest.encode('utf-8')
        for probe in range(min(256, max(0, len(data) - 2))):
            if probe + 2 > len(data):
                break
            n = int.from_bytes(data[probe:probe+2], 'big')
            if n == len(first) and data[probe+2:probe+2+n] == first:
                pos = probe
                break
        if pos is None:
            continue

        for e in rows:
            if pos + 2 > len(data):
                break
            n = int.from_bytes(data[pos:pos+2], 'big')
            end = pos + 2 + n
            if n <= 0 or end > len(data):
                break
            stored = data[pos+2:end].decode('utf-8', errors='replace')
            if stored != e.dest:
                # Stop rather than assigning guessed offsets when the image
                # and IDB order do not agree.
                break
            if e.off is None:
                e.off = pos
            payload_len = e.cmpsize if e.cmpsize and e.cmpsize > 0 else e.size
            pos = end + payload_len


def read_record(archive_path: Path, entry: Entry):
    if entry.off is None:
        raise ValueError("Archive offset is unknown for this record")
    with archive_path.open("rb") as f:
        f.seek(entry.off)

        raw_len = f.read(2)
        if len(raw_len) != 2:
            raise ValueError("Could not read record pathname length")

        path_len = struct.unpack(">H", raw_len)[0]
        if path_len <= 0 or path_len > 65535:
            raise ValueError(f"Implausible record pathname length: {path_len}")

        path_bytes = f.read(path_len)
        if len(path_bytes) != path_len:
            raise ValueError("Short read while reading record pathname")

        stored_path = path_bytes.decode("utf-8", errors="replace")

        payload_len = entry.cmpsize if entry.cmpsize and entry.cmpsize > 0 else entry.size
        payload = f.read(payload_len)
        if len(payload) != payload_len:
            raise ValueError(
                f"Short payload read: expected {payload_len}, got {len(payload)}"
            )

    return stored_path, payload


def decompress_unix_compress(data: bytes):
    exe = shutil.which("uncompress")
    errors = []

    if exe:
        proc = subprocess.run(
            [exe, "-c"],
            input=data,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        if proc.returncode == 0:
            return proc.stdout
        errors.append("uncompress: " + proc.stderr.decode(errors="replace").strip())
    else:
        errors.append("uncompress not found")

    gzip = shutil.which("gzip")
    if gzip:
        proc = subprocess.run(
            [gzip, "-cd"],
            input=data,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        if proc.returncode == 0:
            return proc.stdout
        errors.append("gzip: " + proc.stderr.decode(errors="replace").strip())
    else:
        errors.append("gzip not found")

    raise RuntimeError(
        "Payload is Unix compress (.Z), but decompression failed. "
        "Install ncompress or gzip with .Z support.\n" + "; ".join(errors)
    )


def safe_destination(out_dir: Path, irix_dest: str):
    """
    Force an IRIX destination to remain under out_dir.
    """
    rel = Path(os.path.normpath(irix_dest.lstrip("/")))         # "MG/../ge11.bin" is a file of SGI's
    if rel.is_absolute() or any(part == ".." for part in rel.parts):
        raise ValueError(f"Unsafe destination path: {irix_dest!r}")
    return out_dir / rel


def matches(e, q):
    q=q.lower().strip()
    return not q or any(q in x.lower() for x in
        (e.dest,e.src,e.product,e.idb_path.name,e.raw))

def output_destination(out_dir: Path, entry: Entry, preserve_paths=True, used=None):
    if preserve_paths:
        return safe_destination(out_dir, entry.dest)

    name = os.path.basename(entry.dest.rstrip("/")) or "payload"
    dest = out_dir / name
    if used is None:
        return dest

    key = str(dest).lower()
    if key not in used:
        used.add(key)
        return dest

    base = dest.stem
    suffix = dest.suffix
    n = 2
    while True:
        candidate = dest.with_name(f"{base}.{n}{suffix}")
        key = str(candidate).lower()
        if key not in used:
            used.add(key)
            return candidate
        n += 1


def make_link(e, out: Path):
    """A symbolic link of the IDB. Never replaces a file or a directory."""
    dest = safe_destination(out, e.dest)
    target = e.link
    if target.startswith("/"):
        inside = safe_destination(out, target)
        target = os.path.relpath(inside, dest.parent)
    if dest.is_symlink():
        dest.unlink()
    elif dest.exists():
        return                          # a file for some machines, a link for others: the file stays
    dest.parent.mkdir(parents=True, exist_ok=True)
    os.symlink(target, dest)


def extract(entries, root, out, decompress=True, preserve_paths=True, progress=None, jobs=1, quiet=False):
    idx = build_archive_index(root)
    ok = bad = 0
    used = set()
    links = [e for e in entries if e.link is not None and preserve_paths]
    files = [e for e in entries if e.link is None]
    if preserve_paths:
        # Machine-specific files share a destination: the last record counts, whatever the order of writing.
        files = list({e.dest: e for e in files}.values())
        links = list({e.dest: e for e in links}.values())
    total = len(files) + len(links)
    pos = 0

    def one(e):
        arc = resolve_archive(e, idx)
        if arc is None:
            raise FileNotFoundError(archive_name_from_product(e))
        stored, payload = read_record(arc, e)
        if stored != e.dest:
            raise ValueError(f"the archive has {stored!r} at this offset")
        is_z = payload.startswith(b"\x1f\x9d")
        # cmpsize(), not the .Z magic by itself, tells us whether inst
        # compressed the payload for distribution.  Some installed files
        # are intentionally Unix-compress files (for example catman *.Z);
        # those bytes are the final file and must remain compressed.
        archive_compressed = bool(
            is_z and e.cmpsize is not None and e.cmpsize > 0
        )
        data = (
            decompress_unix_compress(payload)
            if archive_compressed and decompress
            else payload
        )
        dest = output_destination(out, e, preserve_paths, used)
        if archive_compressed and not decompress and not dest.name.lower().endswith(".z"):
            dest = dest.with_name(dest.name + ".Z")
        expected = e.size if (not archive_compressed or decompress) else e.cmpsize
        if len(data) != expected:
            raise ValueError(f"size {len(data)} != {expected}")
        dest.parent.mkdir(parents=True, exist_ok=True)
        if dest.is_symlink():
            dest.unlink()               # do not write through a link of an earlier run
        dest.write_bytes(data)
        os.chmod(dest, e.mode | 0o600)

    def attempt(job):
        call, e = job
        try:
            call(e)
            return e, None
        except Exception as ex:
            return e, ex

    def report(results):
        nonlocal ok, bad, pos
        for e, ex in results:
            pos += 1
            if ex is None:
                ok += 1
                if not quiet:
                    print(e.dest)
            else:
                bad += 1
                print(f"ERROR {e.dest}: {ex}", file=sys.stderr)
            if progress:
                progress(pos, total, e, ex)

    if jobs > 1 and preserve_paths:
        with ThreadPoolExecutor(jobs) as pool:
            report(pool.map(attempt, [(one, e) for e in files]))
    else:
        report(map(attempt, [(one, e) for e in files]))
    report(map(attempt, [(lambda e: make_link(e, out), e) for e in links]))
    return ok, bad


def run_gui(initial_root=None):
    try:
        import tkinter as tk
        from tkinter import filedialog, messagebox, ttk
    except ImportError as exc:
        raise SystemExit("tkinter is not available in this Python installation") from exc

    class ExtractorGui:
        def __init__(self, master):
            self.master = master
            self.master.title("IRIX inst Payload Extractor v10")
            self.master.geometry("1180x720")
            self.master.minsize(850, 520)

            self.root_var = tk.StringVar(value=str(initial_root or ""))
            self.out_var = tk.StringVar()
            self.filter_var = tk.StringVar()
            self.preserve_var = tk.BooleanVar(value=True)
            self.decompress_var = tk.BooleanVar(value=True)
            self.status_var = tk.StringVar(value="Choose an IRIX distribution root, then Scan.")

            self.root_path = None
            self.entries = []
            self.catalog = []
            self.filtered = []
            self.busy = False

            self._build()
            self.filter_var.trace_add("write", lambda *_: self.refresh_tree())

            if initial_root:
                self.scan()

        def _build(self):
            top = ttk.Frame(self.master, padding=8)
            top.pack(fill="x")
            top.columnconfigure(1, weight=1)

            ttk.Label(top, text="Distribution root:").grid(row=0, column=0, sticky="w")
            ttk.Entry(top, textvariable=self.root_var).grid(row=0, column=1, sticky="ew", padx=6)
            ttk.Button(top, text="Browse...", command=self.browse_root).grid(row=0, column=2)
            ttk.Button(top, text="Scan", command=self.scan).grid(row=0, column=3, padx=(6, 0))

            ttk.Label(top, text="Filter:").grid(row=1, column=0, sticky="w", pady=(7, 0))
            ent = ttk.Entry(top, textvariable=self.filter_var)
            ent.grid(row=1, column=1, sticky="ew", padx=6, pady=(7, 0))
            ttk.Button(top, text="Clear", command=lambda: self.filter_var.set("")).grid(row=1, column=2, pady=(7, 0))

            frame = ttk.Frame(self.master, padding=(8, 0, 8, 0))
            frame.pack(fill="both", expand=True)
            frame.rowconfigure(0, weight=1)
            frame.columnconfigure(0, weight=1)

            cols = ("dest", "product", "image", "subsystem", "size", "stored")
            self.tree = ttk.Treeview(frame, columns=cols, show="headings", selectmode="extended")
            headings = {
                "dest": "Destination",
                "product": "Product",
                "image": "Image",
                "subsystem": "Subsystem",
                "size": "Size",
                "stored": "Stored",
            }
            widths = {"dest": 390, "product": 210, "image": 160, "subsystem": 180, "size": 90, "stored": 90}
            for c in cols:
                self.tree.heading(c, text=headings[c])
                self.tree.column(c, width=widths[c], anchor="w" if c not in ("size", "stored") else "e")
            self.tree.grid(row=0, column=0, sticky="nsew")

            ybar = ttk.Scrollbar(frame, orient="vertical", command=self.tree.yview)
            xbar = ttk.Scrollbar(frame, orient="horizontal", command=self.tree.xview)
            self.tree.configure(yscrollcommand=ybar.set, xscrollcommand=xbar.set)
            ybar.grid(row=0, column=1, sticky="ns")
            xbar.grid(row=1, column=0, sticky="ew")

            bottom = ttk.Frame(self.master, padding=8)
            bottom.pack(fill="x")
            bottom.columnconfigure(1, weight=1)

            ttk.Label(bottom, text="Output:").grid(row=0, column=0, sticky="w")
            ttk.Entry(bottom, textvariable=self.out_var).grid(row=0, column=1, sticky="ew", padx=6)
            ttk.Button(bottom, text="Browse...", command=self.browse_output).grid(row=0, column=2)

            opts = ttk.Frame(bottom)
            opts.grid(row=1, column=0, columnspan=3, sticky="ew", pady=(7, 0))
            ttk.Checkbutton(opts, text="Preserve IRIX destination paths", variable=self.preserve_var).pack(side="left")
            ttk.Checkbutton(opts, text="Decompress .Z payloads", variable=self.decompress_var).pack(side="left", padx=(16, 0))

            actions = ttk.Frame(bottom)
            actions.grid(row=2, column=0, columnspan=3, sticky="ew", pady=(8, 0))
            ttk.Button(actions, text="Extract Selected...", command=self.extract_selected).pack(side="left")
            ttk.Button(actions, text="Extract All Filtered...", command=self.extract_filtered).pack(side="left", padx=(6, 0))
            ttk.Button(actions, text="Diagnostics", command=self.show_diagnostics).pack(side="left", padx=(6, 0))
            ttk.Button(actions, text="Quit", command=self.master.destroy).pack(side="right")

            ttk.Separator(self.master).pack(fill="x")
            ttk.Label(self.master, textvariable=self.status_var, anchor="w", padding=(8, 5)).pack(fill="x")

        def browse_root(self):
            p = filedialog.askdirectory(title="Choose IRIX distribution root")
            if p:
                self.root_var.set(p)

        def browse_output(self):
            p = filedialog.askdirectory(title="Choose extraction output directory")
            if p:
                self.out_var.set(p)

        def set_busy(self, value, text=None):
            self.busy = value
            if text is not None:
                self.status_var.set(text)
            self.master.update_idletasks()

        def scan(self):
            if self.busy:
                return
            p = Path(self.root_var.get()).expanduser()
            try:
                p = p.resolve()
            except OSError:
                pass
            if not p.is_dir():
                messagebox.showerror("IRIX inst extractor", f"Not a directory:\n{p}")
                return

            self.set_busy(True, "Scanning IDBs...")
            try:
                self.root_path = p
                self.catalog = scan_idb_catalog(p)
                self.entries = scan_idbs(p)
                populate_missing_offsets(self.entries, p)
                self.refresh_tree()
                products = {e.product_name for e in self.entries}
                subsystems = {e.product for e in self.entries}
                self.status_var.set(
                    f"{len(self.entries)} extractable files; "
                    f"{len(products)} products; {len(subsystems)} subsystem ownership groups"
                )
            except Exception as exc:
                messagebox.showerror("Scan failed", str(exc))
                self.status_var.set("Scan failed.")
            finally:
                self.busy = False

        def refresh_tree(self):
            q = self.filter_var.get()
            self.filtered = [e for e in self.entries if matches(e, q)]
            self.tree.delete(*self.tree.get_children())
            for i, e in enumerate(self.filtered):
                stored = e.cmpsize if e.cmpsize is not None and e.cmpsize > 0 else e.size
                self.tree.insert("", "end", iid=str(i), values=(
                    e.dest,
                    e.product_name,
                    e.image_name,
                    e.subsystem_name,
                    e.size,
                    stored,
                ))
            if self.entries:
                self.status_var.set(f"Showing {len(self.filtered)} of {len(self.entries)} extractable files")

        def ensure_output(self):
            if not self.root_path:
                messagebox.showerror("IRIX inst extractor", "Scan a distribution first.")
                return None
            text = self.out_var.get().strip()
            if not text:
                p = filedialog.askdirectory(title="Choose extraction output directory")
                if not p:
                    return None
                self.out_var.set(p)
                text = p
            out = Path(text).expanduser()
            out.mkdir(parents=True, exist_ok=True)
            return out.resolve()

        def _extract(self, rows):
            if self.busy or not rows:
                if not rows:
                    messagebox.showinfo("IRIX inst extractor", "No files match the current selection/filter.")
                return
            out = self.ensure_output()
            if out is None:
                return

            self.set_busy(True, f"Extracting {len(rows)} files...")
            errors = []

            def progress(pos, total, entry, exc):
                if exc is not None:
                    errors.append((entry.dest, str(exc)))
                self.status_var.set(f"Extracting {pos}/{total}: {entry.dest}")
                self.master.update_idletasks()

            try:
                ok, bad = extract(
                    rows,
                    self.root_path,
                    out,
                    decompress=self.decompress_var.get(),
                    preserve_paths=self.preserve_var.get(),
                    progress=progress,
                )
            finally:
                self.busy = False

            self.status_var.set(f"Extracted {ok}; failed {bad}; output: {out}")
            if bad:
                preview = "\n".join(f"{p}: {msg}" for p, msg in errors[:12])
                if len(errors) > 12:
                    preview += f"\n... {len(errors) - 12} more"
                messagebox.showwarning("Extraction completed with errors", f"Extracted {ok}; failed {bad}.\n\n{preview}")
            else:
                messagebox.showinfo("Extraction complete", f"Extracted {ok} file(s) to:\n{out}")

        def extract_selected(self):
            rows = []
            for iid in self.tree.selection():
                try:
                    rows.append(self.filtered[int(iid)])
                except (ValueError, IndexError):
                    pass
            self._extract(rows)

        def extract_filtered(self):
            self._extract(list(self.filtered))

        def show_diagnostics(self):
            if not self.root_path:
                messagebox.showinfo("Diagnostics", "Scan a distribution first.")
                return
            products = sorted({e.product_name for e in self.entries})
            subsystems = sorted({e.product for e in self.entries})
            idbs = list(self.root_path.rglob("*.idb"))
            text = (
                f"IDBs: {len(idbs)}\n"
                f"Owned catalog records: {len(self.catalog)}\n"
                f"Extractable records: {len(self.entries)}\n"
                f"Current filter matches: {len(self.filtered)}\n"
                f"Products: {len(products)}\n"
                f"Subsystem ownership groups: {len(subsystems)}"
            )
            messagebox.showinfo("IRIX inst extractor diagnostics", text)

    root = tk.Tk()
    ExtractorGui(root)
    root.mainloop()
    return 0


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)

    # GUI is the default when launched without arguments. --gui optionally
    # accepts a distribution root so file-manager launchers can preselect it.
    if not argv:
        return run_gui()
    if argv[0] == "--gui":
        initial = Path(argv[1]).expanduser().resolve() if len(argv) > 1 else None
        return run_gui(initial)

    p = argparse.ArgumentParser(description="IRIX inst payload extractor GUI/CLI v10")
    p.add_argument("root", type=Path)
    p.add_argument("-f", "--filter", default="")
    p.add_argument("-o", "--output", type=Path)
    p.add_argument("-l", "--list", action="store_true")
    p.add_argument("--catalog", action="store_true")
    p.add_argument("--diagnose", action="store_true")
    p.add_argument("--no-decompress", action="store_true")
    p.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1)
    p.add_argument("-q", "--quiet", action="store_true", help="report progress and errors only")
    a = p.parse_args(argv)
    root = a.root.expanduser().resolve()
    if not root.is_dir():
        p.error(f"not a directory: {root}")
    cat = scan_idb_catalog(root)
    es = scan_idbs(root)
    if a.output or a.list:
        populate_missing_offsets(es, root)
    es = [e for e in es if matches(e, a.filter)]
    if a.diagnose:
        print(f"IDBs: {len(list(root.rglob('*.idb')))}")
        print(f"Owned records: {len(cat)}")
        print(f"Extractable matches: {len(es)}")
    if a.catalog:
        rows = catalog_matches(cat, a.filter) if a.filter else cat
        for r in rows:
            print(f"{r[0]}:{r[1]}\t{r[3]}\t{r[5]}")
    if a.list:
        for e in es:
            print(f"{e.product}\t{e.size}\t{e.off}\t{e.dest}")
    if a.output:
        a.output.mkdir(parents=True, exist_ok=True)
        def progress(pos, total, entry, exc):
            if pos % 2000 == 0 or pos == total:
                print(f"  {pos} of {total}", file=sys.stderr, flush=True)
        ok, bad = extract(es, root, a.output, not a.no_decompress, jobs=a.jobs, quiet=a.quiet,
                          progress=progress if a.quiet else None)
        print(f"Extracted {ok}; failed {bad}", file=sys.stderr)
        return bool(bad)
    if not (a.list or a.catalog or a.diagnose):
        p.error("use --list, --catalog, --diagnose, --output, or launch with --gui")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
