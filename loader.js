// Runs inside picos.png once it is opened as a page.
"use strict";

// windows-1252 characters outside Latin-1, listed by byte from 0x80. Zero marks
// the five undefined bytes, which browsers decode to the same-numbered control.
const PICOS_1252 = [
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
];

// Turn the text the HTML parser made of our bytes back into those bytes.
function picosTextToBytes(text, newlines) {
    const byteOf = new Uint8Array(65536);
    for (let i = 0; i < 256; i++) byteOf[i] = i;
    PICOS_1252.forEach((code, i) => { if (code) byteOf[code] = 0x80 + i; });
    byteOf[0xFFFD] = 0; // the parser replaces NUL with U+FFFD

    const isCR = atob(newlines.cr);
    const out = new Uint8Array(text.length + newlines.crlf.length);
    let pos = 0, line = 0, nextCRLF = 0;
    for (let i = 0; i < text.length; i++) {
        const code = text.charCodeAt(i);
        if (code !== 10) {
            out[pos++] = byteOf[code];
        } else {
            if (line === newlines.crlf[nextCRLF]) {
                out[pos++] = 13;
                out[pos++] = 10;
                nextCRLF++;
            } else {
                out[pos++] = isCR.charCodeAt(line >> 3) >> (line & 7) & 1 ? 13 : 10;
            }
            line++;
        }
    }
    return out.subarray(0, pos);
}

// Get our own bytes: the whole file over http, or from disk (where fetch is
// blocked) everything after the page, which is all the loader needs.
async function picosReadSelf() {
    const holder = document.querySelector("plaintext");
    let source;
    if (location.protocol.startsWith("http")) {
        try {
            const response = await fetch(location.href);
            if (response.ok) source = { how: "fetch", bytes: new Uint8Array(await response.arrayBuffer()) };
        } catch (e) { /* offline or blocked: the parsed text still works */ }
    }
    source ??= { how: "text", bytes: picosTextToBytes(holder.textContent, PICOS.newlines) };
    holder.remove();
    return source;
}

// Plain JS because crypto.subtle is missing on http pages other than localhost.
function picosSha256(bytes) {
    const K = new Uint32Array(64), H = new Uint32Array(8), w = new Uint32Array(64);
    for (let n = 2, i = 0; i < 64; n++) {
        let prime = true;
        for (let f = 2; f * f <= n; f++) if (n % f === 0) prime = false;
        if (!prime) continue;
        if (i < 8) H[i] = (n ** (1 / 2) % 1) * 2 ** 32;
        K[i++] = (n ** (1 / 3) % 1) * 2 ** 32;
    }
    const tail = new Uint8Array((bytes.length % 64 < 56 ? 64 : 128));
    const whole = bytes.length - bytes.length % 64;
    tail.set(bytes.subarray(whole));
    tail[bytes.length % 64] = 0x80;
    const tailView = new DataView(tail.buffer);
    tailView.setUint32(tail.length - 8, Math.floor(bytes.length / 2 ** 29));
    tailView.setUint32(tail.length - 4, bytes.length << 3);

    const block = (view, at) => {
        for (let i = 0; i < 16; i++) w[i] = view.getUint32(at + i * 4);
        for (let i = 16; i < 64; i++) {
            const x = w[i - 15], y = w[i - 2];
            w[i] = w[i - 16] + w[i - 7]
                + ((x >>> 7 | x << 25) ^ (x >>> 18 | x << 14) ^ x >>> 3)
                + ((y >>> 17 | y << 15) ^ (y >>> 19 | y << 13) ^ y >>> 10);
        }
        let [a, b, c, d, e, f, g, h] = H;
        for (let i = 0; i < 64; i++) {
            const t1 = h + ((e >>> 6 | e << 26) ^ (e >>> 11 | e << 21) ^ (e >>> 25 | e << 7)) + (e & f ^ ~e & g) + K[i] + w[i] | 0;
            const t2 = ((a >>> 2 | a << 30) ^ (a >>> 13 | a << 19) ^ (a >>> 22 | a << 10)) + (a & b ^ a & c ^ b & c) | 0;
            h = g; g = f; f = e; e = d + t1 | 0; d = c; c = b; b = a; a = t1 + t2 | 0;
        }
        H[0] += a; H[1] += b; H[2] += c; H[3] += d; H[4] += e; H[5] += f; H[6] += g; H[7] += h;
    };
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
    for (let at = 0; at < whole; at += 64) block(view, at);
    for (let at = 0; at < tail.length; at += 64) block(tailView, at);
    return Array.from(H, x => x.toString(16).padStart(8, "0")).join("");
}

// Unpack the ZIP at the end of `bytes`. The front of the file may be missing, so
// offsets are corrected by where the central directory really is.
async function picosUnzip(bytes, largest = Infinity) {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
    const end = bytes.length - 22; // build.py writes no ZIP comment
    if (end < 0 || view.getUint32(end, true) !== 0x06054B50) throw new Error("the file is cut short or was re-encoded");
    let at = end - view.getUint32(end + 12, true);
    const shift = at - view.getUint32(end + 16, true);

    const files = {};
    for (let n = view.getUint16(end + 10, true); n > 0; n--) {
        const method = view.getUint16(at + 10, true);
        const size = view.getUint32(at + 20, true);
        const nameLength = view.getUint16(at + 28, true);
        const name = new TextDecoder().decode(bytes.subarray(at + 46, at + 46 + nameLength));
        const local = view.getUint32(at + 42, true) + shift;
        const start = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
        const packed = bytes.subarray(start, start + size);
        if (method === 0) {
            files[name] = packed;
        } else {
            const stream = new Blob([packed]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
            try {
                const pieces = [], reader = stream.getReader();
                for (let next, total = 0; !(next = await reader.read()).done; pieces.push(next.value)) {
                    if ((total += next.value.length) > largest) throw new Error("too large"); // a small ZIP can unpack to a huge file
                }
                files[name] = picosPicture.join(pieces);
            } catch (e) {
                throw new Error(name + " is damaged");
            }
        }
        at += 46 + nameLength + view.getUint16(at + 30, true) + view.getUint16(at + 32, true);
    }
    return files;
}

async function picosMain() {
    // Drop the PNG header bytes the parser took for text.
    for (const node of [...document.body.childNodes]) if (node.nodeType === Node.TEXT_NODE) node.remove();
    const source = await picosReadSelf();
    if (location.hash === "#test") window.picosSource = source; // for test_3_load.py

    picosStatus("Unpacking...");
    const files = await picosUnzip(source.bytes);
    for (const [name, digest] of Object.entries(PICOS.sha256)) {
        if (!files[name] || picosSha256(files[name]) !== digest) throw new Error(name + " is damaged");
    }

    window.PICOS_ID = PICOS.sha256;
    picosPicture.source = source.bytes;
    picosCartridge.full = Boolean(files["extras.cpio.gz"]);
    picosPicture.page = new TextDecoder().decode(files["page.html"]);
    // Linux keeps all its files in memory, and gives them at most half of it.
    if (files["extras.cpio.gz"]) picosSettings.least = 512;
    picosSettings.load();
    await picosLock.ask().catch(e => { if (picosLock.info) throw e; }); // without storage, attach() says so
    const frozen = await picosOffer();
    picosStatus(frozen ? "Continuing..." : "Starting Linux...");
    window.emulator = picosBoot(files, frozen);
}

document.addEventListener("DOMContentLoaded", () =>
    picosMain().catch(e => { console.error(e); picosStatus("PicOS could not start: " + e.message); }));
