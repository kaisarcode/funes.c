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
const filename = "/memory.db";
const statement = "My name is John Doe";
const slot = module._malloc(4);
const config = module._malloc(16);
const settings = [24, 18, 55, 10];
const received = [];
const visit = module.addFunction((text) => {
    received.push(module.UTF8ToString(text));
}, "vii");
let handle = 0;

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

}
finally {
    if (handle) module._kc_funes_close(handle);
    module.removeFunction(visit);
    module._free(slot);
    module._free(config);
}
