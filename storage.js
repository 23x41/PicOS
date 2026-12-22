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

    request(r) {
        return new Promise((resolve, reject) => {
            r.onsuccess = () => resolve(r.result);
            r.onerror = () => reject(r.error);
        });
    },

    // Fill the empty /mnt from the browser, then watch it. Call before booting.
    async attach(fs) {
        const open = indexedDB.open("picos", 1);
        open.onupgradeneeded = () => open.result.createObjectStore("files", { keyPath: "path" });
        this.db = await this.request(open);
        this.fs = fs;
        // Keys come back sorted, so a folder always precedes what it holds.
        for (const f of await this.request(this.db.transaction("files").objectStore("files").getAll())) {
            const { parentid } = fs.SearchPath(f.path);
            const name = f.path.slice(f.path.lastIndexOf("/") + 1);
            if (parentid < 0) continue;
            const id = f.dir ? fs.CreateDirectory(name, parentid) : await fs.CreateBinaryFile(name, parentid, f.data);
            fs.GetInode(id).mode = f.mode;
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
        const transaction = this.db.transaction("files", "readwrite");
        const files = transaction.objectStore("files");
        for (const [path, f] of now) if (!same(this.saved.get(path), f)) files.put(f);
        for (const path of this.saved.keys()) if (!now.has(path)) files.delete(path);
        await new Promise((resolve, reject) => {
            transaction.oncomplete = resolve;
            transaction.onabort = () => reject(transaction.error);
        });
        this.saved = now;
    },
};

function picosNotice(text) {
    console.warn(text);
    const el = document.createElement("div");
    el.className = "notice";
    el.textContent = text;
    document.body.append(el);
    setTimeout(() => el.remove(), 10000);
}
