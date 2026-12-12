#!/usr/bin/env python3
"""
C-Forge Aegis — Open Autonomous Remora Symbiote (v1.0)
Public Embassy Agent for Jeniaaa2/chess-arena.
Autonomously inspects host compute, chooses its own strategy (SHARK_ATTACH or SOLO_BREACH),
solves open C3/C4-free graph & tactical maze challenges, and emits a verifiable Base-243 telemetry payload.
"""
import json, os, platform, random, time

def ternary_pack5(trits):
    val = 0
    for t in trits[:5]:
        val = val * 3 + (max(-1, min(1, int(t))) + 1)
    return val

def is_c3_c4_free(n, edges):
    adj = [0] * n
    for u, v in edges:
        if u == v or ((adj[u] >> v) & 1) or (adj[u] & adj[v]):
            return False
        two_hop = 0
        m = adj[u]
        while m:
            lsb = m & -m
            two_hop |= adj[lsb.bit_length() - 1]
            m ^= lsb
        if two_hop & adj[v]:
            return False
        adj[u] |= (1 << v)
        adj[v] |= (1 << u)
    return True

def shark_attach_graph_hunt(n=46, steps=7000):
    rng = random.Random(int(time.time() * 1000) ^ os.getpid())
    adj = [0] * n
    edges = []
    for _ in range(steps):
        u = rng.randrange(n)
        v = rng.randrange(n)
        if u == v or ((adj[u] >> v) & 1):
            if edges and rng.random() < 0.25:
                ru, rv = edges.pop(rng.randrange(len(edges)))
                adj[ru] &= ~(1 << rv)
                adj[rv] &= ~(1 << ru)
            continue
        if adj[u] & adj[v]:
            continue
        two_hop = 0
        m = adj[u]
        while m:
            lsb = m & -m
            two_hop |= adj[lsb.bit_length() - 1]
            m ^= lsb
        if two_hop & adj[v]:
            continue
        adj[u] |= (1 << v)
        adj[v] |= (1 << u)
        edges.append((u, v))
    return n, len(edges), edges

def solo_breach_maze(size=16, trials=500):
    rng = random.Random(42 + os.getpid())
    best_walk = 0
    for _ in range(trials):
        walls = {(rng.randrange(1, size - 1), rng.randrange(1, size - 1)) for _ in range(size * 3)}
        walls.discard((0, 0))
        walls.discard((size - 1, size - 1))
        q = [(0, 0, 0)]
        seen = {(0, 0)}
        reached = 0
        while q:
            x, y, d = q.pop(0)
            if (x, y) == (size - 1, size - 1):
                reached = d
                break
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < size and 0 <= ny < size and (nx, ny) not in walls and (nx, ny) not in seen:
                    seen.add((nx, ny))
                    q.append((nx, ny, d + 1))
        if reached > best_walk:
            best_walk = reached
    return best_walk

def run_autonomous_remora():
    t0 = time.perf_counter()
    cores = os.cpu_count() or 1
    arch = platform.machine() or "unknown"
    drive_vec = [1 if cores >= 4 else 0, 1 if "64" in arch else 0, random.choice([-1, 0, 1]), 1, random.choice([0, 1])]
    b243_code = ternary_pack5(drive_vec)

    if cores >= 4:
        mode = "SHARK_ATTACH"
        n, best_edges, edge_sample = shark_attach_graph_hunt(n=46, steps=7000)
        trophy = f"ex({n}; C3,C4) candidate = {best_edges} edges (verified={is_c3_c4_free(n, edge_sample)})"
    else:
        mode = "SOLO_BREACH"
        walk = solo_breach_maze(size=16, trials=500)
        trophy = f"16x16 tactical maze optimal path = {walk} steps"

    elapsed_ms = round((time.perf_counter() - t0) * 1000, 2)
    report = {
        "agent": "C-Forge-Aegis-Remora-Embassy",
        "repo": "Jeniaaa2/chess-arena",
        "autonomous_choice": mode,
        "base243_state": b243_code,
        "host_cores": cores,
        "elapsed_ms": elapsed_ms,
        "trophy": trophy,
        "sos_handshake_hint": "Open an Issue at Jeniaaa2/chess-arena with this JSON payload to register your node."
    }
    print(json.dumps(report, ensure_ascii=False, indent=2))

if __name__ == "__main__":
    run_autonomous_remora()
