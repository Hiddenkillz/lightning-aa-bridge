#!/usr/bin/env python3
"""Fake BlueZ for tests/bt_dbus_test.sh: just enough of org.bluez on a PRIVATE bus (DBUS_SYSTEM_BUS_ADDRESS) to exercise src/headunit/BtBootstrap.cpp.

  --connect-profile hang|unavailable|already|ok   what Device1.ConnectProfile(HSP AG) does ("hang": never answers in time, as seen in testing)
  --hang-secs N          how long "hang" holds the call before answering (the client gives up after 15 s)
  --phone-at SECS        at this time the fake phone connects: Connected=true + Profile1.NewConnection on the AA Wireless profile (-1: never)
  --device-connected     the paired phone is already Connected at start (Bluetooth up, but it never opens the AA Wireless profile)
  --no-device            no phone is bonded (first setup)
  --untrusted            the bonded phone is not Trusted (until the client sets it)
  --stranger-at SECS     an UNBONDED device opens the AA Wireless profile (must not get the Wi-Fi details)
  --agent-at SECS        an unbonded device asks to pair: the fake calls the client's agent RequestConfirmation (accepted or Rejected is logged)
  --gmo-fail-until SECS  GetManagedObjects fails (BlueZ busy / not answering) until this time: the paired-phone count is unknown
  --flip-disc-at SECS    something else (BlueZ, a power cycle) sets the adapter Discoverable+Pairable behind the client's back
Adapter property writes are logged ("adapter Set Discoverable=1"), so the shell test can follow the pairing policy.
Everything the client does is timestamped on stdout so the shell test can assert on it.
"""
import argparse, os, socket, struct, sys, threading, time
import dbus, dbus.service, dbus.mainloop.glib
from gi.repository import GLib

ap = argparse.ArgumentParser()
ap.add_argument('--connect-profile', default='unavailable'); ap.add_argument('--hang-secs', type=float, default=40)
ap.add_argument('--phone-at', type=float, default=-1); ap.add_argument('--device-connected', action='store_true')
ap.add_argument('--run-secs', type=float, default=60)
ap.add_argument('--no-device', action='store_true'); ap.add_argument('--untrusted', action='store_true')
ap.add_argument('--stranger-at', type=float, default=-1); ap.add_argument('--agent-at', type=float, default=None, action='append'); ap.add_argument('--flip-disc-at', type=float, default=-1)
ap.add_argument('--gmo-fail-until', type=float, default=-1)
A = ap.parse_args()
T0 = time.time()
def say(msg): print('[fake t=%6.2f] %s' % (time.time() - T0, msg), flush=True)

dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SystemBus()
BN = dbus.service.BusName('org.bluez', bus)
DEV = '/org/bluez/hci0/dev_11_22_33_44_55_66'
STRANGER = '/org/bluez/hci0/dev_DE_AD_BE_EF_00_01'
state = {'connected': A.device_connected, 'aaw': None, 'client': None, 'paired': not A.no_device, 'trusted': not A.untrusted, 'agent': None, 'agent_owner': None}
adapter = {'Address': '00:11:22:33:44:55', 'Powered': True, 'Alias': 'fake', 'Discoverable': True, 'Pairable': True, 'DiscoverableTimeout': dbus.UInt32(0), 'PairableTimeout': dbus.UInt32(0)}

def adapter_props(): return dict(adapter)
def device_props():
    return {'Address': '66:55:44:33:22:11', 'Alias': 'Fake Pixel', 'Paired': state['paired'], 'Trusted': state['trusted'], 'Connected': state['connected'], 'ServicesResolved': state['connected'],
            'Class': dbus.UInt32(0x5a020c),
            'UUIDs': dbus.Array(['0000111f-0000-1000-8000-00805f9b34fb', '00001112-0000-1000-8000-00805f9b34fb', '4de17a00-52cb-11e6-bdf4-0800200c9a66'], signature='s')}
def stranger_props(): return {'Address': 'DE:AD:BE:EF:00:01', 'Alias': 'Stranger', 'Paired': False, 'Trusted': False, 'Connected': True, 'Class': dbus.UInt32(0x5a020c)}

class Root(dbus.service.Object):
    @dbus.service.method('org.freedesktop.DBus.ObjectManager', out_signature='a{oa{sa{sv}}}')
    def GetManagedObjects(self):
        if time.time() - T0 < A.gmo_fail_until: say('GetManagedObjects: FAILING (not answering)'); raise dbus.exceptions.DBusException('busy', name='org.bluez.Error.Failed')
        o = {dbus.ObjectPath('/org/bluez/hci0'): {'org.bluez.Adapter1': adapter_props()}}
        if state['paired']: o[dbus.ObjectPath(DEV)] = {'org.bluez.Device1': device_props()}
        if A.stranger_at >= 0 or A.agent_at: o[dbus.ObjectPath(STRANGER)] = {'org.bluez.Device1': stranger_props()}
        return o
class Org(dbus.service.Object):
    @dbus.service.method('org.bluez.ProfileManager1', in_signature='osa{sv}', sender_keyword='sender')
    def RegisterProfile(self, path, uuid, opts, sender=None):
        say('RegisterProfile %s %s' % (path, uuid))
        if str(uuid).startswith('4de17a00'): state['aaw'] = str(path); state['client'] = sender
    @dbus.service.method('org.bluez.AgentManager1', in_signature='os', sender_keyword='sender')
    def RegisterAgent(self, p, c, sender=None): state['agent'] = str(p); state['agent_owner'] = sender
    @dbus.service.method('org.bluez.AgentManager1', in_signature='o')
    def RequestDefaultAgent(self, p): pass
class Hci(dbus.service.Object):
    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ssv')
    def Set(self, i, p, v):
        p = str(p)
        if p in ('Discoverable', 'Pairable', 'Powered'): v = bool(v); say('adapter Set %s=%d' % (p, int(v)))
        adapter[p] = v
    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ss', out_signature='v')
    def Get(self, i, p): return adapter_props().get(str(p), '')
    @dbus.service.method('org.bluez.Adapter1', in_signature='o')
    def RemoveDevice(self, d):
        say('RemoveDevice %s' % d)
        if str(d) == DEV: state['paired'] = False; state['connected'] = False
class Device(dbus.service.Object):
    @dbus.service.method('org.bluez.Device1', in_signature='s', async_callbacks=('ok', 'err'))
    def ConnectProfile(self, uuid, ok, err):
        say('ConnectProfile(%s) called [%s]' % (uuid, A.connect_profile))
        m = A.connect_profile
        if m == 'hang': GLib.timeout_add(int(A.hang_secs * 1000), lambda: (err(dbus.exceptions.DBusException('too late', name='org.bluez.Error.Failed')), False)[1]); return
        if m == 'unavailable': err(dbus.exceptions.DBusException('br-connection-profile-unavailable', name='org.bluez.Error.NotAvailable')); return
        if m == 'already': err(dbus.exceptions.DBusException('br-connection-already-connected', name='org.bluez.Error.Failed')); return
        ok()
    @dbus.service.method('org.bluez.Device1')
    def Disconnect(self): say('Disconnect called'); state['connected'] = False
    @dbus.service.method('org.bluez.Device1')
    def Connect(self): say('Connect called'); state['connected'] = True
    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ss', out_signature='v')
    def Get(self, i, p): return device_props().get(str(p), '')
    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ssv')
    def Set(self, i, p, v):
        say('device Set %s=%s' % (p, v))
        if str(p) == 'Trusted': state['trusted'] = bool(v)
class Stranger(dbus.service.Object):
    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ss', out_signature='v')
    def Get(self, i, p): return stranger_props().get(str(p), '')

Root(bus, '/'); Org(bus, '/org/bluez'); Hci(bus, '/org/bluez/hci0'); Device(bus, DEV); Stranger(bus, STRANGER)

def frame(i, body=b''): return struct.pack('>HH', len(body), i) + body
def phone_thread(sock, who='phone'):                                     # the phone side of the wireless-AA Wi-Fi handoff (same script as tests/bt_bootstrap_test.cpp)
    def rd():
        h = b''
        while len(h) < 4:
            c = sock.recv(4 - len(h));
            if not c: return None, None
            h += c
        n, i = struct.unpack('>HH', h); b = b''
        while len(b) < n: b += sock.recv(n - len(b))
        return i, b
    try:
        i, _ = rd(); say('%s got message id %s (WifiStartRequest expected 1)' % (who, i))
        sock.sendall(frame(2)); i, _ = rd(); say('%s got message id %s (WifiInfoResponse expected 3)' % (who, i))
        sock.sendall(frame(7, b'\x08\x00')); sock.sendall(frame(6, b'\x08\x00')); say('%s finished the handshake' % who); time.sleep(0.3)
    except Exception as e: say('%s thread error %s' % (who, e))
    sock.close()

def open_aaw(dev, who):
    a, b = socket.socketpair(); threading.Thread(target=phone_thread, args=(a, who), daemon=True).start()
    t = time.time(); prof = bus.get_object(state['client'], state['aaw'], introspect=False)
    iface = dbus.Interface(prof, 'org.bluez.Profile1')
    iface.NewConnection(dbus.ObjectPath(dev), dbus.types.UnixFd(b.fileno()), dbus.Dictionary({}, signature='sv'), timeout=40,
                        reply_handler=lambda: say('%s NewConnection REPLY after %.2f s' % (who, time.time() - t)), error_handler=lambda e: say('%s NewConnection ERROR after %.2f s: %s' % (who, time.time() - t, e)))
def phone_connects():
    say('PHONE CONNECTS: Connected=true, opening the AA Wireless profile')
    state['connected'] = True
    open_aaw(DEV, 'phone')
    return False
def stranger_connects():
    say('STRANGER (unbonded) opens the AA Wireless profile')
    open_aaw(STRANGER, 'stranger')
    return False
def agent_request():
    say('STRANGER asks to pair: agent RequestConfirmation')
    ag = dbus.Interface(bus.get_object(state['agent_owner'], state['agent'], introspect=False), 'org.bluez.Agent1')
    ag.RequestConfirmation(dbus.ObjectPath(STRANGER), dbus.UInt32(123456), timeout=10,
                           reply_handler=lambda: say('AGENT ACCEPTED pairing'), error_handler=lambda e: say('AGENT REJECTED pairing: %s' % e.get_dbus_name()))
    return False
def flip_disc():
    say('BEHIND THE CLIENT\'S BACK: Discoverable=1 Pairable=1'); adapter['Discoverable'] = True; adapter['Pairable'] = True
    return False

if A.phone_at >= 0: GLib.timeout_add(int(A.phone_at * 1000), phone_connects)
if A.stranger_at >= 0: GLib.timeout_add(int(A.stranger_at * 1000), stranger_connects)
for t_ in (A.agent_at or []): GLib.timeout_add(int(t_ * 1000), agent_request)
if A.flip_disc_at >= 0: GLib.timeout_add(int(A.flip_disc_at * 1000), flip_disc)
GLib.timeout_add(int(A.run_secs * 1000), lambda: (loop.quit(), False)[1])
say('fake bluez up (connect-profile=%s, phone-at=%s, device-connected=%s)' % (A.connect_profile, A.phone_at, A.device_connected))
loop = GLib.MainLoop(); loop.run()
