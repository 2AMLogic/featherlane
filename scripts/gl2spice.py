#!/usr/bin/env python3
"""Turn fl's gate-level netlist (module.gl.v) into a SPICE reference for LVS.

    scripts/gl2spice.py module.gl.v layout.spice out.spice

module.gl.v may have no power pins, and its cells have no SPICE models in this
repository. Each cell's port order, and its body, are taken from the
hierarchical extraction of the layout (layout.spice, from scripts/lvs.tcl),
and every power or well port is tied to the top-level VDD or VSS. The cell
bodies are then the same on both sides, so the comparison netgen makes is
the connectivity between cells: what the router built against what the
netlist asked for. Cell layouts themselves are not checked here.
"""
import re
import sys

POWER = {"VDD": "VDD", "VNW": "VDD", "VSS": "VSS", "VPW": "VSS"}

PORT_RE = re.compile(r"^\s*(input|output|inout)\s*(\[(\d+):(\d+)\])?\s*([A-Za-z_]\w*)\s*,?\s*$")
INST_RE = re.compile(r"^\s*([A-Za-z_]\w*)\s+([A-Za-z_]\w*)\s*\(\s*$")
PIN_RE = re.compile(r"\.([A-Za-z_]\w*)\(\s*([^)]*?)\s*\)")
ALIAS_RE = re.compile(r"^\s*(?:assign|wire)\s+([\w\[\]]+)\s*=\s*([\w\[\]]+)\s*;")


class Nets:
    """Union-find over net names, keeping a port name as a net's name."""

    def __init__(self, ports):
        self.parent = {}
        self.ports = set(ports)

    def find(self, n):
        self.parent.setdefault(n, n)
        while self.parent[n] != n:
            self.parent[n] = self.parent[self.parent[n]]
            n = self.parent[n]
        return n

    def union(self, a, b):
        ra, rb = self.find(a), self.find(b)
        if ra == rb:
            return
        if ra in self.ports and rb in self.ports:
            sys.exit(f"gl2spice: ports {ra} and {rb} are the same net; LVS cannot express that")
        if rb in self.ports:
            ra, rb = rb, ra
        self.parent[rb] = ra


def read_subckts(path):
    """Return {name: (ports, text)} for every .subckt in a SPICE file."""
    subckts, lines = {}, []
    with open(path) as f:
        for raw in f:
            if raw.startswith("+") and lines:
                lines[-1] += " " + raw[1:].strip()
            else:
                lines.append(raw.rstrip("\n"))
    cur, body = None, []
    for line in lines:
        words = line.split()
        if words and words[0].lower() == ".subckt":
            cur, body = words, [line]
        elif cur is not None:
            body.append(line)
            if words and words[0].lower() == ".ends":
                subckts[cur[1]] = (cur[2:], "\n".join(body))
                cur = None
    return subckts


def read_gl(path):
    module, ports, aliases, insts = None, [], [], []
    with open(path) as f:
        text = f.read()
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        if module is None:
            m = re.match(r"^\s*module\s+(\w+)\s*\(", line)
            if m:
                module = m.group(1)
            i += 1
            continue
        m = PORT_RE.match(line)
        if m and not insts:
            name = m.group(5)
            if m.group(2):
                hi, lo = int(m.group(3)), int(m.group(4))
                step = -1 if hi >= lo else 1
                ports += [f"{name}[{b}]" for b in range(hi, lo + step, step)]
            else:
                ports.append(name)
            i += 1
            continue
        m = ALIAS_RE.match(line)
        if m:
            aliases.append((m.group(1), m.group(2)))
            i += 1
            continue
        m = INST_RE.match(line)
        if m and m.group(1) not in ("module", "input", "output", "wire", "assign"):
            cell, inst, pins = m.group(1), m.group(2), {}
            i += 1
            while i < len(lines) and not lines[i].strip().startswith(");"):
                for pm in PIN_RE.finditer(lines[i]):
                    pins[pm.group(1)] = pm.group(2)
                i += 1
            # Layout-only cells: newer fl versions list them, and lvs.sh ignores them in the layout.
            if not re.search(r"__tap_|__fill|__decap", cell):
                insts.append((cell, inst, pins))
        i += 1
    if module is None:
        sys.exit(f"gl2spice: no module in {path}")
    return module, ports, aliases, insts


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    gl, layout, out = sys.argv[1:]
    module, ports, aliases, insts = read_gl(gl)
    # Newer fl versions list VDD and VSS as ports; they are added below.
    ports = [p for p in ports if p not in ("VDD", "VSS")]
    subckts = read_subckts(layout)
    nets = Nets(ports + ["VDD", "VSS"])
    for a, b in aliases:
        nets.union(a, b)

    missing = sorted({c for c, _, _ in insts if c not in subckts})
    if missing:
        sys.exit("gl2spice: cells used by the netlist but not in the layout extraction: " + ", ".join(missing))

    used = sorted({c for c, _, _ in insts})
    nc = 0
    with open(out, "w") as f:
        f.write(f"* LVS reference for {module}, from {gl} by scripts/gl2spice.py\n")
        f.write("* Cell bodies copied from the layout extraction; see the script header.\n\n")
        for c in used:
            f.write(subckts[c][1] + "\n\n")
        f.write(f".subckt {module} {' '.join(ports)} VDD VSS\n")
        for cell, inst, pins in insts:
            cell_ports = subckts[cell][0]
            conns = []
            for p in cell_ports:
                if p in pins and pins[p]:
                    conns.append(nets.find(pins[p]))
                elif p in POWER:
                    conns.append(POWER[p])
                else:
                    nc += 1
                    conns.append(f"_nc{nc}")
            unknown = set(pins) - set(cell_ports)
            if unknown:
                sys.exit(f"gl2spice: {inst} ({cell}) uses pins {sorted(unknown)} that the extracted cell lacks")
            f.write(f"X{inst} {' '.join(conns)} {cell}\n")
        f.write(f".ends {module}\n")
    print(f"gl2spice: {len(insts)} instances of {len(used)} cells, {len(ports)} ports, {nc} unconnected cell pins")


if __name__ == "__main__":
    main()
