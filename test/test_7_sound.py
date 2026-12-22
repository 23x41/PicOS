"""Doom's music and effects reach the browser's audio output, and keep time.

Records what the Sound Blaster sends to the page. SHOTS=dir also saves a WAV."""
import array, base64, math, os, tempfile, time, wave
from pathlib import Path
from selenium.webdriver.common.action_chains import ActionChains
from selenium.webdriver.common.keys import Keys
from browser import ROOT, browser, for_each_browser, press, wait_screen, wait_shell, wait_view

# Added as a page script: Firefox runs WebDriver scripts in a sandbox of their own.
RECORD = """window.rec = []; window.rate = 0;
emulator.add_listener('dac-tell-sampling-rate', r => { window.rate = r; });
emulator.add_listener('dac-send-data', d => rec.push([Float32Array.from(d[0]), Float32Array.from(d[1])]));
window.take = () => { const n = rec.reduce((a, r) => a + r[0].length, 0), out = new Int16Array(n * 2); let i = 0;
for (const [l, r] of rec) for (let j = 0; j < l.length; j++) { out[i++] = l[j] * 32767; out[i++] = r[j] * 32767; }
window.rec = []; let s = ''; const b = new Uint8Array(out.buffer);
for (let k = 0; k < b.length; k += 32768) s += String.fromCharCode(...b.subarray(k, k + 32768));
return [rate, btoa(s), emulator.speaker_adapter.audio_context.state]; };"""
TAKE = "return window.take()"


def loudness(samples):
    return math.sqrt(sum(x * x for x in samples) / max(len(samples), 1))


def check(name):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp, browser(name) as d:
        page = Path(tmp) / "picos.html"
        page.write_bytes((ROOT / "dist/picos.png").read_bytes())
        d.get(page.as_uri())
        wait_shell(d)
        d.execute_script("const s = document.createElement('script'); s.textContent = arguments[0]; document.head.append(s)", RECORD)

        def play(options, fire):
            ActionChains(d, duration=20).send_keys("doom -warp 1 1 " + options).send_keys(Keys.ENTER).perform()
            wait_view(d, lambda v: v[0] and v[1] > 30, "level 1")
            time.sleep(2)
            d.execute_script(TAKE)
            start = time.time()
            for _ in range(3 if fire else 0):
                press(d, Keys.CONTROL)
            time.sleep(max(0, start + 6 - time.time()))
            rate, data, state = d.execute_script(TAKE)
            took = time.time() - start
            samples = array.array("h", base64.b64decode(data))
            if os.environ.get("SHOTS"):
                with wave.open(f"{os.environ['SHOTS']}/{name}{options.replace(' ', '')}.wav", "wb") as w:
                    w.setparams((2, 2, int(rate), 0, "NONE", ""))
                    w.writeframes(samples.tobytes())
            press(d, Keys.F10, "y")
            wait_view(d, lambda v: not v[0], "back to text")
            assert state == "running", state
            assert rate == 22050, rate
            return loudness(samples), len(samples) / 2 / rate / took

        (music, *paces), (effects, *more), (silence, *most) = play("-nosfx", False), play("-nomusic", True), play("-nomusic", False)
        paces += more + most
        report = f"music {music:.0f}, effects {effects:.0f}, silence {silence:.0f}, pace " + " ".join(f"{p:.2f}" for p in paces)
        assert music > 100 and effects > 100 and silence < 20, report
        assert all(0.85 < p < 1.15 for p in paces), report
    return f"PASS sound, {name}: {report}"


for_each_browser(check)
