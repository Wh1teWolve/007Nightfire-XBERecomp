// Plays a host and its guests against a room server: node test.js [address], by default the one `npm run dev` starts.
import assert from "node:assert/strict";
import { randomBytes } from "node:crypto";

const base = process.argv[2] ?? "ws://127.0.0.1:8787";

function open(path, headers) {
  const socket = new WebSocket(base + path, { headers });
  socket.binaryType = "arraybuffer";
  const got = [], waiting = [];
  const put = (m) => (waiting.length ? waiting.shift()(m) : got.push(m));
  socket.onmessage = ({ data }) => put(typeof data === "string" ? data : [...new Uint8Array(data)]);
  socket.onclose = ({ code }) => put({ closed: code });
  const next = () =>
    got.length ? Promise.resolve(got.shift()) : new Promise((done, fail) => {
      waiting.push(done);
      setTimeout(() => fail(new Error(`nothing more on ${path}`)), 5000).unref();
    });
  return { next, send: (m) => socket.send(typeof m === "string" ? m : new Uint8Array(m)), close: () => socket.close() };
}

const key = randomBytes(16).toString("hex");
const mine = { "X-Key": key, "X-Version": "1" }, theirs = { "X-Version": "1" };

let host = open("/host", mine);
const code = (await host.next()).split(" ")[1];
assert.match(code, /^[A-Z]{6}$/);

const a = open(`/join/${code}`, theirs), b = open(`/join/${code}`, theirs);
assert.equal(await a.next(), "joined");
assert.equal(await b.next(), "joined");
a.send("here token-a 1.2.3.4:5");
const [, number] = (await host.next()).match(/^here (\d+) token-a 1\.2\.3\.4:5$/);
host.send(`here ${number} 6.7.8.9:10`);
assert.equal(await a.next(), "here 6.7.8.9:10");

a.send([1, 2, 3]);
assert.deepEqual(await host.next(), [Number(number), 1, 2, 3]);
host.send([Number(number), 9, 8]);
assert.deepEqual(await a.next(), [9, 8]);

assert.deepEqual(await open(`/join/${code}`, { "X-Version": "2" }).next(), { closed: 4002 });
assert.deepEqual(await open("/join/BBBBBB", theirs).next(), { closed: 4000 });
assert.deepEqual(await open(`/host/${code}`, { ...mine, "X-Key": "f".repeat(32) }).next(), { closed: 4003 });

// the host loses its connection and comes back to the same room
host.close();
host = open(`/host/${code}`, mine);
assert.equal(await host.next(), `code ${code}`);
assert.equal(await host.next(), `here ${number} token-a 1.2.3.4:5`);
a.send([4, 5]);
assert.deepEqual(await host.next(), [Number(number), 4, 5]);

const more = [];
for (let i = 0; i < 4; i++) more.push(open(`/join/${code}`, theirs));
for (const guest of more) assert.equal(await guest.next(), "joined");
assert.deepEqual(await open(`/join/${code}`, theirs).next(), { closed: 4001 });

a.close();
assert.equal(await host.next(), `gone ${number}`);
for (let i = 0; i < 3000; i++) b.send([1, 1]);
for (let m; (m = await b.next()); ) if (m.closed) { assert.equal(m.closed, 4004); break; }
console.log("all passed");
process.exit(0);
