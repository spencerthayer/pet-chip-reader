#!/usr/bin/env python3
"""Capture documentation fixtures only. Requires pyserial and the locked SDK scripts."""
import argparse
import pathlib
import struct
import sys
import time
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCREENS = ('home scan result actions saved-pets profile profile-actions history details '
           'lookup settings advanced diagnostics export edit-name edit-notes '
           'confirm-delete confirm-clear confirm-reset help').split()


def varint(value):
    out = bytearray()
    while value > 127:
        out.append((value & 127) | 128)
        value >>= 7
    out.append(value)
    return bytes(out)


def fields(data):
    offset = 0

    def number():
        nonlocal offset
        value = 0
        for shift in range(0, 70, 7):
            if offset >= len(data):
                raise ValueError('Truncated protobuf')
            byte = data[offset]
            offset += 1
            value |= (byte & 127) << shift
            if not byte & 128:
                return value
        raise ValueError('Oversized protobuf varint')

    result = {}
    while offset < len(data):
        key = number()
        wire = key & 7
        if wire == 0:
            value = number()
        elif wire == 2:
            size = number()
            value = data[offset:offset + size]
            if len(value) != size:
                raise ValueError('Truncated protobuf field')
            offset += size
        else:
            raise ValueError(f'Unsupported protobuf wire type {wire}')
        result[key >> 3] = value
    return result


class Connection:
    def __init__(self, storage):
        self.storage = storage
        self.port = storage.port
        self.command = 0

    def take(self, count, deadline):
        buffer = self.storage.read.buffer
        while len(buffer) < count:
            if time.monotonic() >= deadline:
                raise TimeoutError('USB response timed out')
            buffer.extend(self.port.read(max(1, min(count - len(buffer), 4096))))
        data = bytes(buffer[:count])
        del buffer[:count]
        return data

    def cli(self, command, timeout=5):
        if command is not None:
            self.storage.send(command + '\r')
        deadline = time.monotonic() + timeout
        buffer = self.storage.read.buffer
        prompt = self.storage.CLI_PROMPT.encode()
        while True:
            end = buffer.find(prompt)
            if end >= 0:
                data = bytes(buffer[:end])
                del buffer[:end + len(prompt)]
                return data.decode('ascii', errors='replace')
            if time.monotonic() >= deadline:
                raise TimeoutError(f'CLI timeout: {command}')
            buffer.extend(self.port.read(max(1, self.port.in_waiting)))

    def send(self, tag, payload=b''):
        self.command += 1
        packet = b'\x08' + varint(self.command) + varint(tag << 3 | 2) + varint(len(payload)) + payload
        self.port.write(varint(len(packet)) + packet)
        return self.command

    def packet(self, deadline):
        size = 0
        for shift in range(0, 35, 7):
            byte = self.take(1, deadline)[0]
            size |= (byte & 127) << shift
            if not byte & 128:
                if size > 65536:
                    raise ValueError('Oversized RPC packet')
                return fields(self.take(size, deadline))
        raise ValueError('Oversized RPC length')

    def ack(self, command, timeout=3):
        deadline = time.monotonic() + timeout
        while True:
            packet = self.packet(deadline)
            if packet.get(1) == command:
                if packet.get(2, 0):
                    raise RuntimeError(f'RPC command failed: {packet[2]}')
                return

    def begin_rpc(self):
        self.storage.send('start_rpc_session\r')
        # Consume only the CLI echo. Preserve any prefetched protobuf bytes.
        deadline = time.monotonic() + 3
        buffer = self.storage.read.buffer
        while b'\r\n' not in buffer:
            if time.monotonic() >= deadline:
                raise TimeoutError('RPC CLI echo timed out')
            buffer.extend(self.port.read(max(1, self.port.in_waiting)))
        end = buffer.index(b'\r\n') + 2
        del buffer[:end]

    def back(self):
        for kind in (0, 2, 1):  # PRESS, SHORT, RELEASE; key 5 is Back.
            self.ack(self.send(23, b'\x08\x05\x10' + varint(kind)))


def save_png(path, frame):
    if len(frame) != 1024:
        raise ValueError(f'Expected 1024 framebuffer bytes, got {len(frame)}')
    rows = bytearray()
    for y in range(64):
        row = b''.join(bytes([0 if frame[x + (y // 8) * 128] & (1 << (y % 8)) else 255]) * 4
                       for x in range(128))
        rows.extend((b'\x00' + row) * 4)

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    png = b'\x89PNG\r\n\x1a\n'
    png += chunk(b'IHDR', struct.pack('>IIBBBBB', 512, 256, 8, 0, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b'')
    path.write_bytes(png)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    parser.add_argument('--sdk-scripts', type=pathlib.Path, default=ROOT / '.cache/ufbt/current/scripts')
    parser.add_argument('--output', type=pathlib.Path, default=ROOT / 'assets/readme/screens')
    args = parser.parse_args()
    sys.path.insert(0, str(args.sdk_scripts.resolve()))
    from flipper.storage import FlipperStorage

    storage = FlipperStorage(args.port)
    connection = Connection(storage)
    rpc = False
    owned = False
    streaming = False
    try:
        storage.start()
        storage.port.timeout = 0.1
        if 'No application is running' not in connection.cli('loader info'):
            raise RuntimeError('An application is already running. Refusing to launch or close anything.')
        args.output.mkdir(parents=True, exist_ok=True)
        for screen in SCREENS:
            connection.cli(f'loader open "/ext/apps/Tools/pet_chip_docs.fap" {screen}')
            info = connection.cli('loader info')
            if 'Application "Pet Chip Screenshots" is running' not in info:
                raise RuntimeError(f'Documentation app not running: {info.strip()}')
            owned = True
            connection.begin_rpc()
            rpc = True
            command = connection.send(20)
            streaming = True
            latest = None
            settle = None
            deadline = time.monotonic() + 5
            while settle is None or time.monotonic() < settle:
                if time.monotonic() >= deadline:
                    raise TimeoutError('No framebuffer received within five seconds')
                if not storage.read.buffer and not storage.port.in_waiting:
                    time.sleep(0.01)
                    continue
                packet = connection.packet(deadline)
                if packet.get(1) == command and packet.get(2, 0):
                    raise RuntimeError(f'Stream failed: {packet[2]}')
                if 22 in packet:
                    latest = fields(packet[22]).get(1)
                    if latest is not None and settle is None:
                        settle = time.monotonic() + 0.5
            save_png(args.output / f'{screen}.png', latest)
            connection.ack(connection.send(21))
            streaming = False
            connection.back()
            owned = False
            connection.ack(connection.send(19))
            rpc = False
            # StopSession may not emit a prompt; a blank CLI command requests one.
            connection.cli('')
            deadline = time.monotonic() + 5
            while 'No application is running' not in connection.cli('loader info'):
                if time.monotonic() >= deadline:
                    raise RuntimeError('Documentation app did not exit; refusing the next launch')
                time.sleep(0.1)
            print(screen, flush=True)
    finally:
        try:
            if rpc:
                if streaming:
                    connection.ack(connection.send(21))
                if owned:
                    connection.back()
                connection.ack(connection.send(19))
        finally:
            storage.stop()

if __name__ == '__main__':
    main()
