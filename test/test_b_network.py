"""Networking: between tabs, and through picos-relay.py, which guards the local network."""
import http.server, subprocess, sys, threading, time

from browser import ROOT, SLOW, browser, for_each_browser, run, server, wait_shell


def start(d, url, **values):
    """Store settings, then open PicOS with them."""
    d.get(url + "/nothing")  # a page of the same origin
    d.execute_script("localStorage.setItem('picos', JSON.stringify(arguments[0]))", {"memory": 128, **values})
    d.get(url + "/picos.html")
    wait_shell(d)


def address(d):
    end = time.time() + 30 * SLOW
    while not (found := run(d, "ifconfig eth0 | sed -n 's/.*addr:\\([0-9.]*\\) .*/\\1/p'").strip()):
        assert time.time() < end, "no address: " + run(d, "network; ifconfig -a")
        time.sleep(1)
    return found


def between_tabs(d, url):
    start(d, url, network="tabs")
    first, one = d.current_window_handle, address(d)
    run(d, "echo hello from the first tab > /mnt/hi.txt; share")
    d.switch_to.new_window("window")
    start(d, url, network="tabs")
    two = address(d)
    assert one != two and two.startswith("10.5.0."), (one, two)
    name = "pic" + one.split(".")[-1]
    ping = run(d, f"ping -c 2 {name}")
    assert " 0% packet loss" in ping, ping
    got = run(d, f"get {name}/hi.txt 2>&1; cat /mnt/hi.txt")
    assert "hello from the first tab" in got, got
    d.close()
    d.switch_to.window(first)


def through_relay(d, url, site):
    for lan in (True, False):
        relay = subprocess.Popen([sys.executable, ROOT / "picos-relay.py", "--port", "0", "--password", "test-password",
                                  *["--allow-lan"] * lan], stdout=subprocess.PIPE, text=True)
        try:
            start(d, url, network="relay", relay=next(line.strip() for line in relay.stdout if "wisp://" in line))
            assert address(d) == "192.168.86.100"
            # Linux keeps 127.x to itself; make it go out through the relay like any other
            run(d, "ip addr del 127.0.0.1/8 dev lo; echo 1 > /proc/sys/net/ipv4/conf/eth0/route_localnet; ip route add 127.0.0.2 via 192.168.86.1")
            if lan:
                names = run(d, "nslookup localhost 192.168.86.1")
                assert "127.0.0.1" in names, names
                got = run(d, f"cd /tmp; wget -q -O big http://{site}/ 2>&1; wc -c < big; tail -n 1 big", 60)
                assert got == "3000009\nthe end\n", got
            else:
                got = run(d, f"wget -T 8 -q -O - http://{site}/ 2>&1 | wc -c", 40)
                assert int(got) < 200, "the relay let PicOS onto the local network: " + got
        finally:
            relay.terminate()


class Site(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = b"x" * 3_000_000 + b"\nthe end\n"
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a): pass


def check(name):
    # An address of this computer other than 127.0.0.1, still not visible outside
    site = http.server.ThreadingHTTPServer(("127.0.0.2", 0), Site)
    threading.Thread(target=site.serve_forever, daemon=True).start()
    with server(ROOT / "dist") as url, browser(name) as d:
        between_tabs(d, url)
        through_relay(d, url, f"127.0.0.2:{site.server_port}")
    return f"PASS network, {name}: tabs shared a file; the relay fetched 3 MB, and kept PicOS off the local network"


if __name__ == "__main__":
    for_each_browser(check)
