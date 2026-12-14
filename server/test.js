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
const mine = { "X-Key": key, "X-Version": "1", "X-Long-Code": "1" }, theirs = { "X-Version": "1" };

let host = open("/host", mine);
const code = (await host.next()).split(" ")[1];
assert.match(code, /^[A-Z]{8}$/);

const games = async (version = "1") => {
  await new Promise((done) => setTimeout(done, 3200)); // the list is kept for three seconds
  const answer = await fetch(base.replace(/^ws/, "http") + "/games", { headers: { "X-Version": version } });
  const [head, ...lines] = (await answer.text()).trimEnd().split("\n");
  assert.equal(head, `games ${lines.length}`);
  return lines.filter((line) => line.startsWith(code));
};
assert.deepEqual(await games(), []); // not unless the host says so
host.send("list 9 1 2 3 4 0 Bond"); // more players than there may be
host.send("list 2 1 2 3 4 0 Bond\nXXXXXXXX 1 1 1 1 1 0 Fake");
host.send("list 2 536870913 117440550 0 3 0 J\u00e4ger 7");
assert.deepEqual(await games(), [`${code} 2 536870913 117440550 0 3 0 J\u00e4ger 7`]);
assert.deepEqual(await games("2"), []);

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

// several at once, for several guests; what does not fit its size is left out
b.send("here token-b");
const [, other] = (await host.next()).match(/^here (\d+) token-b$/);
host.send([0, Number(number), 2, 0, 7, 7, Number(other), 1, 0, 6, Number(number), 1, 0, 5, Number(other), 200, 0, 1]);
assert.deepEqual(await a.next(), [2, 0, 7, 7, 1, 0, 5]);
assert.deepEqual(await b.next(), [1, 0, 6]);

assert.deepEqual(await open(`/join/${code}`, { "X-Version": "2" }).next(), { closed: 4002 });
assert.deepEqual(await open("/join/BBBBBBBB", theirs).next(), { closed: 4000 });
assert.deepEqual(await open(`/host/${code}`, { ...mine, "X-Key": "f".repeat(32) }).next(), { closed: 4003 });

// the host loses its connection and comes back to the same room
host.close();
assert.deepEqual(await games(), []);
host = open(`/host/${code}`, mine);
assert.equal(await host.next(), `code ${code}`);
assert.deepEqual([await host.next(), await host.next()].sort(), [`here ${number} token-a 1.2.3.4:5`, `here ${other} token-b`].sort());
a.send([4, 5]);
assert.deepEqual(await host.next(), [Number(number), 4, 5]);

const old = open("/host", { "X-Key": key, "X-Version": "0" });
assert.match((await old.next()).split(" ")[1], /^[A-Z]{6}$/);
old.close();

const more = [];
for (let i = 0; i < 5; i++) more.push(open(`/join/${code}`, theirs));
for (const guest of more) assert.equal(await guest.next(), "joined");
assert.deepEqual(await open(`/join/${code}`, theirs).next(), { closed: 4001 });

a.close();
assert.equal(await host.next(), `gone ${number}`);
for (let i = 0; i < 3000; i++) b.send([1, 1]);
for (let m; (m = await b.next()); ) if (m.closed) { assert.equal(m.closed, 4004); break; }

if (process.argv[3] === "limit") { // Cloudflare counts loosely: it lets some forty through before it refuses most
  let refused = 0;
  for (let i = 0; i < 120; i++) {
    const socket = new WebSocket(base + "/join/CCCCCCCC", { headers: theirs });
    await new Promise((done) => {
      socket.onerror = () => done(refused++);
      socket.onclose = () => done();
    });
  }
  assert.ok(refused > 5, `${refused} refused`);
}
console.log("all passed");
process.exit(0);
