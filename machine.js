// The whole running computer as a picture: a PNG of its screen, and after it a ZIP with
// machine.json and state.gz. Dropped on another PicOS it goes on there, apart from that one's files.
"use strict";

const picosMachine = {
    DEVICES: 1, // raise it when picosBoot gives v86 other devices: then old states no longer fit
    MEMORY: [128, 256, 512, 1024],
    WAITING: "picos-visitor", // in sessionStorage: this tab restarts into a visiting machine
    memory: 0, // MB, of the machine that runs now

    // Everything else is inside the state, so any edition with the same v86 can go on with it.
    fits: () => [picosMachine.DEVICES, window.PICOS_ID["libv86.js"], window.PICOS_ID["v86.wasm"]].join(" "),

    async picture() {
        // v86 draws letters 9 pixels apart, but in the size that the page shows
        const text = document.querySelector("#screen > div"), before = text.style.font;
        text.style.font = "15px monospace";
        const screen = picosUI.emulator.screen_make_screenshot();
        text.style.font = before;
        await screen.decode();
        const canvas = picosElement("canvas", { width: 720, height: 620 }), c = canvas.getContext("2d");
        const box = (x, y, w, h, r, fill) => { c.fillStyle = fill; c.beginPath(); c.roundRect(x, y, w, h, r); c.fill(); };
        c.fillStyle = "#10142a";
        c.fillRect(0, 0, 720, 620);
        box(14, 14, 692, 592, 28, "#cfc8b4");
        box(28, 28, 664, 508, 18, "#8f8976");
        box(36, 36, 648, 492, 14, "#000");
        c.imageSmoothingEnabled = screen.width > 640; // games keep their pixels
        c.drawImage(screen, 40, 42, 640, 480);
        c.fillStyle = "#3b382e";
        c.font = "bold 22px monospace";
        c.fillText("Frozen PicOS - drop me on PicOS", 44, 578);
        box(640, 562, 34, 14, 5, "#4fb36a");
        return new Uint8Array(await (await new Promise(resolve => canvas.toBlob(resolve, "image/png"))).arrayBuffer());
    },

    async make() {
        const [state, png] = await picosUI.paused(async state => [state, await this.picture()]);
        const packed = new Uint8Array(await picosSnapshot.pipe(state, new CompressionStream("gzip")).arrayBuffer());
        const about = new TextEncoder().encode(JSON.stringify({ picos: 1, fits: this.fits(), memory: this.memory, time: Date.now() }));
        const entries = [await picosCartridge.entry("machine.json", about), await picosCartridge.entry("state.gz", packed, true)];
        return picosPicture.join([png, picosPicture.zip(entries, png.length)]);
    },

    // { memory, time, data }, or null when `bytes` are not a machine
    async read(bytes) {
        if (bytes[0] !== 0x89 || bytes[1] !== 0x50) return null;
        const files = await picosUnzip(bytes, 1 << 20).catch(() => ({}));
        if (!files["machine.json"]) return null;
        let about = {};
        try {
            about = JSON.parse(new TextDecoder().decode(files["machine.json"])) ?? {};
        } catch (e) { /* damaged */ }
        if (!files["state.gz"] || typeof about.fits !== "string" || !this.MEMORY.includes(about.memory)) throw new Error("This frozen machine is damaged.");
        if (about.fits !== this.fits()) throw new Error("This machine was frozen in another version of PicOS, and only goes on in that one.");
        return { memory: about.memory, time: Number(about.time) || 0, data: files["state.gz"] };
    },

    panel() {
        const message = picosElement("p", { className: "small", id: "made" });
        const make = picosElement("button", { id: "make", textContent: "Make it", onclick: async () => {
            make.disabled = true;
            message.textContent = "Freezing...";
            try {
                const made = await this.make();
                picosUI.download("picos-frozen.png", made);
                message.textContent = `Saved as picos-frozen.png (${(made.length / 1e6).toFixed(1)} MB). Send it as a file: apps that shrink pictures take the machine out.`;
            } catch (e) { message.textContent = "Nothing was made: " + e.message; }
            make.disabled = false;
        } });
        return picosUI.panel("Send this machine",
            picosElement("p", { textContent: "Makes a picture of your screen with the whole running computer in it. "
                + "Whoever drops it on PicOS goes on exactly where you are now." }),
            picosElement("p", {}, picosElement("strong", { textContent: "Everything in it goes along: " }),
                "all files in /mnt, and what was typed or opened since the start, perhaps passwords too. Anyone who has the picture can get at it."
                + (picosLock.info ? " The password for your files does not protect it." : "")),
            picosElement("p", { className: "small", textContent: "It is made here and sent nowhere. The other PicOS must be of the same version; the edition does not matter." }),
            picosElement("p", {}, make), message);
    },

    // Someone dropped a machine: ask before it runs.
    ask(machine, file) {
        const picture = picosElement("img", { className: "cartridge", src: URL.createObjectURL(file), alt: "Its screen" });
        const go = picosElement("button", { id: "visit", textContent: "Go on with it", onclick: async () => {
            go.disabled = true;
            try {
                await this.send(machine);
            } catch (e) {
                go.disabled = false;
                picosNotice("It could not start: " + e.message);
            }
        } });
        const dialog = picosUI.panel("A frozen machine", picture,
            picosElement("p", { textContent: (machine.time ? "Frozen on " + new Date(machine.time).toLocaleString() + ". " : "") + `${machine.memory} MB of memory.` }),
            picosElement("p", { className: "small", textContent: "It runs apart from yours: without your files, and without a network. "
                + "Your own PicOS stops. Its files in /mnt are kept, but freeze it first if you want to go on where you are." }),
            picosElement("p", {}, go));
        dialog.addEventListener("close", () => URL.revokeObjectURL(picture.src));
        return dialog;
    },

    // To the next page in this tab, which starts with it
    async send({ memory, data }) {
        await picosStore.open();
        const store = picosSnapshot.store("readwrite");
        store.put({ memory, data: new Blob([data]) }, "visitor");
        await new Promise((resolve, reject) => {
            store.transaction.oncomplete = resolve;
            store.transaction.onabort = () => reject(store.transaction.error);
        });
        sessionStorage.setItem(this.WAITING, "1");
        await picosUI.restart();
    },

    // The machine this tab was restarted for, as picosBoot takes it. Only once: the next start is the person's own PicOS.
    async arriving() {
        try {
            if (!sessionStorage.getItem(this.WAITING)) return null;
            sessionStorage.removeItem(this.WAITING);
        } catch (e) { return null; } // no storage, so nobody is waiting
        try {
            await picosStore.open();
            const store = picosSnapshot.store("readwrite"), visitor = await picosStore.request(store.get("visitor"));
            store.delete("visitor");
            const state = await picosPicture.inflate(visitor.data, "gzip", (visitor.memory + 512) * 2 ** 20); // memory, files and devices
            return { state: state.buffer, memory: visitor.memory, visiting: true };
        } catch (e) {
            console.error(e);
            picosNotice("That frozen machine is damaged. This is your own PicOS.");
            return null;
        }
    },
};
