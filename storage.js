// Keeps the guest's /mnt in the browser (IndexedDB), so files outlive the page.
// Holds regular files and folders. Each is one record, and a tab only writes
// what it changed itself, so two open tabs do not undo each other's work.
"use strict";

window.picosStore = {
    db: null,
    fs: null,
    saved: new Map(), // path -> { dir, mode, data } as last stored by this tab
    timer: 0,
    busy: null,
    visiting: false, // this tab runs someone else's machine: its /mnt is not ours, so nothing is kept

    request(r) {
        return new Promise((resolve, reject) => {
            r.onsuccess = () => resolve(r.result);
            r.onerror = () => reject(r.error);
        });
    },

    async open() {
        if (this.db) return;
        const open = indexedDB.open("picos", 3);
        open.onupgradeneeded = event => {
            if (event.oldVersion < 1) open.result.createObjectStore("files", { keyPath: "path" });
            if (event.oldVersion < 2) open.result.createObjectStore("snapshot");
            if (event.oldVersion < 3) open.result.createObjectStore("lock");
        };
        open.onblocked = () => picosNotice("Close other PicOS tabs to go on: they use an older version.");
        this.db = await this.request(open);
        this.db.onversionchange = () => this.db.close();
    },

    // Fill /mnt from the browser, then watch it. Call before booting. After a
    // snapshot /mnt is not empty but old: the browser's copy wins.
    async attach(fs) {
        await this.open();
        this.fs = fs;
        const records = await this.request(this.db.transaction("files").objectStore("files").getAll());
        const files = await Promise.all(records.map(r => picosLock.unpack(r)));
        files.sort((a, b) => a.path < b.path ? -1 : 1); // a folder comes before what it holds
        const wanted = new Map(files.map(f => [f.path, f]));
        // Deepest first, so folders are empty by the time they go.
        for (const [path, old] of [...await this.list()].reverse()) {
            if (wanted.get(path)?.dir === old.dir) continue;
            const { parentid } = fs.SearchPath(path);
            fs.Unlink(parentid, path.slice(path.lastIndexOf("/") + 1));
        }
        for (const f of files) {
            await this.put(f.path, f.data, f.mode, f.dir);
            this.saved.set(f.path, f);
        }
        for (const method of ["Write", "ChangeSize", "Rename", "Unlink", "CreateFile", "CreateDirectory"]) {
            const original = fs[method];
            fs[method] = (...args) => {
                this.timer ||= setTimeout(() => this.save(), 300);
                return original.apply(fs, args);
            };
        }
        addEventListener("pagehide", () => { if (this.timer) this.save(); });
    },

    // Create or replace one file in /mnt, with any folders it needs.
    async put(path, data, mode = 0o644, dir = false) {
        const fs = this.fs, names = path.split("/").filter(n => n && n !== "." && n !== "..");
        const last = names.pop();
        let parent = 0;
        if (!last) return;
        for (const name of names) {
            const next = fs.Search(parent, name);
            parent = next < 0 ? fs.CreateDirectory(name, parent) : next;
        }
        let id = fs.Search(parent, last);
        if (dir) {
            if (id < 0) id = fs.CreateDirectory(last, parent);
        } else if (id < 0) {
            id = await fs.CreateBinaryFile(last, parent, data);
        } else {
            await fs.ChangeSize(id, data.length);
            if (data.length) await fs.Write(id, 0, data.length, data);
        }
        const inode = fs.GetInode(id);
        inode.mode = inode.mode & 0xF000 | mode & 0xFFF;
        inode.mtime = Math.floor(Date.now() / 1000);
    },

    // The same, but never over another file: that gives "name 2". Returns the path it has.
    async add(path, data) {
        const there = await this.list(), dot = path.lastIndexOf("."), end = dot > path.lastIndexOf("/") ? dot : path.length;
        for (let n = 1; ; n++) {
            const as = path.slice(0, end) + (n > 1 ? " " + n : "") + path.slice(end), old = there.get(as);
            if (old && (old.dir || old.data.length !== data.length || old.data.some((x, i) => x !== data[i]))) continue;
            if (!old) await this.put(as, data);
            return as;
        }
    },

    async list(dir = 0, prefix = "", found = new Map()) {
        for (const [name, id] of this.fs.GetInode(dir).direntries) {
            if (name === "." || name === "..") continue;
            const inode = this.fs.GetInode(id), path = prefix + "/" + name, type = inode.mode & 0xF000;
            if (type === 0x4000) {
                found.set(path, { path, dir: true, mode: inode.mode, data: null });
                await this.list(id, path, found);
            } else if (type === 0x8000) {
                const data = inode.size ? (await this.fs.get_data(id, 0, inode.size)).slice() : new Uint8Array(0);
                found.set(path, { path, dir: false, mode: inode.mode, data });
            }
        }
        return found;
    },

    async save() {
        clearTimeout(this.timer);
        this.timer = 0;
        if (this.visiting) return;
        while (this.busy) await this.busy;
        this.busy = this.write();
        try {
            await this.busy;
        } catch (e) {
            picosNotice("Could not save /mnt in this browser: " + e.message);
        } finally {
            this.busy = null;
        }
    },

    async write() {
        const same = (a, b) => a && a.dir === b.dir && a.mode === b.mode && (a.dir ||
            a.data.length === b.data.length && a.data.every((x, i) => x === b.data[i]));
        const now = await this.list();
        const changed = [], gone = [];
        for (const [path, f] of now) if (!same(this.saved.get(path), f)) changed.push(await picosLock.pack(f));
        for (const path of this.saved.keys()) if (!now.has(path)) gone.push(await picosLock.nameOf(path));
        await this.commit(["files"], store => {
            for (const f of changed) store("files").put(f);
            for (const name of gone) store("files").delete(name);
        });
        this.saved = now;
    },

    // All of `change` or nothing, and only while the lock is the one this tab knows:
    // another tab may have set a password since.
    async commit(stores, change) {
        if (this.visiting) throw new Error("this machine is a visitor, and nothing of it is kept in this browser");
        return new Promise((resolve, reject) => {
            const transaction = this.db.transaction([...stores, "lock"], "readwrite");
            const store = name => transaction.objectStore(name);
            let other = false;
            store("lock").get("info").onsuccess = event => {
                other = String(event.target.result?.salt) !== String(picosLock.info?.salt);
                if (other) transaction.abort(); else change(store);
            };
            transaction.oncomplete = resolve;
            transaction.onabort = () => reject(other ? new Error("the password was changed in another tab. Reload this one.") : transaction.error);
        });
    },
};

// The whole machine, frozen. Kept compressed, next to the files.
const picosSnapshot = {
    // A snapshot only goes on in the exact PicOS it was made with.
    key: () => JSON.stringify(window.PICOS_ID),
    store(mode) { return picosStore.db.transaction("snapshot", mode).objectStore("snapshot"); },
    pipe: (data, stream) => new Response(new Blob([data]).stream().pipeThrough(stream)),

    async save(state) {
        let data = await this.pipe(state, new CompressionStream("gzip")).blob();
        if (picosLock.key) data = await picosLock.seal(await data.arrayBuffer(), "snapshot");
        await picosStore.commit(["snapshot"], store => {
            store("snapshot").put(data, "data");
            store("snapshot").put({ key: this.key(), memory: picosMachine.memory, time: Date.now() }, "info");
        });
    },

    async info() {
        await picosStore.open();
        const info = await picosStore.request(this.store("readonly").get("info"));
        return info?.key === this.key() ? info : null;
    },

    // As picosBoot takes it
    async load() {
        const { memory } = await this.info();
        let data = await picosStore.request(this.store("readonly").get("data"));
        if (data.box) data = await picosLock.open(data, "snapshot");
        return { memory, state: await this.pipe(data, new DecompressionStream("gzip")).arrayBuffer() };
    },

    clear() { return picosStore.request(this.store("readwrite").clear()); },
};

function picosNotice(text) {
    console.warn(text);
    const el = document.createElement("div");
    el.className = "notice";
    el.textContent = text;
    document.body.append(el);
    setTimeout(() => el.remove(), 10000);
}
