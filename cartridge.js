// Games as pictures of a cartridge: a PNG, and after it a ZIP with the game and cartridge.json.
// Dropped on PicOS it plays, after asking. Renamed to .zip it unpacks.
"use strict";

const picosCartridge = {
    LARGEST: 32 << 20, // bytes of game
    full: false, // the Full edition has more players
    kinds: {
        gb: { what: "Game Boy game", folder: "/gameboy/", menu: "Games, Game Boy" },
        ...Object.fromEntries(["z3", "z5", "z8"].map(ending => [ending,
            { what: "Text adventure", folder: "/adventure/", menu: "Games, Text adventures", full: true }])),
        wad: { what: "Doom levels", folder: "/wads/", menu: "Games, Doom levels", full: true },
    },

    ending: name => name.slice(name.lastIndexOf(".") + 1).toLowerCase(),
    kindOf(name) { return Object.hasOwn(this.kinds, this.ending(name)) ? this.kinds[this.ending(name)] : null; },
    // Names from strangers become file names, and go on a command line
    plain: title => title.normalize("NFKD").replace(/[^A-Za-z0-9 _-]+/g, "").replace(/ +/g, " ").trim().replace(/^-+/, "").slice(0, 40).trim() || "game",

    // { title, name, data, kind }, or null when `bytes` are not a cartridge
    async read(bytes) {
        if (bytes[0] !== 0x89 || bytes[1] !== 0x50) return null;
        let files;
        try {
            files = await picosUnzip(bytes, this.LARGEST);
        } catch (e) { return null; }
        if (!files["cartridge.json"]) return null;
        let about, data;
        try {
            about = JSON.parse(new TextDecoder().decode(files["cartridge.json"]));
            data = Object.hasOwn(files, about.file) && files[about.file];
        } catch (e) { /* data stays empty */ }
        if (!data || typeof about.title !== "string" || picosSha256(data) !== about.sha256) throw new Error("this cartridge is damaged");
        const kind = this.kindOf(about.file);
        if (!kind) throw new Error("this cartridge needs a newer PicOS");
        const title = about.title.slice(0, 60);
        return { title, name: this.plain(title) + "." + this.ending(about.file), data, kind };
    },

    // One file for a ZIP, as picosPicture.zip takes them
    async entry(name, data) {
        const packed = new Uint8Array(await picosSnapshot.pipe(data, new CompressionStream("deflate-raw")).arrayBuffer());
        const path = new TextEncoder().encode(name), local = new Uint8Array(30), line = new Uint8Array(46);
        const common = (view, at) => { // from the version needed up to the name's length; the date is 2026-01-01
            [20, 0, 8, 0, 46 << 9 | 1 << 5 | 1].forEach((value, i) => view.setUint16(at + i * 2, value, true));
            [picosPicture.crc(data), packed.length, data.length].forEach((value, i) => view.setUint32(at + 10 + i * 4, value, true));
            view.setUint16(at + 22, path.length, true);
        };
        const localView = new DataView(local.buffer), lineView = new DataView(line.buffer);
        localView.setUint32(0, 0x04034B50, true);
        common(localView, 4);
        lineView.setUint32(0, 0x02014B50, true);
        lineView.setUint16(4, 20, true);
        common(lineView, 6);
        return [picosPicture.join([local, path, packed]), picosPicture.join([line, path])];
    },

    async make(title, file, data, label) {
        const name = this.plain(title) + "." + this.ending(file);
        const canvas = await this.draw(title, this.kindOf(file), label);
        const png = new Uint8Array(await (await new Promise(resolve => canvas.toBlob(resolve, "image/png"))).arrayBuffer());
        const about = new TextEncoder().encode(JSON.stringify({ picos: 1, title, file: name, sha256: picosSha256(data) }));
        const entries = [await this.entry("cartridge.json", about), await this.entry(name, data)];
        return picosPicture.join([png, picosPicture.zip(entries, png.length)]);
    },

    // The cartridge itself: the label is the person's picture, or a night scene that differs per title.
    async draw(title, kind, label) {
        const canvas = picosElement("canvas", { width: 640, height: 720 }), c = canvas.getContext("2d");
        let seed = 7;
        for (const letter of title) seed = Math.imul(seed, 31) + letter.codePointAt(0) >>> 0;
        const random = () => (seed = Math.imul(seed, 1664525) + 1013904223 >>> 0) / 2 ** 32;
        const hue = Math.floor(random() * 360);
        const box = (x, y, w, h, r, fill) => { c.fillStyle = fill; c.beginPath(); c.roundRect(x, y, w, h, r); c.fill(); };

        box(20, 20, 600, 680, [44, 44, 14, 14], `hsl(${hue} 32% 22%)`);
        box(28, 28, 584, 660, [38, 38, 10, 10], `hsl(${hue} 34% 36%)`);
        for (let y = 48; y < 106; y += 18) box(150, y, 340, 8, 4, `hsl(${hue} 34% 26%)`); // grip
        for (let x = 130; x < 510; x += 40) box(x, 664, 24, 36, 3, "#d9b45a"); // contacts
        box(64, 124, 512, 520, 18, "#10142a");

        c.save();
        c.beginPath();
        c.roundRect(76, 136, 488, 400, 10);
        c.clip();
        if (label) {
            const picture = await createImageBitmap(label).catch(() => { throw new Error("this browser cannot open that picture"); });
            const scale = Math.max(488 / picture.width, 400 / picture.height), w = picture.width * scale, h = picture.height * scale;
            c.imageSmoothingEnabled = scale < 2; // small pictures keep their pixels
            c.drawImage(picture, 320 - w / 2, 336 - h / 2, w, h);
        } else {
            const sky = c.createLinearGradient(0, 136, 0, 480);
            sky.addColorStop(0, "#0b0d1a");
            sky.addColorStop(1, `hsl(${hue} 60% 55%)`);
            c.fillStyle = sky;
            c.fillRect(76, 136, 488, 400);
            c.fillStyle = "#fff";
            for (let i = 0; i < 60; i++) c.fillRect(76 + random() * 488, 136 + random() * 200, 3, 3);
            c.fillStyle = "#ffecbe";
            c.beginPath();
            c.arc(160 + random() * 320, 230, 46, 0, 7);
            c.fill();
            for (const [base, light] of [[430, 30], [480, 18]]) {
                c.fillStyle = `hsl(${hue} 35% ${light}%)`;
                c.beginPath();
                c.moveTo(76, 536);
                for (let x = 76; x <= 604; x += 40) c.lineTo(x, base - random() * 90);
                c.lineTo(604, 536);
                c.fill();
            }
        }
        c.restore();

        c.textAlign = "center";
        c.fillStyle = "#fff";
        let size = 40;
        do c.font = `bold ${size}px monospace`; while (c.measureText(title).width > 470 && --size > 12);
        c.fillText(title, 320, 584, 480);
        c.fillStyle = "#a3abcf";
        c.font = "20px monospace";
        c.fillText(kind.what + " - drop me on PicOS", 320, 622, 480);
        return canvas;
    },

    // Puts the game where the menu finds it, never over another file. Returns its path in Linux.
    async install(game) {
        const there = await picosStore.list(), dot = game.name.lastIndexOf(".");
        for (let n = 1; ; n++) {
            const path = game.kind.folder + game.name.slice(0, dot) + (n > 1 ? " " + n : "") + game.name.slice(dot), old = there.get(path);
            if (old && (old.dir || picosSha256(old.data) !== picosSha256(game.data))) continue;
            if (!old) await picosStore.put(path, game.data);
            await picosStore.save();
            return "/mnt" + path;
        }
    },

    // Asks guest/cartridge, on the serial port, to play it. Resolves to "playing", "busy" or "" (no answer).
    play(path) {
        const emulator = picosUI.emulator;
        return new Promise(resolve => {
            let heard = "";
            const done = answer => {
                clearTimeout(waiting);
                emulator.remove_listener("serial0-output-byte", listen);
                resolve(answer);
            };
            const listen = byte => {
                heard = (heard + String.fromCharCode(byte)).slice(-40);
                const answer = heard.match(/cartridge: (playing|busy)/);
                if (answer) done(answer[1]);
            };
            const waiting = setTimeout(() => done(""), 10000);
            emulator.add_listener("serial0-output-byte", listen);
            emulator.serial0_send(`(cartridge '${path}' &)\n`);
        });
    },

    // Someone dropped a cartridge: ask before anything runs.
    ask(game, file) {
        const missing = game.kind.full && !this.full, picture = picosElement("img", { className: "cartridge", src: URL.createObjectURL(file), alt: "" });
        const keep = async play => {
            dialog.close();
            const path = await this.install(game), answer = play ? await this.play(path) : "";
            if (answer !== "playing") picosNotice(`${answer === "busy" ? "Something else has the screen. " : ""}${game.title} is in the menu: ${game.kind.menu}`);
        };
        const button = (id, textContent, play) => picosElement("button", { id, textContent,
            onclick: () => keep(play).catch(e => picosNotice(game.title + ": " + e.message)) });
        const dialog = picosUI.panel(game.title, picture,
            picosElement("p", { textContent: `${game.kind.what}, ${game.data.length.toLocaleString("en")} bytes.` }),
            picosElement("p", { className: "small", textContent: missing ? "This one needs PicOS Full, which has the player for it."
                : "It runs inside PicOS only, and is kept in /mnt." }),
            ...(missing ? [] : [picosElement("p", {}, button("play-it", "Play it", true), button("keep-it", "Keep it for later", false))]));
        dialog.addEventListener("close", () => URL.revokeObjectURL(picture.src));
        return dialog;
    },

    // Make a cartridge from a game in /mnt.
    panel(file) {
        const name = file.path.split("/").pop(), message = picosElement("p", { className: "small", id: "made" });
        const title = picosElement("input", { name: "title", maxLength: 40, value: name.replace(/\.[^.]*$/, "").replace(/_/g, " ") });
        const label = picosElement("input", { name: "label", type: "file", accept: "image/*" });
        const preview = picosElement("p");
        const show = async () => {
            try {
                const canvas = await this.draw(title.value.trim() || "Game", this.kindOf(name), label.files[0]);
                canvas.className = "cartridge";
                preview.replaceChildren(canvas);
                message.textContent = "";
            } catch (e) { message.textContent = e.message; }
        };
        title.oninput = label.onchange = show;
        const make = picosElement("button", { id: "make", textContent: "Make it", onclick: async () => {
            make.disabled = true;
            try {
                const made = await this.make(title.value.trim() || "Game", name, file.data, label.files[0]), as = this.plain(title.value) + ".png";
                picosUI.download(as, made);
                message.textContent = `Saved as ${as}. Send it as a file: apps that shrink pictures take the game out.`;
            } catch (e) { message.textContent = "No cartridge was made: " + e.message; }
            make.disabled = false;
        } });
        const row = (text, control) => picosElement("label", {}, picosElement("span", { textContent: text }), control);
        show();
        return picosUI.panel("Make a cartridge",
            picosElement("p", { className: "small", textContent: "A picture with the game inside. Whoever drops it on PicOS can play it. "
                + "Saved games are not in it. Only pass on games that you may." }),
            row("Title", title), row("Label picture", label), preview, picosElement("p", {}, make), message);
    },
};
