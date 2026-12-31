// Secret notes: text and files, encrypted with a password and hidden in the colours of a picture.
// The lowest bit of every colour holds one bit of: salt (16 bytes), iv (12), AES-GCM box.
// The box holds a length (4 bytes), a .tar, and zeros until the picture is full. So all of the
// picture looks like noise there, and nothing in the file says that there is a note.
"use strict";

const picosSecret = {
    USUAL: 1280, // pixels on the longer side
    LARGEST: 4096, // the same, when much has to fit
    AROUND: 16 + 12 + 16 + 4, // bytes: salt, iv, the box's own checksum, length

    predict(kind, left, up, corner) {
        if (kind === 0) return 0;
        if (kind === 1) return left;
        if (kind === 2) return up;
        if (kind === 3) return left + up >> 1;
        const l = Math.abs(up - corner), u = Math.abs(left - corner), c = Math.abs(left + up - 2 * corner);
        return l <= u && l <= c ? left : u <= c ? up : corner;
    },

    // Our own PNG writer and reader: some browsers change a canvas's colours a little, against tracking.
    async encode({ width, height, rgb }) {
        const line = width * 3, raw = new Uint8Array((line + 1) * height);
        for (let y = 0, i = 0, out = 0; y < height; y++) {
            raw[out++] = 4;
            for (let x = 0; x < line; x++, i++) {
                raw[out++] = rgb[i] - this.predict(4, x < 3 ? 0 : rgb[i - 3], y ? rgb[i - line] : 0, y && x >= 3 ? rgb[i - line - 3] : 0);
            }
        }
        const chunk = (name, data) => {
            const kind = new TextEncoder().encode(name), size = new Uint8Array(4), sum = new Uint8Array(4);
            new DataView(size.buffer).setUint32(0, data.length);
            new DataView(sum.buffer).setUint32(0, picosPicture.crc(kind, data));
            return picosPicture.join([size, kind, data, sum]);
        };
        const head = new Uint8Array(13), view = new DataView(head.buffer);
        view.setUint32(0, width);
        view.setUint32(4, height);
        head.set([8, 2], 8); // 8 bits each of red, green and blue
        const packed = new Uint8Array(await picosSnapshot.pipe(raw, new CompressionStream("deflate")).arrayBuffer());
        return picosPicture.join([Uint8Array.of(0x89, 0x50, 0x4E, 0x47, 13, 10, 26, 10), chunk("IHDR", head), chunk("IDAT", packed), chunk("IEND", new Uint8Array())]);
    },

    // { width, height, rgb }, or null when no note of ours can be in there
    async decode(bytes) {
        const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length), packed = [];
        if (bytes.length < 33 || view.getUint32(0) !== 0x89504E47) return null;
        const width = view.getUint32(16), height = view.getUint32(20), each = { 2: 3, 6: 4 }[bytes[25]];
        if (bytes[24] !== 8 || !each || bytes[28] || !width || !height || Math.max(width, height) > this.LARGEST) return null;
        for (let at = 33; at + 12 <= bytes.length;) {
            const size = view.getUint32(at);
            if (view.getUint32(at + 4) === 0x49444154) packed.push(bytes.subarray(at + 8, at + 8 + size)); // IDAT
            at += 12 + size;
        }
        const line = width * each, raw = await picosPicture.inflate(picosPicture.join(packed), "deflate", (line + 1) * height).catch(() => null);
        if (raw?.length !== (line + 1) * height) return null;
        const all = new Uint8Array(line * height), rgb = new Uint8Array(width * height * 3);
        for (let y = 0, i = 0, from = 0; y < height; y++) {
            const kind = raw[from++];
            for (let x = 0; x < line; x++, i++) {
                all[i] = raw[from++] + this.predict(kind, x < each ? 0 : all[i - each], y ? all[i - line] : 0, y && x >= each ? all[i - line - each] : 0);
            }
        }
        for (let i = 0, out = 0; i < all.length; i += each) for (let c = 0; c < 3; c++) rgb[out++] = all[i + c];
        return { width, height, rgb };
    },

    // The cover's colours, large enough for `size` bytes
    async cover(file, size) {
        const bitmap = await picosPicture.open(file), area = bitmap.width * bitmap.height, longest = Math.max(bitmap.width, bitmap.height);
        const scale = Math.max(Math.min(1, this.USUAL / longest), Math.sqrt((size + this.AROUND + 1) * 8 / 3 / area));
        const width = Math.ceil(bitmap.width * scale), height = Math.ceil(bitmap.height * scale);
        if (Math.max(width, height) > this.LARGEST) {
            const most = area * (this.LARGEST / longest) ** 2 * 3 / 8;
            throw new Error(`that is too much for this picture, which has room for about ${(most / 1e6).toFixed(1)} MB`);
        }
        const draw = Object.assign(document.createElement("canvas"), { width, height }).getContext("2d");
        draw.fillStyle = "#fff"; // behind anything see-through
        draw.fillRect(0, 0, width, height);
        draw.imageSmoothingQuality = "high";
        draw.drawImage(bitmap, 0, 0, width, height);
        const pixels = draw.getImageData(0, 0, width, height).data, rgb = new Uint8Array(width * height * 3);
        for (let i = 0, out = 0; i < pixels.length; i += 4) for (let c = 0; c < 3; c++) rgb[out++] = pixels[i + c];
        return { width, height, rgb };
    },

    // `files` are { name, data }. Gives the PNG's bytes.
    async hide(file, note, files, password) {
        const tar = picosTar([{ path: "/note.txt", mode: 0o644, data: new TextEncoder().encode(note) },
            ...files.map(f => ({ path: "/files/" + f.name, mode: 0o644, data: f.data }))]);
        const picture = await this.cover(file, tar.length), { rgb } = picture;
        const inside = new Uint8Array((rgb.length >> 3) - this.AROUND + 4);
        new DataView(inside.buffer).setUint32(0, tar.length);
        inside.set(tar, 4);
        const salt = crypto.getRandomValues(new Uint8Array(16)), { key } = await picosLock.derive(password, salt);
        const { iv, box } = await picosLock.seal(inside, "secret note", key), all = picosPicture.join([salt, iv, box]);
        for (let i = 0; i < all.length * 8; i++) rgb[i] = rgb[i] & 254 | all[i >> 3] >> (i & 7) & 1;
        return this.encode(picture);
    },

    // { note, files }
    async find(bytes, password) {
        if (bytes[0] !== 0x89 || bytes[1] !== 0x50) throw new Error("This is not a PNG. If it was one, an app changed it on the way, and the note is gone.");
        const nothing = "Nothing opens. The password is wrong, there is no note in this picture, or an app changed the picture on the way.";
        const picture = await this.decode(bytes);
        if (!picture || picture.rgb.length >> 3 < this.AROUND) throw new Error(nothing);
        const { rgb } = picture, all = new Uint8Array(rgb.length >> 3);
        for (let i = 0; i < all.length * 8; i++) all[i >> 3] |= (rgb[i] & 1) << (i & 7);
        const { key } = await picosLock.derive(password, all.slice(0, 16));
        const inside = await picosLock.open({ iv: all.slice(16, 28), box: all.subarray(28) }, "secret note", key).catch(() => { throw new Error(nothing); });
        const found = picosUntar(inside.subarray(4, 4 + new DataView(inside.buffer).getUint32(0)));
        return {
            note: new TextDecoder().decode(found.find(f => f.path === "/note.txt")?.data ?? new Uint8Array()),
            files: found.filter(f => f.path !== "/note.txt").map(f => ({ name: this.plain(f.path), data: f.data })),
        };
    },

    // Names from strangers become file names
    plain: path => path.split("/").pop().replace(/[\x00-\x1f\x7f\\]/g, "_").replace(/^[.-]+/, "") || "file",

    row: (text, control) => picosElement("label", {}, picosElement("span", { textContent: text }), control),

    pictureInput(file, accept) {
        const input = picosElement("input", { type: "file", name: "picture", accept, required: true });
        if (file) {
            const holder = new DataTransfer();
            holder.items.add(file);
            input.files = holder.files;
        }
        return input;
    },

    // `file` may be a picture that was chosen before.
    hidePanel(file) {
        const message = picosElement("p", { className: "small", id: "made" });
        const picture = this.pictureInput(file, "image/*"), note = picosElement("textarea", { name: "note", rows: 5 });
        const files = picosElement("input", { type: "file", name: "files", multiple: true });
        const [one, two] = ["one", "two"].map(name => picosElement("input", { type: "password", name, autocomplete: "new-password" }));
        const make = picosElement("button", { id: "make", textContent: "Hide it" });
        const form = picosElement("form", {}, this.row("Picture", picture), this.row("Note", note), this.row("Files", files),
            this.row("Password", one), this.row("Once more", two), make);
        form.onsubmit = async e => {
            e.preventDefault();
            if (!note.value && !files.files.length) return message.textContent = "Write a note, or choose files.";
            if (one.value.length < 8) return message.textContent = "Use at least 8 characters for the password.";
            if (one.value !== two.value) return message.textContent = "The two passwords are not the same.";
            make.disabled = true;
            message.textContent = "Hiding it...";
            try {
                const inside = [];
                for (const f of files.files) inside.push({ name: f.name, data: new Uint8Array(await f.arrayBuffer()) });
                const made = await this.hide(picture.files[0], note.value, inside, one.value);
                const name = picture.files[0].name.replace(/\.[^.]*$/, "") + ".png";
                picosUI.download(name, made);
                message.textContent = `Saved as ${name} (${(made.length / 1e6).toFixed(1)} MB). Send it as a file, and tell the password some other way.`;
            } catch (error) { message.textContent = "Nothing was made: " + error.message; }
            make.disabled = false;
        };
        return picosUI.panel("Hide a secret note",
            picosElement("p", { textContent: "The note and files are encrypted, then hidden in the colours of a picture. It looks the same as before." }),
            picosElement("p", { className: "small", textContent: "It is made here and sent nowhere. Apps that shrink pictures destroy the note. "
                + "Do not share the original too: next to it, the changes show. Nobody can recover a forgotten password." }),
            form, message);
    },

    openPanel(file) {
        const message = picosElement("p", { className: "small", id: "made" }), inside = picosElement("div", { id: "secret" });
        const picture = this.pictureInput(file, "image/png"), password = picosElement("input", { type: "password", name: "password", autocomplete: "off" });
        const open = picosElement("button", { id: "open-it", textContent: "Open" });
        const form = picosElement("form", {}, this.row("Picture", picture), this.row("Password", password), open);
        form.onsubmit = async e => {
            e.preventDefault();
            open.disabled = true;
            inside.replaceChildren();
            message.textContent = "Looking...";
            try {
                const { note, files } = await this.find(new Uint8Array(await picture.files[0].arrayBuffer()), password.value);
                message.textContent = "";
                if (note) inside.append(picosElement("pre", { textContent: note }));
                if (files.length) inside.append(this.fileList(files, message));
            } catch (error) { message.textContent = error.message; }
            open.disabled = false;
        };
        return picosUI.panel("Open a secret note",
            picosElement("p", { textContent: "Choose the picture as it was sent to you, and type its password." }), form, inside, message);
    },

    fileList(files, message) {
        const keep = picosElement("button", { id: "keep-all", textContent: "Put them in /mnt/secret", onclick: async () => {
            keep.disabled = true;
            try {
                for (const f of files) await picosStore.add("/secret/" + f.name, f.data);
                await picosStore.save();
                message.textContent = "They are in /mnt/secret, no longer behind this password.";
            } catch (e) { message.textContent = "Not all were kept: " + e.message; }
        } });
        return picosElement("div", {}, picosElement("ul", {}, ...files.map(f => picosElement("li", {},
            picosElement("button", { textContent: "Save", onclick: () => picosUI.download(f.name, f.data) }),
            picosElement("span", { textContent: `${f.name} (${f.data.length.toLocaleString("en")} bytes)` })))), keep);
    },
};
