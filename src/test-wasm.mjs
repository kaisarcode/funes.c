/**
 * test-wasm.mjs - Funes.
 * Summary: Verify associative recall in the distributed WASM module.
 *
 * Author: KaisarCode
 * Website: https://kaisarcode.com
 * License: https://www.gnu.org/licenses/lgpl-3.0.html
 */

import assert from "node:assert/strict";
import createModule from "../bin/wasm/wasm32/libfunes.mjs";

const module = await createModule();
let filename = "/memory.db";
const statement = "My name is John Doe";
const slot = module._malloc(4);
const config = module._malloc(16);
const settings = [24, 18, 55, 10];
const received = [];
const visit = module.addFunction((text) => {
    received.push(module.UTF8ToString(text));
}, "vii");
let handle = 0;
let otherHandle = 0;

/**
 * Open the persisted memory through the WebAssembly C API.
 * @return void
 */
function open() {
    assert.equal(module.ccall("kc_funes_open", "number",
        ["number", "string"], [slot, filename]), 0);
    handle = module.getValue(slot, "i32");
    assert.notEqual(handle, 0);
}

/**
 * Deliver a conceptual experience through the WebAssembly C interface.
 * @param {string[]} concepts Ordered stimulus concepts.
 * @return {number} Funes status.
 */
function experience(concepts) {
    const argv = module._malloc(4 * concepts.length);
    const pointers = [];
    try {
        for (const concept of concepts) {
            const bytes = new TextEncoder().encode(concept + "\0");
            const pointer = module._malloc(bytes.length);
            pointers.push(pointer);
            bytes.forEach((byte, i) => module.setValue(pointer + i, byte, "i8"));
            module.setValue(argv + 4 * (pointers.length - 1), pointer, "i32");
        }
        received.length = 0;
        return module._kc_funes_experience(handle, argv, concepts.length, visit, 0);
    } finally {
        pointers.forEach((pointer) => module._free(pointer));
        module._free(argv);
    }
}

try {
    open();
    settings.forEach((value, i) => module.setValue(config + 4 * i, value, "i32"));
    assert.equal(module._kc_funes_set_config(handle, config), 0);
    assert.equal(module.ccall("kc_funes_learn", "number",
        ["number", "string"], [handle, statement]), 0);
    assert.equal(module.ccall("kc_funes_learn", "number",
        ["number", "string"], [handle, statement]), 0);
    assert.deepEqual(received, []);
    module._kc_funes_close(handle);
    handle = 0;

    assert.ok(module.FS.readFile(filename).length > 0);
    open();
    settings.forEach((_, i) => module.setValue(config + 4 * i, 0, "i32"));
    assert.equal(module._kc_funes_get_config(handle, config), 0);
    assert.deepEqual(settings.map((_, i) => module.getValue(config + 4 * i, "i32")),
        settings);
    assert.equal(module.ccall("kc_funes_search", "number",
        ["number", "string", "number", "number"],
        [handle, "What's my name?", visit, 0]), 0);
    assert.deepEqual(received, [statement]);
    console.log("[PASS] WASM: learn, reopen and semantic search");
    const revised = "My name is Jane Doe.\nThis is a correction.";
    received.length = 0;
    assert.equal(module.ccall("kc_funes_get", "number",
        ["number", "string", "number", "number"],
        [handle, statement, visit, 0]), 0);
    assert.deepEqual(received, [statement]);
    assert.equal(module.ccall("kc_funes_revise", "number",
        ["number", "string", "string"], [handle, statement, revised]), 0);
    assert.equal(module._kc_funes_list(handle, 0, 1, visit, 0), 0);
    assert.deepEqual(received, [statement, revised]);
    assert.equal(module.ccall("kc_funes_forget", "number",
        ["number", "string"], [handle, revised]), 0);
    module._kc_funes_close(handle);
    handle = 0;
    open();
    assert.equal(module.ccall("kc_funes_get", "number",
        ["number", "string", "number", "number"],
        [handle, revised, visit, 0]), 1);
    console.log("[PASS] WASM: exact CRUD, pagination and reopening");
    module._kc_funes_close(handle);
    handle = 0;

    filename = "/context.db";
    open();
    const memories = [
        "El proyecto ficticio Nimbo tiene una ventana de publicación exclusivamente " +
            "los miércoles a las 14:37.",
        "La responsable de autorizar releases del proyecto ficticio Nimbo es Vera Salcedo.",
        "El entorno de homologación (staging) del proyecto ficticio Nimbo se llama Aguamarina.",
        "El proyecto ficticio Duna usa el color coral en su interfaz y sus despliegues " +
            "son los lunes."
    ];
    for (const memory of memories) {
        assert.equal(module.ccall("kc_funes_learn", "number",
            ["number", "string"], [handle, memory]), 0);
    }
    received.length = 0;
    assert.equal(module.ccall("kc_funes_search", "number",
        ["number", "string", "number", "number"],
        [handle, "Nimbo", visit, 0]), 0);
    assert.deepEqual(new Set(received), new Set([memories[0], memories[2]]));
    received.length = 0;
    assert.equal(module.ccall("kc_funes_search", "number",
        ["number", "string", "number", "number"],
        [handle, "Nimbo publicación responsable de releases entorno homologación", visit, 0]), 0);
    module._kc_funes_close(handle);
    handle = 0;
    open();
    received.length = 0;
    assert.equal(module.ccall("kc_funes_search", "number",
        ["number", "string", "number", "number"],
        [handle, "Nimbo", visit, 0]), 0);
    assert.equal(received.length, 3);
    assert.deepEqual(new Set(received), new Set(memories.slice(0, 3)));
    console.log("[PASS] WASM: contextual association and recall across reopening");
    module._kc_funes_close(handle);
    handle = 0;

    filename = "/handles.db";
    open();
    otherHandle = handle;
    handle = 0;
    open();
    assert.equal(module.ccall("kc_funes_learn", "number",
        ["number", "string"], [otherHandle, "First handle observation"]), 0);
    assert.equal(module.ccall("kc_funes_learn", "number",
        ["number", "string"], [handle, "Second handle observation"]), 0);
    received.length = 0;
    assert.equal(module._kc_funes_list(otherHandle, 0, 10, visit, 0), 0);
    assert.deepEqual(new Set(received), new Set(["First handle observation",
        "Second handle observation"]));
    assert.equal(received.length, 2);
    console.log("[PASS] WASM: stale handles reload the committed snapshot");

    module._kc_funes_close(otherHandle);
    otherHandle = 0;
    module._kc_funes_close(handle);
    handle = 0;
    filename = "/episodes.db";
    open();
    assert.equal(experience(["Nimbo", "Deployments", "Staging is Aguamarina",
        "Vera Salcedo approves releases"]), 0);
    assert.deepEqual(received, []);
    assert.equal(experience(["Duna", "Deployments", "Duna interface is coral"]), 0);
    module._kc_funes_close(handle);
    handle = 0;
    open();
    assert.equal(experience(["Nimbo", "Deployments"]), 0);
    assert.deepEqual(new Set(received), new Set(["Staging is Aguamarina",
        "Vera Salcedo approves releases"]));
    assert.equal(module._kc_funes_sleep(handle), 0);
    assert.equal(experience(["Duna", "Deployments"]), 0);
    assert.deepEqual(received, ["Duna interface is coral"]);
    console.log("[PASS] WASM: joint episodes, shared cue, and sleep");

}
finally {
    if (handle) module._kc_funes_close(handle);
    if (otherHandle) module._kc_funes_close(otherHandle);
    module.removeFunction(visit);
    module._free(slot);
    module._free(config);
}
