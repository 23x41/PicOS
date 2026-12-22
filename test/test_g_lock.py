"""Files locked with a password: unreadable in the browser's storage, back with the password, and back to plain."""
import time
from selenium.webdriver.common.keys import Keys

from browser import ROOT, browser, for_each_browser, page, run, server, wait_shell
from test_a_page import click, wait_page

# Everything in the browser's database, as one string of bytes
STORED = """void (async () => {
    let all = "";
    const text = async v => { if (v instanceof Blob) v = new Uint8Array(await v.arrayBuffer()); if (v instanceof ArrayBuffer) v = new Uint8Array(v);
        if (v instanceof Uint8Array) for (let i = 0; i < v.length; i += 8192) all += String.fromCharCode(...v.subarray(i, i + 8192));
        else if (v && typeof v === "object") for (const [k, x] of Object.entries(v)) { all += k; await text(x); } else all += v; };
    for (const name of picosStore.db.objectStoreNames) await text(await picosStore.request(picosStore.db.transaction(name).objectStore(name).getAll()));
    window.stored = all;
})()"""


def stored(d):
    page(d, "window.stored = ''; " + STORED)
    return wait_page(d, "window.eval('window.stored')", "cannot read the storage")


def lock(d, password):
    click(d, "#b-files")
    click(d, "#b-lock")
    for name in ("one", "two"):
        d.find_element("css selector", f"dialog [name={name}]").send_keys(password)
    d.find_element("css selector", "dialog [name=two]").send_keys(Keys.ENTER)
    wait_page(d, "[...document.querySelectorAll('dialog p')].some(p => p.textContent.startsWith('Locked'))", "did not lock")
    click(d, "dialog .done")


def unlock(d, password):
    wait_page(d, "document.querySelector('#unlock')", "no question for the password")
    field = d.find_element("css selector", "#unlock input")
    field.clear()
    field.send_keys(password, Keys.ENTER)


def check(name):
    with server(ROOT / "dist") as url, browser(name) as d:
        d.get(url + "/picos.html")
        wait_shell(d, 60)
        run(d, "mkdir /mnt/deep; echo very-secret-words > /mnt/deep/hidden-name.txt; echo gone > /mnt/old; sleep 1")
        time.sleep(1.5)
        assert "very-secret-words" in stored(d) and "hidden-name" in stored(d)
        lock(d, "a good password")
        run(d, "echo more-secret-words > /mnt/second.txt; rm /mnt/old; sleep 1")
        time.sleep(1.5)
        for word in ("secret-words", "hidden-name", "second"):
            assert word not in stored(d), word + " can still be read"

        d.refresh()
        unlock(d, "a bad password")
        wait_page(d, "document.querySelector('#unlock .small')?.textContent.includes('not the password')", "took a wrong password")
        assert not page(d, "Boolean(window.emulator)")
        unlock(d, "a good password")
        wait_shell(d, 60)
        assert run(d, "cd /mnt; cat deep/hidden-name.txt second.txt; ls old 2>&1 | wc -l; ls; cd").split() == [
            "very-secret-words", "more-secret-words", "1", "deep", "second.txt"]

        # A second tab that does not know of a change must not write
        page(d, "picosLock.info = { ...picosLock.info, salt: new Uint8Array(16) }")
        run(d, "echo x > /mnt/from-old-tab; sleep 1")
        wait_page(d, "[...document.querySelectorAll('.notice')].some(n => n.textContent.includes('another tab'))", "wrote with an old lock")

        d.refresh()
        unlock(d, "a good password")
        wait_shell(d, 60)
        assert "from-old-tab" not in run(d, "ls /mnt")
        page(d, "void picosUI.freeze().then(() => window.froze = 'ok', e => window.froze = String(e))")
        assert wait_page(d, "window.eval('window.froze')", "did not freeze", 60) == "ok"
        d.refresh()
        unlock(d, "a good password")
        wait_page(d, "document.querySelector('#continue')", "no offer to continue")
        click(d, "#continue")
        wait_page(d, "window.emulator?.is_running()", "did not continue")
        time.sleep(0.5)
        page(d, "void picosLock.change(null).then(() => window.plain = 'ok', e => window.plain = String(e))")
        assert wait_page(d, "window.eval('window.plain')", "still locked") == "ok"
        assert "very-secret-words" in stored(d)
        d.refresh()
        wait_shell(d, 60)
        assert "more-secret-words" in run(d, "cat /mnt/second.txt")
    return f"PASS lock, {name}: files and frozen machine encrypted, wrong password refused, old tab kept out, unlocked again"


if __name__ == "__main__":
    for_each_browser(check)
