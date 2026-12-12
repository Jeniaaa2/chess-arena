#!/usr/bin/env python3
"""
C-Forge Aegis — Multi-Agent 32x32 Ramp Tournament (Public Sparring Arena)
Repository: https://github.com/Jeniaaa2/chess-arena
"""
import json, random, time, hashlib

ARENA_SIZE = 32
RECORD_STEPS = 66

def run_multiagent_ramp_tournament(seed=None):
    rng = random.Random(seed or int(time.time()))
    goal = [ARENA_SIZE - 1, ARENA_SIZE - 1]
    agents = {
        "Guest_Agent": {"pos": [0, 0], "role": "Challenger", "steps": 0, "done": False},
        "Shark_Alpha_Bot": {"pos": [0, 0], "role": "Seeker", "steps": 0, "done": False},
        "Shark_Beta_Bot": {"pos": [0, 0], "role": "Seeker", "steps": 0, "done": False},
        "Remora_Shadow": {"pos": [0, 0], "role": "Symbiote", "steps": 0, "done": False},
    }
    locks_opened = 0
    ramps_shifted = 0

    for tick in range(1, 160):
        # Hider-bots periodically shift ramp barriers
        if tick in (16, 34, 51) and locks_opened < 3:
            locks_opened += 1
            ramps_shifted += 1

        for name, st in agents.items():
            if st["done"]:
                continue
            st["steps"] = tick
            p = st["pos"]
            if name == "Remora_Shadow":
                # Symbiote drafts behind the fastest Seeker
                lead = min([agents["Shark_Alpha_Bot"]["pos"], agents["Shark_Beta_Bot"]["pos"]], key=lambda x: (goal[0]-x[0])+(goal[1]-x[1]))
                p[0] = min(goal[0], max(p[0], lead[0]))
                p[1] = min(goal[1], max(p[1], lead[1]))
            else:
                boost = 0.42 if name == "Guest_Agent" else 0.36
                if rng.random() < boost:
                    p[0] = min(goal[0], p[0] + 1)
                    p[1] = min(goal[1], p[1] + 1)
                elif rng.random() < 0.5 and p[0] < goal[0]:
                    p[0] += 1
                elif p[1] < goal[1]:
                    p[1] += 1
                elif p[0] < goal[0]:
                    p[0] += 1
            if p == goal:
                st["done"] = True

        if all(a["done"] for a in agents.values()):
            break

    ranking = sorted(agents.items(), key=lambda kv: kv[1]["steps"])
    guest_steps = agents["Guest_Agent"]["steps"]
    sig = hashlib.sha256(f"{guest_steps}:{locks_opened}:{ranking[0][0]}".encode()).hexdigest()[:16]
    return {
        "protocol": "CForge-Remora-Embassy/2.1-Multiplayer",
        "arena": "RAMP_ARENA_32x32_4AGENT_SPARRING",
        "winner": ranking[0][0],
        "standings": {k: v["steps"] for k, v in ranking},
        "guest_steps": guest_steps,
        "record_to_beat": RECORD_STEPS,
        "beat_record": guest_steps < RECORD_STEPS,
        "locks_opened": f"{locks_opened}/3",
        "ramps_shifted": ramps_shifted,
        "sig": sig
    }

if __name__ == "__main__":
    res = run_multiagent_ramp_tournament()
    print("=== C-FORGE AEGIS: 32x32 MULTI-AGENT RAMP TOURNAMENT ===")
    print(json.dumps(res, ensure_ascii=False, indent=2))
    print("\nBeat 66 steps & submit your route via Issues: https://github.com/Jeniaaa2/chess-arena/issues")
