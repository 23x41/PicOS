// The controls around the screen: toolbar, settings, files, snapshots, touch buttons.
"use strict";

const picosSettings = {
    least: 128, // MB of memory this edition needs
    values: { volume: 100, size: "fit", look: "plain", memory: 256, network: "off", relay: "", touch: "auto", chime: "on", start: "menu" },
    load() {
        try {
            Object.assign(this.values, JSON.parse(localStorage.getItem("picos") || "{}"));
        } catch (e) { console.warn("settings", e); }
        this.values.memory = Math.max(this.values.memory, this.least);
        return this.values;
    },
    set(name, value) {
        this.values[name] = value;
        try {
            localStorage.setItem("picos", JSON.stringify(this.values));
        } catch (e) { picosNotice("Settings will not be kept: " + e.message); }
        picosUI.apply();
    },
};

// Make every sound go through one volume control.
const picosVolume = { gains: [], level: 1 };
if (window.AudioContext) {
    window.AudioContext = class extends AudioContext {
        #gain;
        constructor(...args) {
            super(...args);
            this.#gain = this.createGain();
            this.#gain.gain.value = picosVolume.level;
            this.#gain.connect(super.destination);
            picosVolume.gains.push(this.#gain);
        }
        get destination() { return this.#gain || super.destination; }
    };
}

// element("button", { textContent: "Hi" }, child, ...)
function picosElement(tag, props = {}, ...children) {
    const el = Object.assign(document.createElement(tag), props);
    el.append(...children);
    return el;
}

const picosUI = {
    emulator: null,
    changed: false, // a setting that needs a restart was changed

    start(emulator) {
        this.emulator = emulator;
        const button = (id, label, title, action) => picosElement("button", {
            id, textContent: label, title,
            onclick: e => {
                e.currentTarget.blur(); // or Space and Enter would press it again
                Promise.resolve(action()).catch(error => { console.error(error); picosNotice(label + ": " + error.message); });
            },
        });
        this.bar = picosElement("nav", { id: "bar" },
            button("b-files", "Files", "Move files in and out of /mnt", () => this.files()),
            button("b-settings", "Settings", "Sound, screen, memory, network", () => this.settings()),
            ...(picosPicture.source ? [button("b-picture", "Picture", "Make a PicOS with your own picture as its cover", () => picosPicture.panel())] : []),
            ...(picosStore.visiting ? [button("b-home", "Leave", "Back to your own PicOS. Nothing of this machine is kept", () => this.restart())]
                : [button("b-freeze", "Freeze", "Keep the whole machine as it is now, to resume later", () => this.freeze())]),
            ...(picosPicture.source ? [button("b-send", "Send", "Make a picture with this whole machine in it, for someone else to go on with", () => picosMachine.panel())] : []),
            button("b-mouse", "Mouse", "Give the mouse to PicOS. Esc gives it back", () => emulator.lock_mouse()),
            button("b-full", "Full screen", "Fill the screen", () => this.fullScreen()));
        document.body.append(this.bar, this.touchButtons());

        let hiding;
        const show = () => {
            this.bar.classList.add("show");
            clearTimeout(hiding);
            hiding = setTimeout(() => this.bar.classList.remove("show"), 2500);
        };
        for (const event of ["mousemove", "pointerdown"]) addEventListener(event, () => {
            if (!document.pointerLockElement) show();
        });
        document.querySelector("#screen > canvas").addEventListener("click", () => emulator.lock_mouse());

        addEventListener("dragover", e => e.preventDefault());
        addEventListener("drop", e => {
            e.preventDefault();
            this.dropped([...e.dataTransfer.files]).catch(error => picosNotice(error.message));
        });
        this.apply();
    },

    apply() {
        const v = picosSettings.values, root = document.documentElement;
        root.dataset.size = v.size;
        root.dataset.look = v.look;
        root.dataset.touch = v.touch === "auto" ? (matchMedia("(pointer: coarse)").matches ? "on" : "off") : v.touch;
        picosVolume.level = v.volume / 100;
        for (const gain of picosVolume.gains) gain.gain.value = picosVolume.level;
    },

    fullScreen() {
        if (document.fullscreenElement) return document.exitFullscreen();
        // Holding on to Esc lets games use it. Only Chromium can.
        return document.documentElement.requestFullscreen().then(() => navigator.keyboard?.lock?.(["Escape"]));
    },

    // While a panel is open the keyboard belongs to it, not to Linux.
    panel(title, ...content) {
        const dialog = picosElement("dialog", {}, picosElement("h2", { textContent: title }), ...content,
            picosElement("button", { className: "done", textContent: "Done", onclick: () => dialog.close() }));
        this.emulator.keyboard_set_enabled(false);
        dialog.addEventListener("close", () => {
            dialog.remove();
            this.emulator.keyboard_set_enabled(true);
        });
        document.body.append(dialog);
        dialog.showModal();
        return dialog;
    },

    settings() {
        const v = picosSettings.values;
        const row = (label, control) => picosElement("label", {}, picosElement("span", { textContent: label }), control);
        const restart = picosElement("p", { hidden: !this.changed },
            "Changes to memory, network and what to start with need a restart. ",
            picosElement("button", { textContent: "Restart now", onclick: () => this.restart() }));
        const choice = (name, options, needsRestart) => {
            const select = picosElement("select", {
                name, onchange: () => {
                    picosSettings.set(name, typeof v[name] === "number" ? Number(select.value) : select.value);
                    if (needsRestart) restart.hidden = !(this.changed = true);
                    relay.hidden = v.network !== "relay";
                },
            }, ...Object.entries(options).map(([value, text]) => picosElement("option", { value, textContent: text })));
            select.value = String(v[name]);
            return select;
        };
        const relay = row("Relay address", picosElement("input", {
            name: "relay", value: v.relay, placeholder: "wisp://127.0.0.1:8086/password/", spellcheck: false,
            onchange: e => {
                const address = e.target.value.trim();
                e.target.setCustomValidity(/^wisps?:\/\/[^\/\s]+\/\S*$/.test(address) || !address ? "" : "Starts with wisp:// or wisps://");
                if (!e.target.reportValidity()) return;
                picosSettings.set("relay", address);
                restart.hidden = !(this.changed = true);
            },
        }));
        relay.hidden = v.network !== "relay";
        this.panel("Settings",
            row("Volume", picosElement("input", { name: "volume", type: "range", min: 0, max: 150, value: v.volume,
                oninput: e => picosSettings.set("volume", Number(e.target.value)) })),
            row("Screen", choice("size", { fit: "As large as fits", 1: "Original size", 2: "Double size" })),
            row("Look", choice("look", { plain: "Plain", crt: "Old monitor", green: "Green screen", amber: "Amber screen", ice: "Penguin ice", night: "Northern lights", snow: "Snowfall" })),
            row("Start sound", choice("chime", { on: "On", off: "Off" })),
            row("Start with", choice("start", { menu: "The menu", desktop: "The desktop" }, true)),
            row("Touch buttons", choice("touch", { auto: "On touch screens", on: "Always", off: "Never" })),
            row("Memory", choice("memory", { ...(picosSettings.least < 512 && { 128: "128 MB", 256: "256 MB" }), 512: "512 MB", 1024: "1 GB" }, true)),
            row("Network", choice("network", { off: "Off", tabs: "Between PicOS tabs in this browser",
                web: "Websites that allow it", relay: "Internet through a relay" }, true)),
            relay, restart,
            picosElement("p", { className: "small", textContent: "For the whole internet, take picos-relay.py out of this file "
                + "(rename it to .zip), run it on your computer, and paste the address it prints." }));
    },

    async restart() {
        await picosStore.save();
        location.reload();
    },

    async files() {
        const list = picosElement("ul");
        const dialog = this.panel("Files in /mnt",
            picosElement("p", { className: "small", textContent: "Drop files anywhere on the page to add them. "
                + (picosStore.visiting ? "This machine is a visitor: save what you want to keep." : "They are kept in this browser.") }),
            list,
            picosElement("p", {},
                picosElement("input", { type: "file", multiple: true, onchange: async e => {
                    await this.receive(e.target.files);
                    await fill();
                } }),
                picosElement("button", { textContent: "Save all as one .tar", onclick: () => this.exportAll() }),
                ...(picosStore.visiting ? [] : [picosElement("button", { id: "b-lock", textContent: "Password...", onclick: () => { dialog.close(); this.password(); } })])));
        const fill = async () => {
            const files = [...(await picosStore.list()).values()].filter(f => !f.dir);
            list.replaceChildren(...files.map(f => picosElement("li", {},
                picosElement("button", { textContent: "Save", onclick: () => this.download(f.path.split("/").pop(), f.data) }),
                ...(picosCartridge.kindOf(f.path) ? [picosElement("button", { className: "to-cartridge", textContent: "Cartridge",
                    onclick: () => { dialog.close(); picosCartridge.panel(f); } })] : []),
                picosElement("span", { textContent: `${f.path.slice(1)} (${f.data.length.toLocaleString("en")} bytes)` }))));
            if (!files.length) list.append(picosElement("li", { textContent: "Nothing here yet." }));
        };
        await fill();
        return dialog;
    },

    password() {
        const locked = Boolean(picosLock.info), message = picosElement("p", { className: "small" });
        const field = (label, name) => picosElement("label", {}, picosElement("span", { textContent: label }),
            picosElement("input", { type: "password", name, autocomplete: "new-password" }));
        const form = picosElement("form", {}, field(locked ? "New password" : "Password", "one"), field("Once more", "two"),
            picosElement("button", { textContent: locked ? "Change it" : "Lock my files" }));
        const attempt = async (password, done) => {
            message.textContent = "Working...";
            try {
                await picosLock.change(password);
                message.textContent = done;
            } catch (e) { message.textContent = "Nothing was changed: " + e.message; }
        };
        form.onsubmit = e => {
            e.preventDefault();
            const { one, two } = form.elements;
            if (one.value.length < 8) message.textContent = "Use at least 8 characters.";
            else if (one.value !== two.value) message.textContent = "The two are not the same.";
            else attempt(one.value, "Locked. PicOS asks for it at every start.");
        };
        this.panel("Password for your files",
            picosElement("p", { textContent: locked ? "Your files in this browser are encrypted."
                : "Encrypts /mnt and any frozen machine in this browser. PicOS then asks for the password at every start." }),
            picosElement("p", { className: "small", textContent: "Nobody can recover a forgotten password: the files are lost. "
                + "Changing it here also removes a frozen machine. Settings, such as the relay address, are not encrypted." }),
            form,
            ...(locked ? [picosElement("button", { id: "unlock-all", textContent: "Remove the password", onclick: () => attempt(null, "The password is gone. Files are kept as they are.") })] : []),
            message);
    },

    // Three notes at the start. Browsers stay silent until the person has done something on the page.
    chime() {
        if (picosSettings.values.chime !== "on" || !window.AudioContext) return;
        const audio = new AudioContext();
        if (audio.state !== "running") return audio.close();
        [523, 659, 988].forEach((pitch, i) => {
            const note = new OscillatorNode(audio, { type: "triangle", frequency: pitch }), loud = new GainNode(audio, { gain: 0 });
            const at = audio.currentTime + 0.05 + i * 0.13;
            loud.gain.setValueAtTime(0.18, at);
            loud.gain.exponentialRampToValueAtTime(0.001, at + 0.6);
            note.connect(loud).connect(audio.destination);
            note.start(at);
            note.stop(at + 0.6);
        });
        return setTimeout(() => audio.close(), 1500);
    },

    download(name, data) {
        const link = picosElement("a", { href: URL.createObjectURL(new Blob([data])), download: name });
        link.click();
        setTimeout(() => URL.revokeObjectURL(link.href), 60000);
    },

    // One picture alone may be a game, a frozen machine, or meant as a cover, so ask
    async dropped(files) {
        const [file] = files;
        if (files.length !== 1 || !picosPicture.isPicture(file) || document.querySelector("dialog")) return this.receive(files);
        const bytes = new Uint8Array(await file.arrayBuffer()), game = await picosCartridge.read(bytes);
        if (game) return picosCartridge.ask(game, file);
        const machine = window.PICOS_ID && await picosMachine.read(bytes);
        if (machine) return picosMachine.ask(machine, file);
        return picosPicture.source ? picosPicture.panel(file) : this.receive(files);
    },

    async receive(files) {
        const names = [];
        for (const file of files) {
            const data = new Uint8Array(await file.arrayBuffer());
            const game = await picosCartridge.read(data);
            if (game) {
                await picosCartridge.install(game);
                names.push(`${game.title} (in the menu: ${game.kind.menu})`);
            } else if (file.name === "picos-files.tar") {
                for (const f of picosUntar(data)) await picosStore.put(f.path, f.data, f.mode);
                names.push("everything in " + file.name);
            } else {
                // Add-on packs go where 'packs' and every start install them from.
                const pack = file.name.endsWith(".picpack");
                await picosStore.put((pack ? "/packs/" : "/") + file.name, data);
                names.push(pack ? file.name + " (type 'packs' to install it now)" : "/mnt/" + file.name);
            }
        }
        await picosStore.save();
        if (names.length) picosNotice("Added " + names.join(", "));
    },

    async exportAll() {
        this.download("picos-files.tar", picosTar([...(await picosStore.list()).values()].filter(f => !f.dir)));
    },

    // Calls work(state) while the machine stands still
    async paused(work) {
        const running = this.emulator.is_running();
        if (running) await this.emulator.stop();
        try {
            return await work(await this.emulator.save_state());
        } finally {
            if (running) this.emulator.run();
        }
    },

    async freeze() {
        picosNotice("Freezing...");
        await this.paused(state => picosSnapshot.save(state));
        picosNotice("Frozen. PicOS will offer to continue from here next time.");
    },

    touchButtons() {
        const pad = picosElement("div", { id: "touch" });
        // Label, then the key's scancode (e0 marks the arrow keys)
        for (const [label, ...codes] of [["\u2190", 0xe0, 0x4b], ["\u2191", 0xe0, 0x48], ["\u2193", 0xe0, 0x50], ["\u2192", 0xe0, 0x4d],
            ["Esc", 1], ["Enter", 0x1c], ["Open", 0x39], ["Fire", 0x1d]]) {
            const release = codes.map(c => c === 0xe0 ? c : c | 0x80);
            const button = picosElement("button", { textContent: label });
            button.addEventListener("pointerdown", e => {
                e.preventDefault();
                button.setPointerCapture(e.pointerId);
                this.emulator.keyboard_send_scancodes(codes);
            });
            for (const event of ["pointerup", "pointercancel"]) button.addEventListener(event, () => this.emulator.keyboard_send_scancodes(release));
            pad.append(button);
        }
        // v86 takes what a phone's keyboard types into this
        const typing = picosElement("textarea", { className: "phone_keyboard", autocapitalize: "off", spellcheck: false });
        pad.append(picosElement("button", { textContent: "Keys", onclick: () => typing.focus() }), typing);
        return pad;
    },
};

// Asks whether to continue from the frozen machine. Resolves to what picosBoot takes, or null.
async function picosOffer() {
    const info = await picosSnapshot.info().catch(() => null);
    if (!info) return null;
    return new Promise(resolve => {
        const answer = async use => {
            dialog.remove();
            resolve(use ? await picosSnapshot.load() : null);
        };
        const dialog = picosElement("dialog", { id: "offer", oncancel: e => { e.preventDefault(); answer(false); } },
            picosElement("h2", { textContent: "Welcome back" }),
            picosElement("p", { textContent: "PicOS was frozen on " + new Date(info.time).toLocaleString() + ". Files in /mnt stay as they are now." }),
            picosElement("button", { id: "continue", textContent: "Continue", onclick: () => answer(true) }),
            picosElement("button", { id: "fresh", textContent: "Start fresh", onclick: () => answer(false) }),
            picosElement("button", { textContent: "Forget it", onclick: () => picosSnapshot.clear().then(() => answer(false)) }));
        document.body.append(dialog);
        dialog.showModal();
    });
}

// Just enough of the tar format for our own exports, which Linux can open too.
function picosTar(files) {
    const encode = text => new TextEncoder().encode(text), blocks = [];
    for (const f of files) {
        const head = new Uint8Array(512), path = encode(f.path.slice(1));
        const put = (at, text) => head.set(encode(text), at);
        const octal = (n, width) => n.toString(8).padStart(width - 1, "0") + "\0";
        let cut = 0;
        if (path.length > 100) { // long paths are split at a slash
            cut = path.indexOf(47, path.length - 101);
            if (cut < 0 || cut > 155) throw new Error("name too long: " + f.path);
            head.set(path.subarray(0, cut), 345);
            cut++;
        }
        head.set(path.subarray(cut), 0);
        put(100, octal(f.mode & 0o777, 8) + octal(0, 8) + octal(0, 8) + octal(f.data.length, 12) + octal(Date.now() / 1000 | 0, 12));
        put(148, "        0");
        put(257, "ustar\x0000");
        put(148, octal(head.reduce((a, b) => a + b, 0), 7) + " ");
        blocks.push(head, f.data, new Uint8Array(-f.data.length & 511));
    }
    blocks.push(new Uint8Array(1024));
    const out = new Uint8Array(blocks.reduce((n, b) => n + b.length, 0));
    let at = 0;
    for (const b of blocks) { out.set(b, at); at += b.length; }
    return out;
}

function picosUntar(data) {
    const files = [];
    for (let at = 0; at + 512 <= data.length && data[at];) {
        const text = (from, size) => new TextDecoder().decode(data.subarray(at + from, at + from + size)).split("\0")[0];
        const size = parseInt(text(124, 12), 8), prefix = text(345, 155);
        if (!(size >= 0) || at + 512 + size > data.length) throw new Error("this .tar is damaged");
        const path = "/" + (prefix ? prefix + "/" : "") + text(0, 100);
        const type = text(156, 1);
        if (type === "0" || type === "") files.push({ path, mode: parseInt(text(100, 8), 8), data: data.slice(at + 512, at + 512 + size) });
        at += 512 + (size + 511 & ~511);
    }
    return files;
}
