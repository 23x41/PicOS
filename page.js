// Starts Linux in v86. `files` maps vendor file names to Uint8Arrays.
// Everything comes from memory: nothing here touches the network.
"use strict";

function picosStatus(text) {
    const el = document.getElementById("status");
    el.textContent = text;
    el.hidden = !text;
}

// How v86 reaches the network, and what Linux is told about it.
function picosNetwork(settings) {
    const { network, relay } = settings;
    if (network === "tabs") return { relay_url: "inbrowser" };
    if (network === "web") return { relay_url: "fetch" };
    if (network !== "relay" || !relay) return null;
    // v86 would look up names at a public DNS service. Ask the relay instead.
    const names = relay.replace(/^wisp/, "http").replace(/\/?$/, "/dns-query");
    const fetch = window.fetch;
    window.fetch = (url, options) => fetch(url === "https://picos-relay/dns-query" ? names : url, options);
    return { relay_url: relay, doh_server: "picos-relay" };
}

// `frozen` is { state, memory, visiting } of a machine to go on with. A visiting one came
// from someone else, so it gets no network and never sees the files in this browser.
function picosBoot(files, frozen) {
    const settings = { ...picosSettings.load(), ...(frozen && { memory: frozen.memory }), ...(frozen?.visiting && { network: "off" }) };
    picosMachine.memory = settings.memory;
    picosStore.visiting = Boolean(frozen?.visiting);
    const network = picosNetwork(settings);
    const script = document.createElement("script");
    script.textContent = new TextDecoder().decode(files["libv86.js"]);
    document.head.appendChild(script);

    // v86 wants ArrayBuffers holding exactly the file, so copy out of any view.
    const image = name => ({ buffer: files[name].slice().buffer });

    // Linux unpacks archives that follow each other. Only the Full edition has a second.
    const archives = [files["overlay.cpio.gz"], files["extras.cpio.gz"] ?? new Uint8Array()];
    const second = Math.ceil(archives[0].length / 4) * 4;
    const initrd = new Uint8Array(second + archives[1].length);
    initrd.set(archives[0]);
    initrd.set(archives[1], second);

    // Make v86 use its plain audio player. Its default one needs an audio worklet,
    // which Chromium refuses to load on pages opened from disk.
    window.AudioWorklet = undefined;

    const emulator = new V86({
        wasm_fn: async imports =>
            (await WebAssembly.instantiate(files["v86.wasm"], imports)).instance.exports,
        memory_size: settings.memory * 1024 * 1024, // v86 loads the initrd at 64 MB, so more than that
        vga_memory_size: 2 * 1024 * 1024,
        screen_container: document.getElementById("screen"),
        bios: image("seabios.bin"),
        vga_bios: image("vgabios.bin"),
        bzimage: image("bzimage.bin"),
        initrd: { buffer: initrd.buffer },
        cmdline: "tsc=reliable mitigations=off random.trust_cpu=on picos.net=" + (network ? settings.network : "off")
            + " picos.start=" + settings.start + " picos.tz=" + new Date().getTimezoneOffset(),
        net_device: { type: "ne2k", ...network },
        ...(frozen && { initial_state: { buffer: frozen.state } }),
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
            if (frozen?.visiting) picosStore.fs = emulator.fs9p;
            else await picosStore.attach(emulator.fs9p);
        } catch (e) {
            picosNotice("Files in /mnt will not be kept: " + e.message);
        }
        emulator.run();
    });
    emulator.add_listener("emulator-started", () => picosStatus(""));
    picosUI.start(emulator);
    picosUI.chime();
    return emulator;
}
