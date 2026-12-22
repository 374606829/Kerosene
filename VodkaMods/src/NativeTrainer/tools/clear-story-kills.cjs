// Offline story-slot repair for Xbox build 1.0.2.1. Creates a new archive.
// Arguments: StorySave source root, title image, existing slot, new .viss path.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const [library, image, input, output, profile] = process.argv.slice(2);
if (!output) throw Error('Usage: node clear-story-kills.cjs STORYSAVE_ROOT IMAGE SLOT NEW_ARCHIVE.viss');
assert(!profile || profile==='--cold', 'Optional profile setting: --cold');
const lib = name => require(path.resolve(library, name));
const storage = lib('lib/storage.cjs');
const story = lib('lib/story.cjs');
const {parseDocument, patchNumbers} = lib('vendor/jsav-document.cjs');
const {locate, column} = lib('vendor/checker/inventory-model.cjs');

// JSAV dictionary indices are local to each save. Select by the base hash,
// across every owner and qualifier. Mixed knockout/incapacitation statistics
// also count nonlethal play and cannot be derived from the kill count alone.
const killBases = new Set([0x9752184e, 0x9be60922, 0x5762a638, 0xfb3e1dae, 0x39bd984e]);
function counters(doc) {
    const dictionaries = locate(doc.root, '$0x50983a95');
    assert.equal(dictionaries.length, 1, 'Expected one UniqueBaseIds dictionary');
    const dictionary = dictionaries[0];
    const bases = column(dictionary.value, dictionary.path).values;
    assert(bases.includes(0x9752184e), 'Missing kills base');
    const parent = dictionary.path.slice(0, -1);
    const groups = parent.reduce((node, part) => node[part], doc.root);
    const rows = [];
    for (const [group, fields] of Object.entries(groups)) {
        if (!fields || !Object.hasOwn(fields, '$0x92f37a48')) continue;
        const ids = column(fields.$0x92f37a48, []).values;
        const values = column(fields.$0x450ce2f0, [...parent, group, '$0x450ce2f0']);
        assert.equal(ids.length, values.values.length);
        ids.forEach((index, i) => {
            assert(Number.isInteger(index) && index >= 0 && index < bases.length);
            if (!killBases.has(bases[index])) return;
            const value = values.values[i];
            assert(Number.isInteger(value) && value >= 0, 'Unexpected kill counter');
            rows.push({path: [...values.path, i], value});
        });
    }
    assert(rows.length > 0, 'No kill counters in this slot');
    return rows;
}

const original = storage.load(input);
const codec = story.codec(image);
const before = story.openStory(original.data, codec);
const changed = counters(before.doc).filter(row => row.value > 0);
const edits=changed.map(row => ({path: row.path, value: 0}));
let gradePaths=[];
if (profile) {
    const [block,...others]=locate(before.doc.root, '$0x22a87829');
    assert(block && !others.length, 'Expected one PlayerCharacter save block');
    const actors=block.value.$0xdad204f6;
    assert(Array.isArray(actors) && actors.length===2, 'Expected both protagonists');
    gradePaths=actors.map((actor,i)=>{
        assert(Number.isFinite(actor.$0x177caa16),'Unknown temperament field');
        return [...block.path,'$0xdad204f6',i,'$0x177caa16'];
    });
    // The library only accepts unsigned edits. Let it reindex each changed
    // token, then replace the placeholder with a signed token of equal width.
    for (const path of gradePaths) edits.push({path,value:10000});
}
const plain = patchNumbers(before.doc, edits);
if (gradePaths.length) {
    const staged=parseDocument(plain);
    for (const path of gradePaths) {
        const token=staged.numbers.get(JSON.stringify(path));
        assert.equal(plain.toString('ascii',token.start,token.end),'10000');
        plain.write('-25.0',token.start,5,'ascii');
    }
}
const rebuilt = story.fromDecoded(original.data, before, plain, original.data.subarray(0, 368), codec);
const slot = storage.update(original, rebuilt.data);
const target = storage.destination(output, 'archive', slot);
storage.write(slot, target, 'archive');
const checked = story.openStory(storage.load(target).data, codec);
assert(checked.plain.equals(plain));
assert(counters(checked.doc).every(row => row.value === 0));
for(const path of gradePaths) assert.equal(checked.doc.numbers.get(JSON.stringify(path)).value,-25);
assert.equal(checked.meta.completionPercent, before.meta.completionPercent);
assert.equal(checked.meta.savedUnixSeconds, before.meta.savedUnixSeconds);
console.log(JSON.stringify({output: fs.realpathSync(target), title: checked.meta.title,
    completion: checked.meta.completionPercent, changed: changed.length, checked: counters(checked.doc).length,
    coldProfiles:gradePaths.length, originalHash: before.meta.sha256, outputHash: checked.meta.sha256}));
