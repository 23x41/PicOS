// Makes a new PicOS file with the person's own picture as its cover, all in this browser.
// The layout is the one build.py describes, and the page inside comes from page.html in the ZIP.
"use strict";

const picosPicture = {
    LARGEST: 1280, // pixels on the longer side
    source: null, // the bytes PicOS was started from, when they are known
    page: null, // page.html from the ZIP, without its data

    crc(...pieces) {
        this.table ??= Uint32Array.from({ length: 256 }, (_, n) => {
            for (let i = 0; i < 8; i++) n = n & 1 ? n >>> 1 ^ 0xEDB88320 : n >>> 1;
            return n;
        });
        let crc = -1;
        for (const bytes of pieces) for (let i = 0; i < bytes.length; i++) crc = this.table[(crc ^ bytes[i]) & 255] ^ crc >>> 8;
        return ~crc >>> 0;
    },

    join(pieces) {
        const out = new Uint8Array(pieces.reduce((n, p) => n + p.length, 0));
        let at = 0;
        for (const p of pieces) { out.set(p, at); at += p.length; }
        return out;
    },

    // Unpacks deflate, but no more than `largest` bytes: a small file can unpack to a huge one
    async inflate(packed, format, largest = Infinity) {
        const pieces = [], reader = new Blob([packed]).stream().pipeThrough(new DecompressionStream(format)).getReader();
        for (let next, total = 0; !(next = await reader.read()).done; pieces.push(next.value)) {
            if ((total += next.value.length) > largest) throw new Error("too large");
        }
        return this.join(pieces);
    },

    open: file => createImageBitmap(file).catch(() => { throw new Error("this browser cannot open that picture"); }),

    // The picture as a new PNG: smaller if it is large, and without what a camera notes, such as the place.
    async png(file) {
        const bitmap = await this.open(file);
        const scale = Math.min(1, this.LARGEST / Math.max(bitmap.width, bitmap.height));
        // The size is near the front of the file, where a "<" would open an HTML tag: then take a pixel less.
        for (let less = 0; less < 16; less++) {
            const canvas = document.createElement("canvas");
            canvas.width = Math.max(1, Math.round(bitmap.width * scale) - less);
            canvas.height = Math.max(1, Math.round(bitmap.height * scale) - less);
            const draw = canvas.getContext("2d");
            draw.imageSmoothingQuality = "high";
            draw.drawImage(bitmap, 0, 0, canvas.width, canvas.height);
            const blob = await new Promise(resolve => canvas.toBlob(resolve, "image/png"));
            if (!blob) break;
            const png = new Uint8Array(await blob.arrayBuffer());
            if (!png.subarray(0, 33).includes(60)) return png;
        }
        throw new Error("that picture cannot be a cover");
    },

    // The ZIP's entries as they are, still packed: [what goes before the directory, its line there]
    entries(bytes) {
        const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length), end = bytes.length - 22, found = [];
        let at = end - view.getUint32(end + 12, true);
        const shift = at - view.getUint32(end + 16, true);
        for (let n = view.getUint16(end + 10, true); n > 0; n--) {
            const next = at + 46 + view.getUint16(at + 28, true) + view.getUint16(at + 30, true) + view.getUint16(at + 32, true);
            const local = view.getUint32(at + 42, true) + shift;
            const size = 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true) + view.getUint32(at + 20, true);
            found.push([bytes.subarray(local, local + size), bytes.slice(at, next)]);
            at = next;
        }
        return found;
    },

    zip(entries, offset) {
        const directory = entries.map(([, line]) => line), end = new Uint8Array(22), view = new DataView(end.buffer);
        for (const [body, line] of entries) {
            new DataView(line.buffer).setUint32(42, offset, true);
            offset += body.length;
        }
        view.setUint32(0, 0x06054B50, true);
        view.setUint16(8, entries.length, true);
        view.setUint16(10, entries.length, true);
        view.setUint32(12, directory.reduce((n, line) => n + line.length, 0), true);
        view.setUint32(16, offset, true);
        return this.join([...entries.map(([body]) => body), ...directory, end]);
    },

    // What each line end after the page really is, as reading the page as text loses that.
    newlines(bytes) {
        const bits = [], crlf = [];
        let line = 0;
        for (let i = 0; i < bytes.length; i++) {
            if (bytes[i] !== 10 && bytes[i] !== 13) continue;
            if (line % 8 === 0) bits.push(0);
            if (bytes[i] === 13) {
                if (bytes[i + 1] === 10) { crlf.push(line); i++; } else bits[line >> 3] |= 1 << line % 8;
            }
            line++;
        }
        let text = "";
        for (let i = 0; i < bits.length; i += 8192) text += String.fromCharCode(...bits.slice(i, i + 8192));
        return { cr: btoa(text), crlf };
    },

    async make(file) {
        const png = await this.png(file), view = new DataView(png.buffer);
        const front = png.subarray(0, 33), chunks = []; // the signature and IHDR
        for (let at = 33; at < png.length;) {
            const next = at + 12 + view.getUint32(at), kind = String.fromCharCode(...png.subarray(at + 4, at + 8));
            if (kind === "IDAT" || kind === "IEND") chunks.push(png.subarray(at, next));
            at = next;
        }
        const image = this.join(chunks), entries = this.entries(this.source);
        const data = { sha256: PICOS.sha256 };
        const [before, after] = [this.page.slice(0, this.page.indexOf("/*DATA*/")), this.page.slice(this.page.indexOf("/*DATA*/") + 8)];
        const render = () => before + JSON.stringify(data) + after;

        // The ZIP depends on the page's length, and the page describes the ZIP. So choose the length first.
        data.newlines = this.newlines(this.join([image, this.zip(entries, 0)]));
        let room = render().length + 4096;
        const name = new TextEncoder().encode("tEXtPicOS\0"), length = new Uint8Array(4);
        do new DataView(length.buffer).setUint32(0, 6 + ++room); while (length.includes(60));
        const archive = this.zip(entries, front.length + 4 + name.length + room + 4 + image.length);
        data.newlines = this.newlines(this.join([image, archive]));

        // The checksum after the page must not hold a line end, as the table does not count it.
        for (data.nonce = 0; data.nonce < 1000; data.nonce++) {
            let page = render();
            if (page.length > room) break;
            const mark = page.lastIndexOf("<plain" + "text");
            page = new TextEncoder().encode(page.slice(0, mark) + " ".repeat(room - page.length) + page.slice(mark));
            const sum = new Uint8Array(4);
            new DataView(sum.buffer).setUint32(0, this.crc(name, page));
            if (!sum.includes(10) && !sum.includes(13)) return this.join([front, length, name, page, sum, image, archive]);
        }
        throw new Error("that picture cannot be a cover");
    },

    isPicture: file => file.type.startsWith("image/"),

    // `file` may be a picture that was dropped on the page.
    panel(file) {
        const message = picosElement("p", { className: "small", id: "made" }), preview = picosElement("img", { id: "cover", alt: "Your cover" });
        const make = picosElement("button", { id: "make", textContent: "Make it", onclick: async () => {
            make.disabled = true;
            message.textContent = "Making it...";
            try {
                const made = await this.make(file), name = file.name.replace(/\.[^.]*$/, "") + "-picos.png";
                picosUI.download(name, made);
                message.textContent = `Saved as ${name} (${(made.length / 1e6).toFixed(1)} MB). Rename it to .html to start it. `
                    + "Send it as a file: apps that shrink pictures take Linux out.";
            } catch (e) { message.textContent = "No picture was made: " + e.message; }
            make.disabled = false;
        } });
        const keep = picosElement("button", { id: "keep", textContent: "Put it in /mnt instead", onclick: () => {
            dialog.close();
            return picosUI.receive([file]);
        } });
        const instead = panel => () => {
            dialog.close();
            picosSecret[panel](file);
        };
        const show = chosen => {
            URL.revokeObjectURL(preview.src);
            file = chosen;
            preview.hidden = make.hidden = keep.hidden = !file;
            if (file) preview.src = URL.createObjectURL(file);
            message.textContent = "";
        };
        const dialog = picosUI.panel("Your picture, bootable",
            picosElement("p", { textContent: "Choose a picture, and get a PicOS that has it as its cover." }),
            picosElement("p", { className: "small", textContent: "It is made here and sent nowhere. Your files and settings are not in it, "
                + "and neither is what a camera notes in a photo, such as the place." }),
            picosElement("input", { type: "file", accept: "image/*", onchange: e => e.target.files[0] && show(e.target.files[0]) }),
            preview, picosElement("p", {}, make, keep), message,
            picosElement("p", { textContent: "A picture can also hold a secret note, behind a password." }),
            picosElement("button", { id: "hide-note", textContent: "Hide a note...", onclick: instead("hidePanel") }),
            picosElement("button", { id: "open-note", textContent: "Open a note...", onclick: instead("openPanel") }));
        dialog.addEventListener("close", () => URL.revokeObjectURL(preview.src));
        show(file);
        return dialog;
    },
};
