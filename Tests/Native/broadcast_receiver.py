"""The LAN lobby's broadcast receiver on a machine with two networks (batch
53c), in private network namespaces (lan_net.py):

    broadcast_receiver.py EXE       (native_broadcast_receiver_test)

A lobby on 10.77.0.1 hears what is sent to everybody on that network, and
nothing of the other network's or of the machine's other addresses: macOS's
receiver, a socket on the wildcard address with a filter of its own, which runs
on Linux for this, and Linux's, which the kernel filters. The interface is the
one of the moment the receiver was opened. Exit 0, 1 (a check failed), 77 (no
namespaces).
"""
import os
import socket
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lan_net import CLONE_NEWNET, Net, _call, enter, ip, run  # noqa: E402

PORT = 8086
failures = 0


def check(got, wanted, what):
    global failures
    ok = got == wanted
    print('broadcast_receiver: %s%s' % (what, ': ok' if ok else ': FAIL: %r, not %r' % (got, wanted)), flush=True)
    failures += not ok


class Receiver:
    def __init__(self, host, exe, kind, address):
        self.process = subprocess.Popen([exe, kind, address, str(PORT)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                        preexec_fn=lambda: _call('setns', host.fd, CLONE_NEWNET), pass_fds=[host.fd])
        self.opened = self.process.stdout.readline().split()

    def heard(self):
        time.sleep(0.1)     # (the datagrams cross a bridge of this machine's)
        self.process.stdin.write('\n')
        self.process.stdin.flush()
        return self.process.stdout.readline().split()

    def close(self):
        self.process.stdin.close()
        check(self.process.wait(10), 0, 'the receiver ends')


def main(exe):
    net = Net()
    net.bridge('lan1')
    us, peer = net.host('us'), net.host('peer')
    for host, n in ((us, 1), (peer, 2)):
        host.link('10.77.0.%d/24' % n, 'lan0')
        host.link('10.78.0.%d/24' % n, 'lan1')
    ip('addr', 'add', '192.168.5.1/24', 'broadcast', '+', 'dev', 'eth0', fd=us.fd)     # (a second address of the first interface)
    ip('route', 'add', '192.168.5.0/24', 'dev', 'eth0', fd=peer.fd)
    index = run(['ip', '-o', 'link', 'show', 'eth0'], us.fd).split(':')[0]
    senders = {}
    for device, address in (('eth0', '10.77.0.2'), ('eth1', '10.78.0.2')):
        s = peer.udp(address, PORT)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        s.setsockopt(socket.SOL_SOCKET, 25, device.encode())   # SO_BINDTODEVICE
        senders[device] = s

    def send(text, to, device='eth0'):
        senders[device].sendto(text.encode(), (to, PORT))

    def everything():
        send('all-1', '255.255.255.255')
        send('other-net', '255.255.255.255', 'eth1')
        send('own', '10.77.0.1')
        send('net-1', '10.77.0.255')
        send('other-net-1', '10.78.0.255', 'eth1')
        send('alias', '192.168.5.1')
        send('alias-net', '192.168.5.255')
        send('all-2', '255.255.255.255')

    # (Nobody else holds this port here: a datagram that no socket takes is dropped by the kernel, or refused to the sender.)
    lobby = Receiver(us, exe, 'wildcard', '10.77.0.1')
    check(lobby.opened, ['open', index, '0a4d00ff'], "macOS's receiver: its interface and network")
    everything()
    check(lobby.heard(), ['all-1', 'own', 'net-1', 'all-2', '.'], "macOS's receiver: its own network's broadcasts, in order")
    # The interface goes down with the lobby open: its index stays the receiver's, and nothing of the other network is
    # heard. The same for a lobby opened meanwhile (the address is still there); both hear their network once it is back.
    us.cable(False)
    ip('link', 'set', 'eth0', 'down', fd=us.fd)
    send('other-net', '255.255.255.255', 'eth1')
    check(lobby.heard(), ['.'], "macOS's receiver: its interface down, nothing of the other network")
    late = {kind: Receiver(us, exe, kind, '10.77.0.1') for kind in ('wildcard', 'kernel')}
    check(late['wildcard'].opened, ['open', index, '0a4d00ff'], "macOS's receiver opened with the interface down: the same interface")
    check(late['kernel'].opened, ['open', '0', '00000000'], "Linux's receiver opened then")
    send('other-net', '255.255.255.255', 'eth1')
    for kind, receiver in late.items():
        check(receiver.heard(), ['.'], '%s: nothing of the other network' % kind)
    ip('link', 'set', 'eth0', 'up', fd=us.fd)
    us.cable(True)
    for _ in range(50):     # (the bridge's port forwards again)
        send('back', '255.255.255.255')
        if lobby.heard()[0] == 'back':
            break
    else:
        check('silence', 'back', "macOS's receiver: hears its network again")
    for kind, receiver in late.items():
        check(set(receiver.heard()), {'back', '.'}, '%s opened with the interface down: hears its network again' % kind)
        receiver.close()
    lobby.close()
    # An address that is gone: no receiver, rather than one for every network.
    for kind in ('wildcard', 'kernel'):
        lobby = Receiver(us, exe, kind, '10.77.0.9')
        check(lobby.opened, ['closed', 'ENETDOWN'], '%s: no interface has the address: none is opened' % kind)
        lobby.close()

    lobby = Receiver(us, exe, 'kernel', '10.77.0.1')
    check(lobby.opened, ['open', '0', '00000000'], "Linux's receiver: the kernel filters")
    everything()
    check(lobby.heard(), ['all-1', 'own', 'all-2', '.'], "Linux's receiver: its own network's broadcasts, in order")
    lobby.close()
    if not failures:
        print('broadcast_receiver: ok')
    return 1 if failures else 0


enter()
sys.exit(main(sys.argv[1]))
