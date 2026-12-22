// Optional: keeps files in this browser encrypted with a password (AES-GCM; the key
// is made from the password with PBKDF2). Names are hidden too. Only the password
// opens them: nobody can reset it.
"use strict";

const picosLock = {
    info: null, // { salt, check } while the files are locked
    key: null,
    names: null, // a second key, which turns a file's name into its record's name
    ROUNDS: 600000,

    async derive(password, salt) {
        const base = await crypto.subtle.importKey("raw", new TextEncoder().encode(password.normalize()), "PBKDF2", false, ["deriveBits"]);
        const bits = await crypto.subtle.deriveBits({ name: "PBKDF2", hash: "SHA-256", salt, iterations: this.ROUNDS }, base, 512);
        return {
            key: await crypto.subtle.importKey("raw", bits.slice(0, 32), "AES-GCM", false, ["encrypt", "decrypt"]),
            names: await crypto.subtle.importKey("raw", bits.slice(32), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]),
        };
    },

    // `label` ties a box to its place, so boxes cannot be swapped around.
    async seal(data, label, key = this.key) {
        const iv = crypto.getRandomValues(new Uint8Array(12)), additionalData = new TextEncoder().encode(label);
        return { iv, box: new Uint8Array(await crypto.subtle.encrypt({ name: "AES-GCM", iv, additionalData }, key, data)) };
    },
    async open({ iv, box }, label, key = this.key) {
        return new Uint8Array(await crypto.subtle.decrypt({ name: "AES-GCM", iv, additionalData: new TextEncoder().encode(label) }, key, box));
    },

    // A file as it is stored: { path, dir, mode, data } itself, or that in a box.
    async nameOf(path, names = this.names) {
        if (!names) return path;
        const sum = new Uint8Array(await crypto.subtle.sign("HMAC", names, new TextEncoder().encode(path)));
        return Array.from(sum, b => b.toString(16).padStart(2, "0")).join("");
    },
    async pack(file, keys = this) {
        if (!keys.key) return file;
        const head = new TextEncoder().encode(JSON.stringify([file.path, file.dir, file.mode]));
        const all = new Uint8Array(4 + head.length + (file.data?.length ?? 0));
        new DataView(all.buffer).setUint32(0, head.length);
        all.set(head, 4);
        if (file.data) all.set(file.data, 4 + head.length);
        const path = await this.nameOf(file.path, keys.names);
        return { path, ...await this.seal(all, path, keys.key) };
    },
    async unpack(record) {
        if (!record.box) return record;
        const all = await this.open(record, record.path), size = new DataView(all.buffer).getUint32(0);
        const [path, dir, mode] = JSON.parse(new TextDecoder().decode(all.subarray(4, 4 + size)));
        return { path, dir, mode, data: dir ? null : all.slice(4 + size) };
    },

    // Asks for the password when the files are locked. Call before anything reads them.
    async ask() {
        await picosStore.open();
        this.info = await picosStore.request(picosStore.db.transaction("lock").objectStore("lock").get("info")) ?? null;
        if (!this.info) return;
        picosStatus("");
        await new Promise(resolve => {
            const password = picosElement("input", { type: "password", name: "password", autocomplete: "current-password" });
            const wrong = picosElement("p", { className: "small", hidden: true });
            const open = picosElement("button", { textContent: "Open" });
            const form = picosElement("form", {}, picosElement("p", { textContent: "Your files are locked with a password." }), password, open, wrong);
            const dialog = picosElement("dialog", { id: "unlock", oncancel: e => e.preventDefault() }, picosElement("h2", { textContent: "PicOS" }), form);
            form.onsubmit = async e => {
                e.preventDefault();
                open.disabled = true;
                try {
                    const keys = await this.derive(password.value, this.info.salt);
                    await this.open(this.info.check, "check", keys.key);
                    Object.assign(this, keys);
                    dialog.remove();
                    resolve();
                } catch (error) {
                    wrong.textContent = error.name === "OperationError" ? "That is not the password." : "Could not check it: " + error.message;
                    wrong.hidden = false;
                    password.select();
                }
                open.disabled = false;
            };
            document.body.append(dialog);
            dialog.showModal();
        });
    },

    // Sets or removes (null) the password. Everything stored is written again, in one
    // step: if anything goes wrong, the old files are still there.
    async change(password) {
        if (!window.crypto?.subtle) throw new Error("this browser only encrypts on https pages and files opened from disk");
        await picosStore.save();
        const salt = crypto.getRandomValues(new Uint8Array(16));
        const keys = password === null ? { key: null, names: null } : await this.derive(password, salt);
        const info = password === null ? null : { salt, check: await this.seal(new Uint8Array(16), "check", keys.key) };
        while (picosStore.busy) await picosStore.busy;
        picosStore.busy = (async () => {
            const now = await picosStore.list(), records = [];
            for (const f of now.values()) records.push(await this.pack(f, keys));
            await picosStore.commit(["files", "snapshot"], store => {
                const files = store("files");
                files.clear();
                for (const r of records) files.put(r);
                store("snapshot").clear(); // it holds the whole memory, files included
                if (info) store("lock").put(info, "info"); else store("lock").clear();
            });
            Object.assign(this, keys, { info });
            picosStore.saved = now;
        })();
        try {
            await picosStore.busy;
        } finally {
            picosStore.busy = null;
        }
    },
};
