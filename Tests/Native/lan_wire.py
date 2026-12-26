"""What the LAN clients send, in Python (batch 49): a second statement of the
wire format, written from the 32-bit Windows layout and checked against
packets a VC6 build really sent (Data/lan_vc6_packets.json).

seal() and unseal() are the transport's CRC, magic and XOR (Transport.cpp);
lan_message() and read_lan_message() the lobby's 471-byte LANMessage;
command() and read_commands() the match's NetPacket commands; Wire listens
to a bridge of lan_net's private network and speaks on it as any address.

    lan_wire.py golden GAME PACKETS.json...     adds to Data/lan_vc6_packets.json

what a Windows client (10.77.0.9) sent in runs of lan_test.py's scenario
"windows" (their packets.json): the lobby's messages, one of each type and
content, and of the match's packets two of each sequence of commands.
"""
import json
import os
import socket
import struct
import subprocess
import threading

LOBBY_PORT, GAME_PORT, MAGIC = 8086, 8088, 0xF00D


def _words(data, undo):
    """Each whole 32-bit word XORed with its mask and its bytes turned round; the rest as it is."""
    out, mask = bytearray(data), 0x0000FADE
    for at in range(0, len(data) // 4 * 4, 4):
        if undo:
            out[at:at + 4] = struct.pack('<I', struct.unpack_from('>I', data, at)[0] ^ mask)
        else:
            out[at:at + 4] = struct.pack('>I', struct.unpack_from('<I', data, at)[0] ^ mask)
        mask = (mask + 0x321) & 0xFFFFFFFF
    return bytes(out)


def crc(data):
    value = 0
    for b in data:
        value = ((value << 1) + b + (value >> 31)) & 0xFFFFFFFF
    return value


def seal(payload):
    """The datagram that carries PAYLOAD."""
    body = struct.pack('<H', MAGIC) + payload
    return _words(struct.pack('<I', crc(body)) + body, False)


def unseal(datagram):
    """A datagram's payload; None when it is none of the game's."""
    plain = _words(datagram, True)
    if len(plain) <= 6 or struct.unpack_from('<IH', plain) != (crc(plain[4:]), MAGIC):
        return None
    return plain[6:]


# ---- the lobby: LANMessage, packed, 471 bytes (LANAPI.h)
LAN_SIZE = 471
LAN_TYPES = ('REQUEST_LOCATIONS GAME_ANNOUNCE LOBBY_ANNOUNCE REQUEST_JOIN JOIN_ACCEPT JOIN_DENY REQUEST_GAME_LEAVE REQUEST_LOBBY_LEAVE '
             'SET_ACCEPT MAP_AVAILABILITY CHAT GAME_START GAME_START_TIMER GAME_OPTIONS INACTIVE REQUEST_GAME_INFO').split()
# type: [(field, offset, what)]; "wN" N UTF-16 units, "sN" N chars, "I" 32 bits, "B" a byte
_GAME = ('game', 34, 'w17')
LAN_FIELDS = {
    'GAME_ANNOUNCE': [_GAME, ('inProgress', 68, 'B'), ('options', 69, 's401'), ('direct', 470, 'B')],
    'REQUEST_JOIN': [('gameIP', 34, 'I'), ('exeCRC', 38, 'I'), ('iniCRC', 42, 'I'), ('serial', 46, 's23')],
    'JOIN_ACCEPT': [_GAME, ('gameIP', 68, 'I'), ('playerIP', 72, 'I'), ('slot', 76, 'I')],
    'JOIN_DENY': [_GAME, ('gameIP', 68, 'I'), ('playerIP', 72, 'I'), ('reason', 76, 'I')],
    'REQUEST_GAME_LEAVE': [_GAME],
    'SET_ACCEPT': [_GAME, ('accepted', 68, 'B')],
    'MAP_AVAILABILITY': [_GAME, ('mapCRC', 68, 'I'), ('hasMap', 72, 'B')],
    'CHAT': [_GAME, ('chatType', 68, 'I'), ('message', 72, 'w101')],
    'GAME_START_TIMER': [('seconds', 34, 'I')],
    'GAME_OPTIONS': [('options', 34, 's401')],
    'REQUEST_GAME_INFO': [('ip', 34, 'I'), ('player', 38, 'w13')],
}
_HEAD = [('name', 4, 'w13'), ('user', 30, 's2'), ('host', 32, 's2')]

# A native build's marker in a join message's unused tail (batch 52, 52b; GameNetwork/NativeLANBuild.h):
# "RTSNAT", version 2, platform (1 Linux, 2 macOS, 3 other), direction (1 a request, 2 a reply), three zeros,
# the Windows-equivalent executable CRC, the sender's own, and crc() of those 20 bytes. Windows clients leave
# their stack there.
MARKER_AT, MARKER_SIZE = 429, 24
MARKER_REQUEST, MARKER_REPLY = 1, 2


def marker(windows_crc, exe_crc, platform=1, direction=MARKER_REQUEST, magic=b'RTSNAT', version=2):
    body = magic + bytes([version, platform, direction, 0, 0, 0]) + struct.pack('<II', windows_crc & 0xFFFFFFFF, exe_crc & 0xFFFFFFFF)
    return body + struct.pack('<I', crc(body))


def marked(message, mark):
    """MESSAGE with MARK (marker()) in its tail."""
    return message[:MARKER_AT] + mark + message[MARKER_AT + len(mark):]


def read_marker(message):
    """{'platform', 'direction', 'windows', 'exe'} of MESSAGE's marker, or None."""
    m = message[MARKER_AT:MARKER_AT + MARKER_SIZE]
    if len(m) < MARKER_SIZE or m[:7] != b'RTSNAT\x02' or struct.unpack_from('<I', m, 20)[0] != crc(m[:20]):
        return None
    windows, exe = struct.unpack_from('<II', m, 12)
    return {'platform': m[7], 'direction': m[8], 'windows': windows, 'exe': exe}


def used(message):
    """The bytes of a lobby MESSAGE its type's fields use (each string to its terminator), as a set of offsets;
    the rest a client leaves as it was (batch 52b: natively zero, but for a join message's marker)."""
    kind = struct.unpack_from('<I', message)[0]
    kind = LAN_TYPES[kind] if kind < len(LAN_TYPES) else kind
    out = set(range(4))
    more = [('player', 38, 'w13')] if kind == 'REQUEST_GAME_LEAVE' else []     # (LANAPI::RequestGameLeave writes its name as PlayerInfo's)
    for name, at, what in _HEAD + LAN_FIELDS.get(kind, []) + more:
        if what == 'I':
            size = 4
        elif what == 'B':
            size = 1
        elif what[0] == 's':
            size = min(int(what[1:]), len(_get(message, at, what)) + 1)
        else:
            size = min(2 * int(what[1:]), len(_get(message, at, what).encode("utf-16-le")) + 2)
        out.update(range(at, at + size))
    if kind in ('REQUEST_JOIN', 'JOIN_ACCEPT', 'JOIN_DENY'):
        out.update(range(MARKER_AT, MARKER_AT + MARKER_SIZE))
    return out


def leftover(message):
    """How many bytes of a lobby MESSAGE past its fields (used) are not zero."""
    keep = used(message)
    return sum(1 for k, x in enumerate(message) if x and k not in keep)


def _get(data, at, what):
    if what == 'I':
        return struct.unpack_from('<I', data, at)[0]
    if what == 'B':
        return data[at]
    n = int(what[1:])
    if what[0] == 's':
        return data[at:at + n].split(b'\0')[0]
    raw = data[at:at + 2 * n]
    end = next((k for k in range(0, len(raw) - 1, 2) if raw[k:k + 2] == b'\0\0'), len(raw))
    return raw[:end].decode('utf-16-le', 'replace')


def lan_message(kind, **fields):
    data = bytearray(LAN_SIZE)
    struct.pack_into('<I', data, 0, LAN_TYPES.index(kind) if isinstance(kind, str) else kind)
    for name, at, what in _HEAD + LAN_FIELDS.get(kind, []):
        v = fields.pop(name, None)
        if v is None:
            continue
        if what == 'I':
            struct.pack_into('<I', data, at, v & 0xFFFFFFFF)
        elif what == 'B':
            data[at] = v
        else:
            raw = v.encode('utf-16-le') if isinstance(v, str) else v
            data[at:at + len(raw)] = raw
    assert not fields and len(data) == LAN_SIZE, fields
    return bytes(data)


def read_lan_message(payload):
    if len(payload) < LAN_SIZE:
        return None
    kind = struct.unpack_from('<I', payload)[0]
    kind = LAN_TYPES[kind] if kind < len(LAN_TYPES) else kind
    out = {'type': kind}
    out.update((name, _get(payload, at, what)) for name, at, what in _HEAD + LAN_FIELDS.get(kind, []))
    return out


# ---- the match: NetPacket's commands (NetPacketStructs.h, NetCommandType)
COMMANDS = ('ACKBOTH ACKSTAGE1 ACKSTAGE2 FRAMEINFO GAMECOMMAND PLAYERLEAVE RUNAHEADMETRICS RUNAHEAD DESTROYPLAYER KEEPALIVE DISCONNECTCHAT CHAT '
            'MANGLERQUERY MANGLERRESPONSE PROGRESS LOADCOMPLETE TIMEOUTSTART WRAPPER FILE FILEANNOUNCE FILEPROGRESS FRAMERESENDREQUEST '
            'DISCONNECTSTART DISCONNECTKEEPALIVE DISCONNECTPLAYER PACKETROUTERQUERY PACKETROUTERACK DISCONNECTVOTE DISCONNECTFRAME '
            'DISCONNECTSCREENOFF DISCONNECTEND').split()
# the data of those with nothing of variable length
FIXED = {'ACKBOTH': '<HB', 'ACKSTAGE1': '<HB', 'ACKSTAGE2': '<HB', 'FRAMEINFO': '<H', 'PLAYERLEAVE': '<B', 'RUNAHEADMETRICS': '<fH', 'RUNAHEAD': '<HB',
         'DESTROYPLAYER': '<I', 'KEEPALIVE': '<', 'PROGRESS': '<B', 'LOADCOMPLETE': '<', 'TIMEOUTSTART': '<', 'FILEPROGRESS': '<Hi',
         'FRAMERESENDREQUEST': '<I', 'DISCONNECTKEEPALIVE': '<', 'DISCONNECTPLAYER': '<BI', 'PACKETROUTERQUERY': '<', 'PACKETROUTERACK': '<',
         'DISCONNECTVOTE': '<BI', 'DISCONNECTFRAME': '<I', 'DISCONNECTSCREENOFF': '<I'}
ARGUMENT_SIZES = (4, 4, 1, 4, 4, 4, 12, 8, 16, 4, 2)  # GameMessageArgumentDataType: ... WIDECHAR last


def command(kind, data=b'', player=None, frame=None, ident=None, relay=None):
    """One command as a packet holds it."""
    out = b'T' + bytes([COMMANDS.index(kind) if isinstance(kind, str) else kind])
    if relay is not None:
        out += b'R' + bytes([relay])
    if frame is not None:
        out += b'F' + struct.pack('<I', frame)
    if player is not None:
        out += b'P' + bytes([player])
    if ident is not None:
        out += b'C' + struct.pack('<H', ident)
    return out + b'D' + data


def file_command(name, data, **head):
    return command('FILE', name + b'\0' + struct.pack('<I', len(data)) + data, **head)


def wrapped(inner, ident, player, relay, size=380):
    """INNER (a command too large for a packet) as WRAPPER commands."""
    chunks = [inner[i:i + size] for i in range(0, len(inner), size)]
    return [command('WRAPPER', struct.pack('<HIIIII', ident, i, len(chunks), len(inner), len(c), i * size) + c, player=player, ident=ident + 1 + i, relay=relay)
            for i, c in enumerate(chunks)]


def read_commands(payload):
    """[(kind, {player, frame, id, relay}, data)] of a packet; the last kind None where it could not be read."""
    at, state, out = 0, {'player': 0, 'frame': 0, 'id': 1, 'relay': 0}, []
    kind = COMMANDS[0]      # (what a packet starts with, as NetPacket's m_lastCommandType)
    while at < len(payload):
        tag = payload[at:at + 1]
        at += 1
        if tag == b'Z':
            out.append(('repeat', dict(state), b''))
            continue
        if tag == b'T':
            kind = COMMANDS[payload[at]] if payload[at] < len(COMMANDS) else payload[at]
            at += 1
        elif tag == b'R':
            state['relay'], at = payload[at], at + 1
        elif tag == b'P':
            state['player'], at = payload[at], at + 1
        elif tag == b'F':
            state['frame'], at = struct.unpack_from('<I', payload, at)[0], at + 4
        elif tag == b'C':
            state['id'], at = struct.unpack_from('<H', payload, at)[0], at + 2
        elif tag == b'D':
            begin = at
            if kind in FIXED:
                at += struct.calcsize(FIXED[kind])
            elif kind == 'GAMECOMMAND':
                _, types = struct.unpack_from('<iB', payload, at)
                at += 5 + 2 * types
                for t in range(types):
                    a, n = struct.unpack_from('BB', payload, begin + 5 + 2 * t)
                    at += ARGUMENT_SIZES[a] * n
            elif kind == 'WRAPPER':
                at += 22 + struct.unpack_from('<I', payload, at + 14)[0]
            elif kind == 'CHAT':
                at += 1 + 2 * payload[at] + 4
            elif kind == 'DISCONNECTCHAT':
                at += 1 + 2 * payload[at]
            elif kind == 'FILEANNOUNCE':
                at = payload.index(b'\0', at) + 4
            elif kind == 'FILE':
                at = payload.index(b'\0', at) + 1
                at += 4 + struct.unpack_from('<I', payload, at)[0]
            else:
                out.append((None, dict(state), payload[begin:]))
                return out
            if at > len(payload):
                raise ValueError('a %s past the end of its packet' % kind)
            out.append((kind, dict(state), payload[begin:at]))
        else:
            raise ValueError('field %r at %d' % (tag, at - 1))
    return out


def expanded(payload):
    """The commands of a packet, each with all its fields (a repeat as the command it stands for)."""
    out, last = [], None
    for kind, fields, data in read_commands(payload):
        if kind == 'repeat':
            kind, fields, data = last
            fields = dict(fields)
            if kind == 'FRAMEINFO':
                fields['frame'] += 1
                fields['id'] += 1
            else:
                data = struct.pack('<HB', (struct.unpack('<HB', data)[0] + 1) & 0xFFFF, data[2])
        last = (kind, fields, data)
        out.append((str(kind), sorted(fields.items()) if kind not in ('ACKBOTH', 'ACKSTAGE1', 'ACKSTAGE2') else [], data))
    return out


class Wire:
    """Every datagram on BRIDGE (of the private network), and a voice there."""

    def __init__(self, bridge='lan0'):
        self.heard, self.lock, self.stop = [], threading.Lock(), False
        subprocess.run(['ip', 'link', 'set', bridge, 'promisc', 'on'], check=True)    # (else only what is for all)
        self.socket = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(0x0800))
        self.socket.bind((bridge, 0x0800))
        self.socket.settimeout(0.2)
        self.seen = {}      # address: MAC
        self.thread = threading.Thread(target=self._listen, daemon=True)
        self.thread.start()

    def _listen(self):
        while not self.stop:
            try:
                frame, who = self.socket.recvfrom(65536)
            except socket.timeout:
                continue
            except OSError:
                return
            if who[2] == socket.PACKET_OUTGOING or len(frame) < 34 or frame[23] != socket.IPPROTO_UDP:
                continue
            header = 14 + (frame[14] & 15) * 4
            source, target = socket.inet_ntoa(frame[26:30]), socket.inet_ntoa(frame[30:34])
            sport, dport, length = struct.unpack_from('>HHH', frame, header)
            with self.lock:
                self.seen[source] = frame[6:12]
                self.heard.append((source, target, sport, dport, bytes(frame[header + 8:header + length])))

    def packets(self, source=None, port=None):
        """The payloads (unsealed) heard from SOURCE for PORT."""
        with self.lock:
            heard = list(self.heard)
        return [p for p in ((s, t, d, unseal(data)) for s, t, _, d, data in heard if source in (None, s) and port in (None, d)) if p[3] is not None]

    def send(self, payload, target, source, port=GAME_PORT, raw=False):
        """PAYLOAD (sealed, unless RAW) to TARGET as if from SOURCE, at the link: no socket of SOURCE's is asked."""
        self.socket.send(self.frame(payload, target, source, port, raw))

    def frame(self, payload, target, source, port=GAME_PORT, raw=False):
        """What send() puts on the link (self.socket sends many of them at once faster than send())."""
        data = payload if raw else seal(payload)
        udp = struct.pack('>HHHH', port, port, 8 + len(data), 0) + data
        head = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(udp), 0, 0, 64, socket.IPPROTO_UDP, 0, socket.inet_aton(source), socket.inet_aton(target))
        total = sum(struct.unpack('>10H', head))
        total = (total & 0xFFFF) + (total >> 16)
        total = (total & 0xFFFF) + (total >> 16)
        head = head[:10] + struct.pack('>H', total ^ 0xFFFF) + head[12:]
        with self.lock:
            mac = self.seen.get(target, b'\xff' * 6)
            me = self.seen.get(source, b'\x02\0\0\0\0\x01')
        return mac + me + b'\x08\x00' + head + udp

    def close(self):
        self.stop = True
        self.thread.join(2)
        self.socket.close()


GOLDEN = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'Data', 'lan_vc6_packets.json')


def _clean(message):
    """A LANMessage without what lies behind its texts' ends and its own fields (the sender's stack)."""
    told = read_lan_message(message)
    kind = told.pop('type')
    return lan_message(kind, **told)


def _golden(game, paths):
    out = {}
    if os.path.exists(GOLDEN):
        with open(GOLDEN) as f:
            out = json.load(f)
    lobby, match, counts = [], [], {}
    for path in paths:
        with open(path) as f:
            heard = [(port, bytes.fromhex(data)) for source, _, port, data in json.load(f) if source == '10.77.0.9']
        for port, data in heard:
            if port == LOBBY_PORT:
                data = _clean(data)
                if data not in lobby:
                    lobby.append(data)
            else:
                commands = read_commands(data)
                shape = tuple(sorted({k for k, _, _ in commands} - {'repeat'})) + (commands[-1][2][:5] if commands[-1][0] == 'GAMECOMMAND' else b'',)
                counts[shape] = counts.get(shape, 0) + 1
                if counts[shape] <= 2 and data not in match:
                    match.append(data)
    out[game] = {'lobby': [d.hex() for d in lobby], 'match': [d.hex() for d in match]}
    with open(GOLDEN, 'w') as f:
        json.dump(out, f, indent=1, sort_keys=True)
        f.write('\n')
    print('%s: %d lobby messages, %d match packets' % (game, len(lobby), len(match)))


if __name__ == '__main__':
    import sys
    if sys.argv[1:2] == ['golden'] and len(sys.argv) > 3:
        _golden(sys.argv[2], sys.argv[3:])
    else:
        print(__doc__)
        sys.exit(2)
