#!/usr/bin/env python3
"""Integration test for BtBootstrap against a fake BlueZ. Run on the build host (needs dbus-daemon, python3-dbus, qemu-aarch64-static and the ARM sysroot).

  tests/bt_dbus_test.py <scenario|all> <path to bt-dbus-test (aarch64)> <sysroot>
Scenarios:
  hang     ConnectProfile hangs (seen in testing) and the phone connects 4 s into the hang: our NewConnection reply must still be prompt and the Wi-Fi handoff must complete.
  normal   ConnectProfile fails at once, phone connects: handoff completes.
  bounce   phone is Bluetooth-connected but never opens the AA Wireless profile: the link is bounced (Disconnect, then Connect) a few times, capped at 4.
Pairing policy of the phone radio (see BtBootstrap.h):
  closed     a phone is bonded: radio hidden + not pairable, a stranger's pairing is rejected and its AA Wireless connection gets no Wi-Fi details,
             nudges still go out, and the bonded phone still connects and completes the hand-off
  firstpair  no phone bonded: visible + pairable, pairing accepted
  window     "Pair a phone": rejected before, accepted inside the window, rejected after it (window shortened by AA_BT_PAIR_WINDOW_S)
  reset      Reset Bluetooth: bonds removed, visible + pairable, and it stays so (no phone left)
  forget     forgetting the only phone opens the window, and the radio stays visible
  untrusted  a bonded phone that is not Trusted yet (first pairing) is marked Trusted and gets the Wi-Fi details
  heal       something makes the hidden radio discoverable behind our back: it is hidden again, never re-opened
  unknown    no phone bonded, but BlueZ does not answer the paired-phone count at first: pairing is NOT opened (radio left as it is, a pairing
             request is rejected) until a later tick counts zero phones; then visible + pairable and pairing accepted
"""
import os, re, subprocess, sys, time, tempfile, signal
HERE = os.path.dirname(os.path.abspath(__file__))
QEMU = 'qemu-aarch64-static'

def run(scn, binpath, sysroot):
    cfg = {
        'hang':   dict(fake=['--connect-profile', 'hang', '--hang-secs', '40', '--phone-at', '12'], secs=34, env={}),
        'normal': dict(fake=['--connect-profile', 'unavailable', '--phone-at', '6'], secs=18, env={}),
        'bounce': dict(fake=['--connect-profile', 'already', '--device-connected'], secs=30, env={'AA_BT_NUDGE_S': '1'}),
        'release': dict(fake=['--connect-profile', 'already', '--device-connected'], secs=24, env={'AA_BT_NUDGE_S': '1', 'AA_TEST_RELEASE': '1', 'AA_TEST_PHONE_ACTIVE': '1'}),
        'norelease': dict(fake=['--connect-profile', 'already', '--device-connected'], secs=20, env={'AA_BT_NUDGE_S': '1', 'AA_TEST_PHONE_ACTIVE': '1'}),
        'hfp':      dict(fake=['--connect-profile', 'ok', '--phone-at', '6'], secs=18, env={'AA_BT_NUDGE_S': '2', 'AA_TEST_PHONE_PROFILE': 'hfp'}),
        'hfpfallback': dict(fake=['--connect-profile', 'unavailable'], secs=12, env={'AA_BT_NUDGE_S': '1', 'AA_TEST_PHONE_PROFILE': 'hfp'}),
        'hfkeeper': dict(fake=['--connect-profile', 'ok', '--device-connected'], secs=14, env={'AA_BT_NUDGE_S': '1', 'AA_TEST_PHONE_PROFILE': 'hfp', 'AA_TEST_PHONE_ACTIVE': '1', 'AA_TEST_HF_MISSING': '1', 'AA_TEST_HF_KEEP_S': '3'}),
        'hsp':      dict(fake=['--connect-profile', 'ok'], secs=8, env={'AA_BT_NUDGE_S': '1'}),
        'closed':   dict(fake=['--connect-profile', 'unavailable', '--agent-at', '4', '--stranger-at', '6', '--phone-at', '10'], secs=16, env={'AA_BT_NUDGE_S': '2'}),
        'firstpair': dict(fake=['--no-device', '--agent-at', '3'], secs=8, env={'AA_BT_NUDGE_S': '1'}),
        'window':   dict(fake=['--connect-profile', 'unavailable', '--agent-at', '2.5', '--agent-at', '7', '--agent-at', '15'], secs=17,
                         env={'AA_BT_NUDGE_S': '1', 'AA_TEST_PAIR_AT': '4', 'AA_BT_PAIR_WINDOW_S': '6'}),
        'reset':    dict(fake=['--connect-profile', 'unavailable'], secs=12, env={'AA_BT_NUDGE_S': '1', 'AA_TEST_RESET_AT': '3', 'AA_BT_PAIR_WINDOW_S': '4'}),
        'forget':   dict(fake=['--connect-profile', 'unavailable'], secs=12, env={'AA_BT_NUDGE_S': '1', 'AA_TEST_FORGET_AT': '3', 'AA_BT_PAIR_WINDOW_S': '4'}),
        'untrusted': dict(fake=['--untrusted', '--connect-profile', 'unavailable', '--phone-at', '5'], secs=11, env={'AA_BT_NUDGE_S': '30'}),
        'unknown':  dict(fake=['--no-device', '--gmo-fail-until', '5', '--agent-at', '3.5', '--agent-at', '8.5'], secs=10, env={'AA_BT_NUDGE_S': '1'}),
        'heal':     dict(fake=['--connect-profile', 'unavailable', '--flip-disc-at', '5'], secs=10, env={'AA_BT_NUDGE_S': '1'}),
    }[scn]
    d = tempfile.mkdtemp(prefix='btt-')
    bus = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address'], stdout=subprocess.PIPE, text=True)
    addr = bus.stdout.readline().strip()
    env = dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=addr, DBUS_SESSION_BUS_ADDRESS=addr, AA_BT_NO_AP_WAIT='1', AA_BT_NO_BTMGMT='1', **cfg['env'])
    fake = subprocess.Popen([sys.executable, os.path.join(HERE, 'fake_bluez.py'), '--run-secs', str(cfg['secs'] + 8)] + cfg['fake'], env=env, stdout=open(d + '/fake.log', 'w'), stderr=subprocess.STDOUT)
    time.sleep(1.5)
    out = open(d + '/bt.log', 'w')
    cmd = [binpath, str(cfg['secs'])] if sysroot == '-' else [QEMU, '-L', sysroot, binpath, str(cfg['secs'])]   # sysroot '-': a native build of bt-dbus-test
    app = subprocess.Popen(cmd, env=env, stdout=out, stderr=subprocess.STDOUT)
    try: app.wait(timeout=cfg['secs'] + 60)
    except subprocess.TimeoutExpired: app.kill()
    time.sleep(0.5)
    for p in (fake, bus):
        p.send_signal(signal.SIGTERM)
        try: p.wait(timeout=5)
        except Exception: p.kill()
    return open(d + '/fake.log').read(), open(d + '/bt.log', errors='replace').read(), d

def check(name, cond, detail=''):
    print(('  ok   ' if cond else '  FAIL ') + name + (('  [' + detail + ']') if detail and not cond else '')); return bool(cond)

def main():
    which, binpath, sysroot = sys.argv[1], sys.argv[2], sys.argv[3]
    scns = ['hang', 'normal', 'bounce', 'release', 'norelease', 'hfp', 'hfpfallback', 'hfkeeper', 'hsp', 'closed', 'firstpair', 'window', 'reset', 'forget', 'untrusted', 'heal', 'unknown'] if which == 'all' else [which]
    bad = 0
    for s in scns:
        print('== scenario', s)
        fake, bt, d = run(s, binpath, sysroot)
        ok = check('client started and stopped cleanly', 'stopped cleanly' in bt, bt[-300:])
        if s in ('hang', 'normal'):
            m = re.search(r'NewConnection REPLY after ([\d.]+) s', fake)
            ok &= check('phone connection answered promptly (reply < 2 s)', bool(m) and float(m.group(1)) < 2.0, m.group(0) if m else 'no reply seen')
            ok &= check('Wi-Fi handoff completed (wireless bootstrap COMPLETE)', 'wireless bootstrap COMPLETE' in bt)
            ok &= check('fake phone finished the handshake', 'phone finished the handshake' in fake)
        if s == 'hang':
            ok &= check('the hanging ConnectProfile was reported as failed (client timeout)', re.search(r'ConnectProfile failed', bt) is not None)
            n = len(re.findall(r'ConnectProfile\(', fake))
            ok &= check('no pile-up of nudges while one is in flight (<= 2 calls in 34 s)', n <= 2, 'calls=%d' % n)
        if s == 'bounce':
            dis = len(re.findall(r'Disconnect called', fake)); con = len(re.findall(r'Connect called', fake))
            ok &= check('phone with no AA session is bounced (Disconnect + Connect seen)', dis >= 1 and con >= 1, 'disconnect=%d connect=%d' % (dis, con))
            ok &= check('bounces are capped at 4', dis <= 4, 'disconnect=%d' % dis)
        if s == 'release':
            dis = len(re.findall(r'Disconnect called', fake)); con = len(re.findall(r'Connect called', fake))
            ok &= check('phone with an active AA session is released after the delay (Disconnect seen, not bounced)', dis >= 1 and con == 0, 'disconnect=%d connect=%d' % (dis, con))
            ok &= check('release log line present', 'release: Android Auto runs over Wi-Fi' in bt)
            ok &= check('release is capped (<= 8)', dis <= 8, 'disconnect=%d' % dis)
        if s == 'norelease':
            dis = len(re.findall(r'Disconnect called', fake))
            ok &= check('with bt_release_phone off the phone link is left alone while an AA session is up', dis == 0, 'disconnect=%d' % dis)
        if s == 'hfp':
            ok &= check('phone woken over the HANDS-FREE profile (111f), never the headset one', 'ConnectProfile(0000111f' in fake and 'ConnectProfile(00001112' not in fake)
            ok &= check('Wi-Fi handoff still completes', 'wireless bootstrap COMPLETE' in bt)
        if s == 'hfpfallback':
            ok &= check('hands-free connect refused -> falls back to the headset profile', 'ConnectProfile(0000111f' in fake and 'ConnectProfile(00001112' in fake and 'waking it over the headset profile' in bt)
        if s == 'hfkeeper':
            n = len(re.findall(r'hands-free link missing while the session runs', bt))
            ok &= check('session up without a hands-free link -> the keeper connects hands-free (repeats)', n >= 2 and 'ConnectProfile(0000111f' in fake, 'keeper=%d' % n)
            ok &= check('no headset nudges while the session runs', 'ConnectProfile(00001112' not in fake)
        if s == 'hsp':
            ok &= check('default (no call path): headset wake-up as before', 'ConnectProfile(00001112' in fake and 'ConnectProfile(0000111f' not in fake)
        disc = re.findall(r'adapter Set Discoverable=(\d)', fake); pair = re.findall(r'adapter Set Pairable=(\d)', fake); agent = re.findall(r'AGENT (ACCEPTED|REJECTED)', fake)
        if s in ('hang', 'normal', 'bounce', 'hsp', 'closed', 'heal'):
            ok &= check('a phone is bonded: phone radio hidden and not pairable, never made visible', disc and disc[-1] == '0' and '1' not in disc and pair and pair[-1] == '0' and '1' not in pair, 'disc=%s pair=%s' % (disc, pair))
        if s == 'closed':
            ok &= check('stranger pairing rejected by the agent', agent == ['REJECTED'], str(agent))
            ok &= check('stranger on the AA Wireless profile gets NO Wi-Fi details', 'Wi-Fi details NOT sent to /org/bluez/hci0/dev_DE_AD_BE_EF_00_01' in bt and 'stranger got message id 3' not in fake)
            ok &= check('nudges still go out to the bonded phone while hidden', 'ConnectProfile(' in fake)
            ok &= check('the bonded phone connects and completes the Wi-Fi hand-off while hidden', 'phone finished the handshake' in fake and 'wireless bootstrap COMPLETE' in bt)
            ok &= check('log line for the closed radio', 'HIDDEN and not pairable' in bt and 'pairing is closed' in bt)
        if s == 'firstpair':
            ok &= check('no phone bonded: visible and pairable', disc and disc[-1] == '1' and '0' not in disc and pair and pair[-1] == '1', 'disc=%s pair=%s' % (disc, pair))
            ok &= check('pairing accepted', agent == ['ACCEPTED'], str(agent)); ok &= check('log line', 'VISIBLE and pairable (no phone paired yet)' in bt)
        if s == 'window':
            ok &= check('pairing rejected before the window, accepted inside, rejected after', agent == ['REJECTED', 'ACCEPTED', 'REJECTED'], str(agent))
            ok &= check('radio hidden -> visible -> hidden', ''.join(disc) == '010' and ''.join(pair) == '010', 'disc=%s pair=%s' % (disc, pair))
            ok &= check('window log lines', 'pairing window OPEN' in bt and 'pairing window closed' in bt)
        if s in ('reset', 'forget'):
            ok &= check('bond removed', 'RemoveDevice /org/bluez/hci0/dev_11_22_33_44_55_66' in fake)
            ok &= check('hidden before, visible after, and it stays visible (no phone left)', disc and disc[0] == '0' and disc[-1] == '1' and pair[-1] == '1', 'disc=%s pair=%s' % (disc, pair))
            ok &= check('pairing window opened', 'pairing window OPEN' in bt and ('Reset Bluetooth' in bt if s == 'reset' else 'the last phone was forgotten' in bt))
        if s == 'untrusted':
            ok &= check('bonded, not yet Trusted phone is marked Trusted before the hand-off', 'marking it Trusted before the Wi-Fi hand-off' in bt and 'device Set Trusted=1' in fake)
            ok &= check('and completes the hand-off', 'wireless bootstrap COMPLETE' in bt and 'phone finished the handshake' in fake)
        if s == 'unknown':
            sets = [(float(t), p, v) for t, p, v in re.findall(r'\[fake t=\s*([\d.]+)\] adapter Set (Discoverable|Pairable)=(\d)', fake)]
            ok &= check('count unknown: the radio is left as it is (no visibility change before BlueZ answers)', sets and all(t >= 5.0 for t, _, _ in sets), str(sets))
            ok &= check('count unknown: pairing request rejected', agent[:1] == ['REJECTED'], str(agent))
            ok &= check('log line for the unknown count', 'did not answer the paired-phone count; pairing NOT opened' in bt)
            ok &= check('then zero phones counted: visible + pairable, pairing accepted', disc and disc[-1] == '1' and '0' not in disc and pair and pair[-1] == '1' and agent == ['REJECTED', 'ACCEPTED'],
                        'disc=%s pair=%s agent=%s' % (disc, pair, agent))
        if s == 'heal':
            after = fake.split("BEHIND THE CLIENT'S BACK")[-1] if "BEHIND THE CLIENT'S BACK" in fake else ''
            ok &= check('flipped visible behind our back -> hidden again', 'adapter Set Discoverable=0' in after and 'adapter Set Pairable=0' in after and 'had drifted' in bt)
        if not ok: bad += 1; print('---- fake log tail:\n' + fake[-1500:] + '\n---- client log tail:\n' + bt[-1800:])
        print('   logs:', d)
    print('ALL PASSED' if not bad else '%d SCENARIO(S) FAILED' % bad)
    return 1 if bad else 0

if __name__ == '__main__': sys.exit(main())
