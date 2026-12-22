#!/usr/bin/env python3
"""Gives PicOS the internet. Run it, then paste the address it prints into
PicOS: Settings, Network, "Internet through a relay".

A web page may not open ordinary network connections, so this program opens them
for it. It listens on this computer only, wants the password in the address, and
does not connect PicOS to this computer or its local network unless you say
--allow-lan. It speaks the WISP protocol, version 1. Needs Python 3.9, nothing else.
"""
import argparse, asyncio, base64, hashlib, hmac, ipaddress, os, re, secrets, socket, struct
from pathlib import Path

WINDOW = 128              # packets a client may send on a connection before we answer
MAX_STREAMS = 256
MAX_MESSAGE = 1 << 20
CONNECT, DATA, CONTINUE, CLOSE = 1, 2, 3, 4


def saved_password():
    path = Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config") / "picos-relay"
    try:
        return path.read_text().strip()
    except FileNotFoundError:
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as f:
            f.write(secrets.token_urlsafe(18))
        return path.read_text().strip()


async def lookup(name, port, allow_lan):
    """The first IPv4 address for a name, if PicOS may connect to it."""
    found = await asyncio.get_running_loop().getaddrinfo(name, port, family=socket.AF_INET, type=socket.SOCK_STREAM)
    address = found[0][4][0]
    if not allow_lan and not ipaddress.ip_address(address).is_global:
        raise PermissionError(f"{name} is on the local network")
    return address


async def dns_answer(query):
    """Answers a DNS query for an IPv4 address using this computer's own lookups."""
    labels, at = [], 12
    while query[at]:
        labels.append(query[at + 1:at + 1 + query[at]].decode("ascii"))
        at += 1 + query[at]
    kind, = struct.unpack_from(">H", query, at + 1)
    question = query[12:at + 5]
    addresses, code = [], 0
    if kind == 1:
        try:
            found = await asyncio.get_running_loop().getaddrinfo(".".join(labels), None, family=socket.AF_INET, type=socket.SOCK_STREAM)
            addresses = list(dict.fromkeys(entry[4][0] for entry in found))[:8]
        except (OSError, UnicodeError):
            code = 3
    head = query[:2] + struct.pack(">HHHHH", 0x8180 | code, 1, len(addresses), 0, 0)
    return head + question + b"".join(
        b"\xc0\x0c" + struct.pack(">HHIH", 1, 1, 60, 4) + socket.inet_aton(a) for a in addresses)


class Client:
    """One PicOS, connected by WebSocket."""

    def __init__(self, reader, writer, allow_lan):
        self.reader, self.writer, self.allow_lan = reader, writer, allow_lan
        self.streams = {}  # number -> (queue of data to send, task)

    async def send(self, data, opcode=2):
        size = len(data)
        head = bytes([0x80 | opcode])
        head += bytes([size]) if size < 126 else struct.pack(">BH", 126, size) if size < 65536 else struct.pack(">BQ", 127, size)
        self.writer.write(head + data)
        await self.writer.drain()

    async def packet(self, kind, stream, payload):
        await self.send(struct.pack("<BI", kind, stream) + payload)

    async def messages(self):
        whole = b""
        while True:
            first, second = await self.reader.readexactly(2)
            size = second & 127
            if size == 126:
                size, = struct.unpack(">H", await self.reader.readexactly(2))
            elif size == 127:
                size, = struct.unpack(">Q", await self.reader.readexactly(8))
            if not second & 128 or size + len(whole) > MAX_MESSAGE:
                return
            mask = await self.reader.readexactly(4)
            data = await self.reader.readexactly(size)
            key = (mask * (size // 4 + 1))[:size]
            data = (int.from_bytes(data, "big") ^ int.from_bytes(key, "big")).to_bytes(size, "big")
            opcode = first & 15
            if opcode == 8:
                return
            if opcode == 9:
                await self.send(data, 10)
            elif opcode in (0, 1, 2):
                whole += data
                if first & 128:
                    yield whole
                    whole = b""

    async def connection(self, stream, host, port, queue):
        writer = None
        reason = 2
        try:
            address = await lookup(host, port, self.allow_lan)
            reader, writer = await asyncio.wait_for(asyncio.open_connection(address, port), 15)

            async def upload():
                done = 0
                while True:
                    writer.write(await queue.get())
                    await writer.drain()
                    done += 1
                    if done % (WINDOW // 4) == 0:
                        await self.packet(CONTINUE, stream, struct.pack("<I", max(1, WINDOW - queue.qsize())))

            sending = asyncio.create_task(upload())
            try:
                while data := await reader.read(16384):
                    await self.packet(DATA, stream, data)
            finally:
                sending.cancel()
        except PermissionError as e:
            print(f"refused: {e} (start with --allow-lan to permit this)", flush=True)
            reason = 0x48
        except (asyncio.TimeoutError, TimeoutError):
            reason = 0x43
        except (OSError, UnicodeError):
            reason = 0x42
        finally:
            if writer:
                writer.close()
        self.streams.pop(stream, None)
        try:
            await self.packet(CLOSE, stream, bytes([reason]))
        except OSError:
            pass

    async def serve(self):
        await self.packet(CONTINUE, 0, struct.pack("<I", WINDOW))
        try:
            async for message in self.messages():
                if len(message) < 5:
                    continue
                kind, stream = struct.unpack_from("<BI", message)
                body = message[5:]
                if kind == CONNECT and len(body) > 3 and stream and stream not in self.streams:
                    if body[0] != 1 or len(self.streams) >= MAX_STREAMS:
                        await self.packet(CLOSE, stream, b"\x41")
                        continue
                    port, = struct.unpack_from("<H", body, 1)
                    queue = asyncio.Queue()
                    host = body[3:].decode("ascii", "replace")
                    self.streams[stream] = queue, asyncio.create_task(self.connection(stream, host, port, queue))
                elif kind == DATA and stream in self.streams:
                    self.streams[stream][0].put_nowait(body)
                elif kind == CLOSE and stream in self.streams:
                    queue, task = self.streams.pop(stream)
                    # Let data already received go out first.
                    asyncio.get_running_loop().call_later(0 if queue.empty() else 2, task.cancel)
        except (asyncio.IncompleteReadError, OSError):
            pass
        finally:
            for _, task in self.streams.values():
                task.cancel()


async def handle(reader, writer, password, allow_lan):
    def answer(status, body=b"", *headers):
        lines = [f"HTTP/1.1 {status}", *headers, f"Content-Length: {len(body)}", "Connection: close"]
        writer.write("\r\n".join(lines).encode() + b"\r\n\r\n" + body)

    try:
        request = (await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), 10)).decode("latin-1")
        first, *lines = request.split("\r\n")
        method, path, _ = first.split(" ", 2)
        headers = {k.strip().lower(): v.strip() for k, _, v in (line.partition(":") for line in lines if line)}
        given, _, rest = path.lstrip("/").partition("/")
        cors = ("Access-Control-Allow-Origin: *", "Access-Control-Allow-Headers: content-type",
                "Access-Control-Allow-Private-Network: true")
        if not hmac.compare_digest(given.encode("latin-1"), password.encode()):
            answer("403 Forbidden", b"wrong password\n")
        elif method == "OPTIONS":
            answer("204 No Content", b"", *cors)
        elif rest == "dns-query" and method == "POST":
            size = int(headers.get("content-length", 0))
            query = await asyncio.wait_for(reader.readexactly(min(size, 4096)), 10)
            answer("200 OK", await dns_answer(query), "Content-Type: application/dns-message", *cors)
        elif headers.get("upgrade", "").lower() == "websocket":
            key = headers["sec-websocket-key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
            accept = base64.b64encode(hashlib.sha1(key.encode()).digest()).decode()
            writer.write(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                          f"Sec-WebSocket-Accept: {accept}\r\n\r\n").encode())
            print("PicOS connected", flush=True)
            await Client(reader, writer, allow_lan).serve()
            print("PicOS disconnected", flush=True)
        else:
            answer("404 Not Found", b"this is the PicOS relay\n")
        await writer.drain()
    except (asyncio.TimeoutError, asyncio.IncompleteReadError, asyncio.LimitOverrunError, OSError, ValueError, KeyError, IndexError):
        pass
    finally:
        writer.close()


async def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=8086)
    parser.add_argument("--listen", default="127.0.0.1", help="address to listen on (default: this computer only)")
    parser.add_argument("--password", help="default: made once and kept in ~/.config/picos-relay")
    parser.add_argument("--allow-lan", action="store_true", help="let PicOS reach this computer and its local network")
    args = parser.parse_args()
    password = args.password or saved_password()
    if not re.fullmatch(r"[\w.~-]{8,}", password, re.ASCII):
        parser.error("the password needs 8 or more letters, digits, or . _ ~ -")
    server = await asyncio.start_server(lambda r, w: handle(r, w, password, args.allow_lan), args.listen, args.port)
    port = server.sockets[0].getsockname()[1]
    print(f"Relay ready. In PicOS choose Settings, Network, and paste:\n\n  wisp://{args.listen}:{port}/{password}/\n\nCtrl+C stops it.", flush=True)
    async with server:
        await server.serve_forever()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
