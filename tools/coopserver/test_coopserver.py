"""Tests for the join-code service and the built-in relay: python -m unittest test_coopserver"""
import asyncio
import base64
import hashlib
import hmac
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import unittest.mock
from unittest.mock import Mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coopserver  # noqa: E402
import joincode  # noqa: E402
import turnrelay as tr  # noqa: E402


def free_port(kind=socket.SOCK_STREAM):
    s = socket.socket(socket.AF_INET, kind)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class JoinCodeTest(unittest.TestCase):
    def test_generate(self):
        for _ in range(200):
            code = joincode.generate()
            self.assertEqual(len(code), 8)
            self.assertFalse(set(code) & set("01OIL"))
            self.assertEqual(joincode.normalize(code), code)

    def test_normalize(self):
        self.assertEqual(joincode.normalize("k7qm-4txr"), "K7QM4TXR")
        self.assertEqual(joincode.normalize("  K7QM4TXR "), "K7QM4TXR")
        self.assertIsNone(joincode.normalize("K7QM-4TX"))  # 7 characters
        self.assertIsNone(joincode.normalize("K7QM-4TX0"))  # look-alike
        self.assertIsNone(joincode.normalize("K7-QM-4TXR"))
        self.assertIsNone(joincode.normalize(None))
        self.assertIsNone(joincode.normalize("K7QM4TXRK7QM4TXRZ"))
        self.assertEqual(joincode.display("K7QM4TXR"), "K7QM-4TXR")


class ConnectionTest(unittest.TestCase):
    def test_forwarded_messages_disconnect_a_stalled_recipient(self):
        writer = Mock()
        server = coopserver.Server(coopserver.parse_args([]))
        connection = coopserver.Connection(server, None, writer, "127.0.0.1")
        writer.transport.get_write_buffer_size.return_value = 0
        connection.send({"op": "pong"})
        writer.write.assert_called_once_with(b'{"op":"pong"}\n')

        writer.write.reset_mock()
        writer.transport.get_write_buffer_size.return_value = coopserver.MAX_PENDING_WRITE_BYTES
        connection.send({"op": "signal", "data": "AA=="})
        self.assertTrue(connection.closed)
        writer.transport.abort.assert_called_once_with()
        writer.write.assert_not_called()


class StalledReaderTest(unittest.IsolatedAsyncioTestCase):
    async def test_a_client_that_never_reads_is_dropped(self):
        # The client sends but never reads, so the server's drain() never completes; the idle
        # timeout must still free the connection and its per-address slot.
        server = coopserver.Server(coopserver.parse_args([]))
        server.limits.idle_timeout = 0.2
        lines = [b'{"op":"ping"}\n']

        async def readline():
            if lines:
                return lines.pop()
            await asyncio.Future()  # nothing more ever arrives

        reader = Mock()
        reader.readline = readline
        writer = Mock()
        writer.get_extra_info.return_value = ("127.0.0.1", 5000)
        writer.transport.get_write_buffer_size.return_value = 0
        writer.drain = lambda: asyncio.Future()  # the peer's receive window stays shut
        await asyncio.wait_for(server.serve(reader, writer), 3)
        self.assertEqual(server.connections, set())
        self.assertEqual(server.per_ip, {})


class LimitKeyTest(unittest.TestCase):
    def test_ipv4_and_mapped_ipv4_stay_per_address(self):
        self.assertEqual(coopserver.limit_key("203.0.113.7"), "203.0.113.7")
        self.assertEqual(coopserver.limit_key("::ffff:203.0.113.7"), "203.0.113.7")
        self.assertEqual(coopserver.limit_key("::FFFF:cb00:7107"), "203.0.113.7")
        self.assertNotEqual(coopserver.limit_key("203.0.113.7"), coopserver.limit_key("203.0.113.8"))

    def test_ipv6_keys_on_its_prefix(self):
        key = coopserver.limit_key("2001:db8:1:2:aaaa:bbbb:cccc:dddd")
        self.assertEqual(key, "2001:db8:1:2::/64")
        self.assertEqual(coopserver.limit_key("2001:db8:1:2::1"), key)
        self.assertEqual(coopserver.limit_key("2001:DB8:1:2:ffff::9%eth0"), key)
        self.assertNotEqual(coopserver.limit_key("2001:db8:1:3::1"), key)
        self.assertEqual(coopserver.limit_key("2001:db8:1:2::1", 48), "2001:db8:1::/48")
        self.assertEqual(coopserver.limit_key("2001:db8::1", 128), "2001:db8::1/128")
        self.assertEqual(coopserver.limit_key("?"), "?")

    def test_prefix_setting(self):
        self.assertEqual(coopserver.parse_args([]).ipv6_prefix, coopserver.IPV6_LIMIT_PREFIX)
        server = coopserver.Server(coopserver.parse_args(["--ipv6-prefix", "56"]))
        self.assertEqual(server.limit_key("2001:db8:0:1ff::1"), "2001:db8:0:100::/56")
        with self.assertRaises(SystemExit), unittest.mock.patch("sys.stderr"):
            coopserver.parse_args(["--ipv6-prefix", "0"])

    def test_rate_limits_share_one_ipv6_prefix(self):
        server = coopserver.Server(coopserver.parse_args(["--join-rate", "6", "--host-rate", "6"]))
        joins = [server.allow_join(server.limit_key("2001:db8:7:7::%x" % i)) for i in range(10)]
        self.assertIn(False, joins)  # rotating through the /64 does not reset the bucket
        self.assertTrue(server.allow_join(server.limit_key("2001:db8:7:8::1")))  # the next /64 has its own
        hosts = [server.allow_host(server.limit_key("::ffff:198.51.100.%d" % (i % 2))) for i in range(10)]
        self.assertNotIn(False, hosts[:6])  # two IPv4 addresses, one bucket each
        self.assertTrue(server.allow_host(server.limit_key("198.51.100.9")))


class ConnectionLimitTest(unittest.IsolatedAsyncioTestCase):
    async def test_connection_limit_counts_an_ipv6_prefix_as_one_address(self):
        server = coopserver.Server(coopserver.parse_args(["--max-per-ip", "2"]))
        server.per_ip[server.limit_key("2001:db8:5:5::1")] = 2
        writer = Mock()
        writer.get_extra_info.return_value = ("2001:db8:5:5:9:9:9:9", 40000, 0, 0)
        await server.serve(Mock(), writer)
        writer.write.assert_called_once()
        self.assertIn(b"server_full", writer.write.call_args[0][0])
        self.assertFalse(server.connections)

        reader = asyncio.StreamReader()
        writer = Mock()
        writer.get_extra_info.return_value = ("::ffff:192.0.2.4", 40001, 0, 0)
        task = asyncio.ensure_future(server.serve(reader, writer))
        await asyncio.sleep(0)
        self.assertEqual(server.per_ip, {"2001:db8:5:5::/64": 2, "192.0.2.4": 1})  # mapped IPv4 counts as IPv4
        reader.feed_eof()
        await task
        self.assertEqual(server.per_ip, {"2001:db8:5:5::/64": 2})


class ComposeTest(unittest.TestCase):
    """docker-compose.yml must keep the TURN secret off coturn's command line."""

    def setUp(self):
        here = os.path.dirname(os.path.abspath(__file__))
        with open(os.path.join(here, "docker-compose.yml")) as f:
            self.compose = f.read()
        self.conf = os.path.join(here, "turnserver.conf")
        turn = self.compose[self.compose.index("\n  turn:\n"):]
        start = turn.index("    entrypoint:\n")
        block = turn[turn.index("      - |\n", start) + len("      - |\n"):]
        lines = []
        for line in block.splitlines():
            if line and not line.startswith("        "):
                break
            lines.append(line[8:])
        self.script = "\n".join(lines).replace("$$", "$") + "\n"

    def test_secret_is_not_an_argument(self):
        self.assertNotIn("--static-auth-secret", self.compose)
        self.assertNotIn("command:", self.compose[self.compose.index("\n  turn:\n"):])
        self.assertIn("static-auth-secret=%s", self.script)
        self.assertIn("exec turnserver -c", self.script)

    @unittest.skipUnless(shutil.which("sh"), "needs a POSIX sh")
    def test_entrypoint_writes_the_secret_to_the_config_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_posix = tmp.replace("\\", "/")
            conf_posix = self.conf.replace("\\", "/")
            script = (self.script.replace("/run/coop-turn", tmp_posix)
                      .replace("/etc/coturn/turnserver.conf", conf_posix))
            fake = os.path.join(tmp, "turnserver")
            with open(fake, "w", newline="\n") as f:
                f.write('#!/bin/sh\necho "ARGS $*"\necho "ENV ${TURN_SECRET:-none}"\ncat "$2"\n')
            os.chmod(fake, 0o755)
            env = dict(os.environ, TURN_SECRET="0123abcd" * 8, TURN_REALM="kotor-coop", EXTERNAL_IP="203.0.113.10")
            env["PATH"] = tmp + os.pathsep + env.get("PATH", "")
            out = subprocess.run([shutil.which("sh"), "-ec", script], env=env, capture_output=True, text=True,
                                 timeout=30)
            self.assertEqual(out.returncode, 0, out.stderr)
            args = [line for line in out.stdout.splitlines() if line.startswith("ARGS ")]
            self.assertEqual(len(args), 1)
            self.assertNotIn("0123abcd", args[0])
            self.assertIn("ENV none", out.stdout)  # not inherited by coturn either
            self.assertIn("\nstatic-auth-secret=" + "0123abcd" * 8 + "\n", out.stdout)
            self.assertIn("\nrealm=kotor-coop\nexternal-ip=203.0.113.10\n", out.stdout)
            self.assertIn("use-auth-secret", out.stdout)  # the mounted settings are kept

            env["TURN_SECRET"] = "two words"
            out = subprocess.run([shutil.which("sh"), "-ec", script], env=env, capture_output=True, text=True,
                                 timeout=30)
            self.assertNotEqual(out.returncode, 0)
            self.assertNotIn("ARGS", out.stdout)


class Line:
    def __init__(self, reader, writer):
        self.reader, self.writer = reader, writer

    async def send(self, message):
        raw = message if isinstance(message, bytes) else (json.dumps(message) + "\n").encode()
        self.writer.write(raw)
        await self.writer.drain()

    async def recv(self, timeout=3.0):
        line = await asyncio.wait_for(self.reader.readline(), timeout)
        return json.loads(line) if line else None


class ServiceTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.port = free_port()
        self.args = coopserver.parse_args(["--listen", "127.0.0.1:%d" % self.port, "--turn-url", "relay.example:3478",
                                           "--turn-secret", "s3cret", "--stun-urls", "stun.example:3478",
                                           "--join-rate", "60", "--local-stats"])
        self.server = coopserver.Server(self.args)
        self.listener = await asyncio.start_server(self.server.serve, "127.0.0.1", self.port, limit=coopserver.MAX_LINE)

    async def asyncTearDown(self):
        self.listener.close()
        await self.listener.wait_closed()

    async def connect(self):
        reader, writer = await asyncio.open_connection("127.0.0.1", self.port)
        return Line(reader, writer)

    async def host(self, identity="kc-00000000000000aa", peers=2):
        h = await self.connect()
        await h.send({"op": "host", "v": 1, "id": identity, "max": peers})
        return h, await h.recv()

    async def test_host_join_signal(self):
        h, hosted = await self.host()
        self.assertEqual(hosted["op"], "hosted")
        code = hosted["code"]
        self.assertEqual(joincode.normalize(code), code)
        turn = hosted["ice"]["turn"][0]
        self.assertEqual(turn["url"], "relay.example:3478")
        expiry = int(turn["user"].split(":")[0])
        self.assertGreater(expiry, time.time() + 3600)
        expected = base64.b64encode(hmac.new(b"s3cret", turn["user"].encode(), hashlib.sha1).digest()).decode()
        self.assertEqual(turn["pass"], expected)
        self.assertEqual(hosted["ice"]["stun"], ["stun.example:3478"])

        c = await self.connect()
        typed = (code[:4] + "-" + code[4:]).lower()
        await c.send({"op": "join", "v": 1, "id": "kc-00000000000000bb", "code": typed})
        joined = await c.recv()
        self.assertEqual(joined["op"], "joined")
        self.assertEqual(joined["host"], "kc-00000000000000aa")
        peer = await h.recv()
        self.assertEqual(peer, {"op": "peer", "peer": joined["peer"], "id": "kc-00000000000000bb"})

        blob = base64.b64encode(b"\x01\x02rendezvous").decode()
        await c.send({"op": "signal", "data": blob})
        self.assertEqual(await h.recv(), {"op": "signal", "peer": joined["peer"], "data": blob})
        await h.send({"op": "signal", "peer": joined["peer"], "data": blob})
        self.assertEqual(await c.recv(), {"op": "signal", "data": blob})
        # A host's signal to a peer it does not have goes nowhere.
        await h.send({"op": "signal", "peer": 9999, "data": blob})
        await h.send({"op": "ping"})
        self.assertEqual(await h.recv(), {"op": "pong"})

        c.writer.close()
        self.assertEqual(await h.recv(), {"op": "peer_left", "peer": joined["peer"]})

    async def test_managed_credentials_and_provider_failure(self):
        self.args.cf_key_id = "f" * 32
        self.args.cf_key_token = "test-token"
        response = {"iceServers": [{"urls": ["stun:stun.example:3478"]},
                    {"urls": ["turn:relay.example:3478?transport=udp", "turns:relay.example:5349?transport=tcp"],
                     "username": "temporary", "credential": "temporary-password"}]}
        with unittest.mock.patch("urllib.request.urlopen") as fetch:
            fetch.return_value.__enter__.return_value.read.return_value = json.dumps(response).encode()
            host, hosted = await self.host()
            self.assertEqual(hosted["ice"], {"stun": ["stun.example:3478"], "turn": [
                {"url": "relay.example:3478", "user": "temporary", "pass": "temporary-password"}]})
            guest = await self.connect()
            fetch.side_effect = OSError("unavailable")
            await guest.send({"op": "join", "v": 1, "id": "kc-00000000000000bb", "code": hosted["code"]})
            self.assertEqual((await guest.recv())["error"], "relay_unavailable")
            self.assertEqual(len(next(iter(self.server.hosts)).peers), 0)
            host.writer.close()
            guest.writer.close()

    async def test_bad_code_and_errors(self):
        c = await self.connect()
        await c.send({"op": "join", "v": 1, "id": "kc-00000000000000bb", "code": "ZZZZ-ZZZZ"})
        self.assertEqual((await c.recv())["error"], "bad_code")
        self.assertIsNone(await c.recv())  # closed
        for message, reason in (({"op": "join", "v": 2, "id": "kc-00000000000000bb", "code": "x"}, "version"),
                                ({"op": "join", "v": 1, "id": "../etc", "code": "x"}, "bad_request"),
                                ({"op": "signal", "data": "AA=="}, "bad_request"),
                                ({"op": "host", "v": 1, "id": "kc-00000000000000aa", "max": 99}, "bad_request")):
            c = await self.connect()
            await c.send(message)
            self.assertEqual((await c.recv())["error"], reason, message)
        c = await self.connect()
        await c.send(b"this is not json\n")
        self.assertEqual((await c.recv())["error"], "bad_request")
        c = await self.connect()
        await c.send(b"x" * (coopserver.MAX_LINE + 10) + b"\n")
        self.assertEqual((await c.recv())["error"], "bad_request")
        # Deep nesting within the line limit: some Pythons raise RecursionError, not ValueError.
        c = await self.connect()
        await c.send(b"[" * 8000 + b"]" * 8000 + b"\n")
        self.assertEqual((await c.recv())["error"], "bad_request")

    async def test_three_person_limit_rejects_third_guest_and_allows_replacement(self):
        self.assertEqual(coopserver.MAX_PEERS, 2)
        invalid, reply = await self.host(peers=3)
        self.assertEqual(reply["error"], "bad_request")
        h, hosted = await self.host(peers=2)
        guests = []
        for suffix in (1, 2):
            guest = await self.connect()
            await guest.send({"op": "join", "v": 1, "id": "kc-%016x" % suffix, "code": hosted["code"]})
            self.assertEqual((await guest.recv())["op"], "joined")
            await h.recv()
            guests.append(guest)
        extra = await self.connect()
        await extra.send({"op": "join", "v": 1, "id": "kc-0000000000000003", "code": hosted["code"]})
        self.assertEqual((await extra.recv())["error"], "host_full")
        guests[0].writer.close()
        self.assertEqual((await h.recv())["op"], "peer_left")
        replacement = await self.connect()
        await replacement.send({"op": "join", "v": 1, "id": "kc-0000000000000004", "code": hosted["code"]})
        self.assertEqual((await replacement.recv())["op"], "joined")
        self.assertEqual((await h.recv())["op"], "peer")
        for client in (invalid, h, guests[1], extra, replacement):
            client.writer.close()
            await client.writer.wait_closed()
        await guests[0].writer.wait_closed()

    async def test_full_lock_reissue_and_host_left(self):
        h, hosted = await self.host(peers=1)
        code = hosted["code"]
        c1 = await self.connect()
        await c1.send({"op": "join", "v": 1, "id": "kc-0000000000000001", "code": code})
        self.assertEqual((await c1.recv())["op"], "joined")
        await h.recv()
        c2 = await self.connect()
        await c2.send({"op": "join", "v": 1, "id": "kc-0000000000000002", "code": code})
        self.assertEqual((await c2.recv())["error"], "host_full")

        await h.send({"op": "reissue"})
        again = await h.recv()
        self.assertEqual(again["op"], "hosted")
        self.assertNotEqual(again["code"], code)
        c3 = await self.connect()
        await c3.send({"op": "join", "v": 1, "id": "kc-0000000000000003", "code": code})
        self.assertEqual((await c3.recv())["error"], "bad_code")  # the old code is dead

        await h.send({"op": "lock", "on": True})
        c1.writer.close()
        await h.recv()  # peer_left
        c4 = await self.connect()
        await c4.send({"op": "join", "v": 1, "id": "kc-0000000000000004", "code": again["code"]})
        self.assertEqual((await c4.recv())["error"], "host_full")
        await h.send({"op": "lock", "on": False})
        c5 = await self.connect()
        await c5.send({"op": "join", "v": 1, "id": "kc-0000000000000005", "code": again["code"]})
        self.assertEqual((await c5.recv())["op"], "joined")
        await h.recv()

        h.writer.close()
        self.assertEqual(await c5.recv(), {"op": "host_left"})
        c6 = await self.connect()
        await c6.send({"op": "join", "v": 1, "id": "kc-0000000000000006", "code": again["code"]})
        self.assertEqual((await c6.recv())["error"], "bad_code")  # the code died with the host

    async def test_join_rate_limit(self):
        self.server.limits.join_rate = 6
        reasons = []
        for i in range(12):
            c = await self.connect()
            await c.send({"op": "join", "v": 1, "id": "kc-%016x" % i, "code": "ZZZZZZZZ"})
            reasons.append((await c.recv())["error"])
        self.assertIn("rate_limited", reasons)
        self.assertEqual(reasons[0], "bad_code")

    async def test_code_expiry(self):
        self.server.limits.code_ttl = 0
        h, hosted = await self.host()
        for session in self.server.hosts:
            session.code_expires = time.monotonic() - 1
        self.server.expire_codes(time.monotonic())
        self.assertEqual(await h.recv(), {"op": "expired"})
        c = await self.connect()
        await c.send({"op": "join", "v": 1, "id": "kc-00000000000000bb", "code": hosted["code"]})
        self.assertEqual((await c.recv())["error"], "bad_code")


class Udp(asyncio.DatagramProtocol):
    def __init__(self):
        self.queue = asyncio.Queue()

    def datagram_received(self, data, addr):
        self.queue.put_nowait((data, addr))


class RelayTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.port = free_port(socket.SOCK_DGRAM)
        low = free_port(socket.SOCK_DGRAM)
        self.relay = tr.TurnRelay(tr.RelayConfig(secret="s3cret", listen_host="127.0.0.1", listen_port=self.port,
                                                 relay_bind="127.0.0.1", relay_ports=(low, low),
                                                 allow_private_peers=True, max_per_user=1))
        await self.relay.start()
        loop = asyncio.get_running_loop()
        self.client_t, self.client = await loop.create_datagram_endpoint(Udp, local_addr=("127.0.0.1", 0))
        self.peer_t, self.peer = await loop.create_datagram_endpoint(Udp, local_addr=("127.0.0.1", 0))

    async def asyncTearDown(self):
        self.client_t.close()
        self.peer_t.close()
        self.relay.close()

    async def request(self, method, attrs, key=None):
        tid = os.urandom(12)
        self.client_t.sendto(tr.build(method, tid, attrs, key), ("127.0.0.1", self.port))
        data, _ = await asyncio.wait_for(self.client.queue.get(), 3)
        msg = tr.parse(data)
        self.assertIsNotNone(msg)
        self.assertEqual(msg.tid, tid)
        return msg

    def error_code(self, msg):
        value = msg.get(tr.A_ERROR_CODE)
        return value[2] * 100 + value[3] if value else None

    async def test_binding(self):
        msg = await self.request(tr.BINDING, [])
        self.assertEqual(msg.cls, tr.SUCCESS)
        mapped = tr.decode_xor_address(msg.get(tr.A_XOR_MAPPED_ADDRESS))
        self.assertEqual(mapped, self.client_t.get_extra_info("sockname"))

    async def test_allocate_permission_send_data(self):
        transport = tr.attr(tr.A_REQUESTED_TRANSPORT, bytes([17, 0, 0, 0]))
        first = await self.request(tr.ALLOCATE, [transport])
        self.assertEqual(self.error_code(first), 401)
        realm, nonce = first.get(tr.A_REALM), first.get(tr.A_NONCE)
        user, password = tr.make_turn_credentials("s3cret", 600)
        key = hashlib.md5(("%s:%s:%s" % (user, realm.decode(), password)).encode()).digest()
        auth = [tr.attr(tr.A_USERNAME, user.encode()), tr.attr(tr.A_REALM, realm), tr.attr(tr.A_NONCE, nonce)]

        wrong = hashlib.md5(("%s:%s:%s" % (user, realm.decode(), "nope")).encode()).digest()
        self.assertEqual(self.error_code(await self.request(tr.ALLOCATE, [transport] + auth, wrong)), 401)

        ok = await self.request(tr.ALLOCATE, [transport] + auth, key)
        self.assertEqual(ok.cls, tr.SUCCESS, self.error_code(ok))
        self.assertTrue(tr.check_integrity(ok, key))
        relay_addr = tr.decode_xor_address(ok.get(tr.A_XOR_RELAYED_ADDRESS))
        self.assertEqual(relay_addr[0], "127.0.0.1")

        # A second allocation on the same 5-tuple is a mismatch.
        self.assertEqual(self.error_code(await self.request(tr.ALLOCATE, [transport] + auth, key)), 437)

        peer_addr = self.peer_t.get_extra_info("sockname")
        # Without a permission nothing is relayed.
        self.client_t.sendto(tr.build(tr.SEND | tr.INDICATION, os.urandom(12),
                                      [tr.xor_address(tr.A_XOR_PEER_ADDRESS, *peer_addr), tr.attr(tr.A_DATA, b"early")]),
                             ("127.0.0.1", self.port))
        perm = await self.request(tr.CREATE_PERMISSION, [tr.xor_address(tr.A_XOR_PEER_ADDRESS, *peer_addr)] + auth, key)
        self.assertEqual(perm.cls, tr.SUCCESS)
        self.client_t.sendto(tr.build(tr.SEND | tr.INDICATION, os.urandom(12),
                                      [tr.xor_address(tr.A_XOR_PEER_ADDRESS, *peer_addr), tr.attr(tr.A_DATA, b"hello")]),
                             ("127.0.0.1", self.port))
        data, src = await asyncio.wait_for(self.peer.queue.get(), 3)
        self.assertEqual(data, b"hello")
        self.assertEqual(src, relay_addr)

        self.peer_t.sendto(b"back", relay_addr)
        data, _ = await asyncio.wait_for(self.client.queue.get(), 3)
        indication = tr.parse(data)
        self.assertEqual(indication.type, tr.DATA | tr.INDICATION)
        self.assertEqual(indication.get(tr.A_DATA), b"back")
        self.assertEqual(tr.decode_xor_address(indication.get(tr.A_XOR_PEER_ADDRESS)), peer_addr)

        # Channels: bind, then ChannelData both ways.
        bind = await self.request(tr.CHANNEL_BIND, [tr.attr(tr.A_CHANNEL_NUMBER, struct.pack("!HH", 0x4001, 0)),
                                                    tr.xor_address(tr.A_XOR_PEER_ADDRESS, *peer_addr)] + auth, key)
        self.assertEqual(bind.cls, tr.SUCCESS)
        self.client_t.sendto(struct.pack("!HH", 0x4001, 3) + b"abc\x00", ("127.0.0.1", self.port))
        data, _ = await asyncio.wait_for(self.peer.queue.get(), 3)
        self.assertEqual(data, b"abc")
        self.peer_t.sendto(b"xyz", relay_addr)
        data, _ = await asyncio.wait_for(self.client.queue.get(), 3)
        self.assertEqual(data, struct.pack("!HH", 0x4001, 3) + b"xyz")

        refresh = await self.request(tr.REFRESH, [tr.attr(tr.A_LIFETIME, struct.pack("!I", 0))] + auth, key)
        self.assertEqual(refresh.cls, tr.SUCCESS)
        self.assertEqual(self.relay.stats["allocations_now"], 0)
        self.assertGreaterEqual(self.relay.stats["bytes_to_peer"], 8)

    async def allocate(self):
        """An allocation for the client socket; returns the auth attributes and key."""
        transport = tr.attr(tr.A_REQUESTED_TRANSPORT, bytes([17, 0, 0, 0]))
        first = await self.request(tr.ALLOCATE, [transport])
        realm, nonce = first.get(tr.A_REALM), first.get(tr.A_NONCE)
        user, password = tr.make_turn_credentials("s3cret", 600)
        key = hashlib.md5(("%s:%s:%s" % (user, realm.decode(), password)).encode()).digest()
        auth = [tr.attr(tr.A_USERNAME, user.encode()), tr.attr(tr.A_REALM, realm), tr.attr(tr.A_NONCE, nonce)]
        ok = await self.request(tr.ALLOCATE, [transport] + auth, key)
        self.assertEqual(ok.cls, tr.SUCCESS, self.error_code(ok))
        return auth, key

    async def test_permissions_and_channels_per_allocation_are_capped(self):
        auth, key = await self.allocate()
        cap = tr.MAX_PEERS_PER_ALLOCATION
        peers = [tr.xor_address(tr.A_XOR_PEER_ADDRESS, "198.51.%d.%d" % (i // 250, i % 250 + 1), 9)
                 for i in range(cap + 1)]
        self.assertEqual(self.error_code(await self.request(tr.CREATE_PERMISSION, peers + auth, key)), 508)
        ok = await self.request(tr.CREATE_PERMISSION, peers[:cap] + auth, key)
        self.assertEqual(ok.cls, tr.SUCCESS, self.error_code(ok))
        again = await self.request(tr.CREATE_PERMISSION, peers[:2] + auth, key)  # a refresh is not growth
        self.assertEqual(again.cls, tr.SUCCESS, self.error_code(again))
        self.assertEqual(self.error_code(await self.request(tr.CREATE_PERMISSION, peers[cap:] + auth, key)), 508)
        allocation = next(iter(self.relay.allocations.values()))
        self.assertEqual(len(allocation.permissions), cap)
        for n in range(cap):
            bind = await self.request(tr.CHANNEL_BIND, [tr.attr(tr.A_CHANNEL_NUMBER, struct.pack("!HH", 0x4000 + n, 0)),
                                                        tr.xor_address(tr.A_XOR_PEER_ADDRESS, "198.51.0.1", 1000 + n)]
                                      + auth, key)
            self.assertEqual(bind.cls, tr.SUCCESS, self.error_code(bind))
        extra = await self.request(tr.CHANNEL_BIND, [tr.attr(tr.A_CHANNEL_NUMBER, struct.pack("!HH", 0x4000 + cap, 0)),
                                                     tr.xor_address(tr.A_XOR_PEER_ADDRESS, "198.51.0.1", 2000)]
                                   + auth, key)
        self.assertEqual(self.error_code(extra), 508)
        self.assertEqual(len(allocation.channels), cap)

    async def test_expired_credentials(self):
        transport = tr.attr(tr.A_REQUESTED_TRANSPORT, bytes([17, 0, 0, 0]))
        first = await self.request(tr.ALLOCATE, [transport])
        realm, nonce = first.get(tr.A_REALM), first.get(tr.A_NONCE)
        user = "%d:old" % (int(time.time()) - 10)
        password = base64.b64encode(hmac.new(b"s3cret", user.encode(), hashlib.sha1).digest()).decode()
        key = hashlib.md5(("%s:%s:%s" % (user, realm.decode(), password)).encode()).digest()
        auth = [tr.attr(tr.A_USERNAME, user.encode()), tr.attr(tr.A_REALM, realm), tr.attr(tr.A_NONCE, nonce)]
        self.assertEqual(self.error_code(await self.request(tr.ALLOCATE, [transport] + auth, key)), 401)

    async def test_private_peers_refused_by_default(self):
        self.relay.config.allow_private_peers = False
        self.relay.config.relay_public_ip = "203.0.113.5"
        self.assertFalse(self.relay._peer_allowed("192.168.1.10"))
        self.assertFalse(self.relay._peer_allowed("127.0.0.1"))
        self.assertTrue(self.relay._peer_allowed("203.0.113.5"))
        self.assertTrue(self.relay._peer_allowed("8.8.8.8"))
        self.assertFalse(self.relay._peer_allowed("224.0.0.1"))

    def test_parse_rejects_garbage(self):
        self.assertIsNone(tr.parse(b""))
        self.assertIsNone(tr.parse(b"\x00\x01\x00\x04" + tr.MAGIC_BYTES + b"x" * 12))  # length past the end
        good = tr.build(tr.BINDING, b"t" * 12, [])
        self.assertIsNotNone(tr.parse(good))
        bad = bytearray(good)
        bad[-1] ^= 0xFF  # fingerprint broken
        self.assertIsNone(tr.parse(bytes(bad)))


class CheckEndpointTest(unittest.TestCase):
    def test_a_reply_that_is_not_an_object_is_a_clean_failure(self):
        import io as _io
        import check_endpoint
        for reply in (b"[]\n", b"42\n", b'"hosted"\n'):
            with self.assertRaises(RuntimeError):
                check_endpoint.exchange(_io.BytesIO(reply), "hosted")
        self.assertEqual("hosted", check_endpoint.exchange(_io.BytesIO(b'{"op": "hosted"}\n'), "hosted")["op"])


if __name__ == "__main__":
    unittest.main()
