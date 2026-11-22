import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import test from 'node:test';
import ts from 'typescript';

const source = await readFile(new URL('../src/func/imageRetry.ts', import.meta.url), 'utf8');
const { outputText } = ts.transpileModule(source, {
    compilerOptions: { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.ES2022 },
});
const { IMAGE_RETRY_DELAYS_MS, retryImageUrl } = await import(
    `data:text/javascript;base64,${Buffer.from(outputText).toString('base64')}`
);

test('the first attempt uses the image URL unchanged', () => {
    assert.equal(retryImageUrl('/img/test/a b.avif', 0), '/img/test/a b.avif');
});

test('retries add an attempt number so the browser fetches again', () => {
    assert.equal(retryImageUrl('/img/test/a.avif', 2), '/img/test/a.avif?retry=2');
    assert.equal(retryImageUrl('/img/test/a.avif?v=1', 1), '/img/test/a.avif?v=1&retry=1');
});

test('retries back off and stop after a few attempts', () => {
    assert.ok(IMAGE_RETRY_DELAYS_MS.length > 0 && IMAGE_RETRY_DELAYS_MS.length <= 5);
    for (let i = 1; i < IMAGE_RETRY_DELAYS_MS.length; ++i)
        assert.ok(IMAGE_RETRY_DELAYS_MS[i] > IMAGE_RETRY_DELAYS_MS[i - 1]);
});
