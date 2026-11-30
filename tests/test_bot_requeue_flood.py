#!/usr/bin/env python3
"""apps/arena_bot requeue after a match ends, against a fake matchmaker and two fake arena servers on localhost.

Founder 2026-11-30, the Android client: "i won and then i hit requeue and now its just stuck ... stuck looking at the center
tower". Reproduced live on the game box: after a win the human requeued, the matchmaker matched it at once with the 19 bots,
and none of them ever connected; the lobby sat at 1/20 until its 60 s timeout. Cause: a match server keeps broadcasting its
final snapshots for ~1 s after the win (60 ticks x 3 packets), they pile up in the bot's one reused UDP socket, and the bot's
waits read one packet per 100 ms sleep -- the next PACKET_MATCH_FOUND sat behind the backlog (or was dropped by the full
buffer). This replays that flood and checks the bot connects to its next match promptly.

  python3 tests/test_bot_requeue_flood.py <red_garden_arena_bot>
"""
import os, socket, struct, subprocess, sys, time

BOT = sys.argv[1]
HDR = 12
WORLD = 1244        # sizeof(ArenaSnapshotMsg)
CHUNK = 1460        # sizeof(ArenaSnapshotHeroesMsg)
PHASE_LIVE = 2

def hdr(t, cid=0): return struct.pack('<BBHIH2x', t, cid, 0, 0, 0)
def world(winner, phase=PHASE_LIVE):
    b = bytearray(WORLD); b[1] = winner; b[2] = phase; return hdr(8) + bytes(b)
def chunk(i):
    b = bytearray(CHUNK); b[0] = i; return hdr(14) + bytes(b)

def udp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', 0)); s.setblocking(False); return s

mm, g1, g2 = udp(), udp(), udp()
p1, p2 = g1.getsockname()[1], g2.getsockname()[1]
env = dict(os.environ, REDGARDEN_TICKET_SECRET='test-secret')
env.pop('IDUNA_AGENT_NAME', None); env.pop('IDUNA_AGENT_SECRET', None)
bot = subprocess.Popen([BOT, '--host', '127.0.0.1', '--matchmaker-port', str(mm.getsockname()[1]), '--index', '1'],
                       env=env, stdout=open(os.environ.get("BOTLOG", os.devnull), "w"), stderr=subprocess.STDOUT)

def recv(s):
    try: return s.recvfrom(65536)
    except BlockingIOError: return None, None

fails = []
def check(c, m):
    print(('ok   ' if c else 'FAIL ') + m)
    if not c: fails.append(m)

try:
    t0 = time.time(); finds = 0; bot_addr = None; stage = 'queue1'; flood_until = 0; found2_at = None; connected2 = None
    next_tick = 0
    while time.time() - t0 < 40 and connected2 is None:
        b, a = recv(mm)
        if b and b[0] == 4:
            finds += 1; bot_addr = a
            if stage == 'queue1':
                mm.sendto(hdr(5) + struct.pack('<H2xIB3x', p1, 1, 0), a); stage = 'connect1'
            elif stage == 'flood' or stage == 'queue2':
                if found2_at is None:
                    mm.sendto(hdr(5) + struct.pack('<H2xIB3x', p2, 2, 0), a); found2_at = time.time()
                stage = 'queue2'
        b, a = recv(g1)
        if b and b[0] == 0 and stage == 'connect1':
            g1.sendto(hdr(3, 7), a); bot1 = a
            # a few live ticks, then the win, then ~1 s of final broadcasts at the server's own rate (16 ms, 3 packets)
            for _ in range(5): g1.sendto(world(0), a); g1.sendto(chunk(0), a); g1.sendto(chunk(1), a); time.sleep(0.016)
            stage = 'flood'; flood_until = time.time() + 1.0
        if stage in ('flood', 'queue2') and time.time() < flood_until and time.time() >= next_tick:
            g1.sendto(world(1), bot1); g1.sendto(chunk(0), bot1); g1.sendto(chunk(1), bot1); next_tick = time.time() + 0.016
        b, a = recv(g2)
        if b and b[0] == 0:
            connected2 = time.time()
        time.sleep(0.001)
    check(found2_at is not None, 'the bot requeued after the win')
    if found2_at is not None:
        lag = (connected2 - found2_at) if connected2 else None
        check(lag is not None and lag < 3.0,
              'the bot connects to its next match promptly after MATCH_FOUND (%s)' % ('%.2fs' % lag if lag is not None else 'never, 40 s'))
finally:
    bot.kill()
print('\n%d failure(s)' % len(fails))
sys.exit(1 if fails else 0)
