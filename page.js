// Starts Linux in v86. `files` maps vendor file names to Uint8Arrays.
// Everything comes from memory: nothing here touches the network.
"use strict";

function picosStatus(text) {
    const el = document.getElementById("status");
    el.textContent = text;
    el.hidden = !text;
}

function picosBoot(files) {
    const script = document.createElement("script");
    script.textContent = new TextDecoder().decode(files["libv86.js"]);
    document.head.appendChild(script);

    // v86 wants ArrayBuffers holding exactly the file, so copy out of any view.
    const image = name => ({ buffer: files[name].slice().buffer });

    // Make v86 use its plain audio player. Its default one needs an audio worklet,
    // which Chromium refuses to load on pages opened from disk.
    window.AudioWorklet = undefined;

    const emulator = new V86({
        wasm_fn: async imports =>
            (await WebAssembly.instantiate(files["v86.wasm"], imports)).instance.exports,
        memory_size: 128 * 1024 * 1024, // v86 loads the initrd at 64 MB, so more than that
        vga_memory_size: 2 * 1024 * 1024,
        screen_container: document.getElementById("screen"),
        bios: image("seabios.bin"),
        vga_bios: image("vgabios.bin"),
        bzimage: image("bzimage.bin"),
        initrd: image("overlay.cpio.gz"),
        cmdline: "tsc=reliable mitigations=off random.trust_cpu=on",
        filesystem: {},
        autostart: false,
    });
    // Browsers keep audio off until the person does something on the page.
    for (const event of ["keydown", "pointerdown"]) {
        addEventListener(event, () => {
            const audio = emulator.speaker_adapter?.audio_context;
            if (audio?.state === "suspended") audio.resume();
        }, true);
    }
    emulator.add_listener("emulator-loaded", async () => {
        try {
            await picosStore.attach(emulator.fs9p);
        } catch (e) {
            picosNotice("Files in /mnt will not be kept: " + e.message);
        }
        emulator.run();
    });
    emulator.add_listener("emulator-started", () => picosStatus(""));
    return emulator;
}
