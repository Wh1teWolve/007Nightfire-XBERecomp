// Rooms for online play: introduces the PCs of a match to each other by a code of letters, and passes their packets on
// while they cannot reach each other directly. One Durable Object a room. The other end is src/common/online.cpp.
//
// A text message is a word, a guest's number (to and from the host only) and the rest; a binary one is a packet, with
// the guest's number as its first byte to and from the host. A host's whose first byte is 0 is for several guests: each
// part is a guest's number, its size in two bytes and that many bytes, and a guest gets its parts as size and bytes.
//
// Nobody is told anyone's address by the server itself: the PCs do that, and only if both allow it.
import { DurableObject } from "cloudflare:workers";

const kLetters = "BCDFGHJKLMNPQRSTVWXZ"; // those of the game's codename keyboard, and no words
const kCodeLength = 8, kOldCodeLength = 6; // copies from before 2026-12-13 know only the short ones
const kMostGuests = 7; // with the host, the people a match may have
const kMostMessage = 12_288;
const kMostText = 512;
const kMostEachSecond = 1200, kMostGuestEachSecond = 300; // of one PC's messages
const kMostTextEachSecond = 10;
const kMostBytesEachSecond = 512 * 1024;
const kMostVersion = 32;
const kLastNumber = 250;
const kHostAwayFor = 60_000; // ms the room waits for its host to come back

const kGone = 4000, kFull = 4001, kVersion = 4002, kTaken = 4003, kTooMuch = 4004;

function newCode(length) {
  let code = "";
  while (code.length < length) {
    const [byte] = crypto.getRandomValues(new Uint8Array(1));
    if (byte < 240) code += kLetters[byte % kLetters.length]; // every letter as likely as another
  }
  return code;
}

const isCode = (code) =>
  (code?.length === kCodeLength || code?.length === kOldCodeLength) && [...code].every((c) => kLetters.includes(c));

// whether one address asks too often, as one that guesses codes does; IPv6 gives a home many
async function asksTooOften(request, env) {
  const ip = request.headers.get("CF-Connecting-IP") ?? "";
  const home = ip.includes(":") ? ip.split(":").slice(0, 4).join(":") : ip;
  const { success } = (await env.ASKS?.limit({ key: home })) ?? { success: true };
  return !success;
}

function* parts(bytes, at, head) {
  while (at + head + 2 <= bytes.length) {
    const size = bytes[at + head] | (bytes[at + head + 1] << 8);
    const end = at + head + 2 + size;
    if (!size || end > bytes.length) return;
    yield { number: bytes[at], sized: bytes.subarray(at + head, end) };
    at = end;
  }
}

function joined(pieces) {
  const all = new Uint8Array(pieces.reduce((sum, p) => sum + p.length, 0));
  let at = 0;
  for (const piece of pieces) {
    all.set(piece, at);
    at += piece.length;
  }
  return all;
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const [, role, given] = url.pathname.split("/");
    if (role !== "host" && role !== "join") return new Response("Nightfire online rooms\n");
    if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") return new Response(null, { status: 426 });
    if (request.headers.has("Origin")) return new Response(null, { status: 403 }); // a web page, not the game
    if (role === "join" && !isCode(given)) return new Response(null, { status: 404 });
    if ((request.headers.get("X-Version") ?? "").length > kMostVersion) return new Response(null, { status: 400 });
    if (await asksTooOften(request, env)) return new Response(null, { status: 429 });
    // a host that lost its connection asks for its old code
    const code = isCode(given) ? given : newCode(request.headers.has("X-Long-Code") ? kCodeLength : kOldCodeLength);
    const to = new URL(`https://room/${role}/${code}`);
    return env.ROOMS.get(env.ROOMS.idFromName(code)).fetch(new Request(to, request));
  },
};

// takes the socket only to say why not, as the game cannot read a refused upgrade's body
function refuse(reason) {
  const [client, server] = Object.values(new WebSocketPair());
  server.accept();
  server.close(reason);
  return new Response(null, { status: 101, webSocket: client });
}

export class Room extends DurableObject {
  rates = new Map();

  host() {
    return this.ctx.getWebSockets("host").find((s) => s.readyState === WebSocket.OPEN);
  }
  guests() {
    return this.ctx.getWebSockets("guest").filter((s) => s.readyState === WebSocket.OPEN);
  }
  guest(number) {
    return this.guests().find((s) => s.deserializeAttachment().number === number);
  }

  async fetch(request) {
    const [, role, code] = new URL(request.url).pathname.split("/");
    const key = request.headers.get("X-Key") ?? "";
    const version = request.headers.get("X-Version") ?? "";
    const room = await this.ctx.storage.get("room");
    return role === "host" ? this.takeHost(room, code, key, version) : this.takeGuest(room, version);
  }

  async takeHost(room, code, key, version) {
    if (key.length < 16 || key.length > 64) return new Response(null, { status: 400 });
    if (room && room.key !== key) return refuse(kTaken);
    if (!room) await this.ctx.storage.put("room", { key, version, next: 1 });
    await this.ctx.storage.deleteAlarm();
    for (const old of this.ctx.getWebSockets("host")) old.close(kGone);
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server, ["host"]);
    server.serializeAttachment({ number: 0 });
    server.send(`code ${code}`);
    for (const guest of this.guests()) this.introduce(server, guest);
    return new Response(null, { status: 101, webSocket: client });
  }

  async takeGuest(room, version) {
    const host = this.host();
    if (!room || !host) return refuse(kGone);
    if (room.version !== version) return refuse(kVersion);
    if (this.guests().length >= kMostGuests) return refuse(kFull);
    // a number is not given again while there are others: its packets may still be on their way
    let number = room.next;
    while (this.guest(number)) number = (number % kLastNumber) + 1;
    await this.ctx.storage.put("room", { ...room, next: (number % kLastNumber) + 1 });
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server, ["guest"]);
    server.serializeAttachment({ number, here: "" });
    server.send("joined");
    return new Response(null, { status: 101, webSocket: client });
  }

  // what a guest said of where it is, once it has
  introduce(host, guest) {
    const { number, here } = guest.deserializeAttachment();
    if (here) host.send(`here ${number} ${here}`);
  }

  tooMuch(socket, number, message) {
    const second = Math.floor(Date.now() / 1000);
    let rate = this.rates.get(socket);
    if (rate?.second !== second) this.rates.set(socket, (rate = { second, count: 0, texts: 0, bytes: 0 }));
    rate.count++;
    rate.texts += typeof message === "string" && number ? 1 : 0;
    rate.bytes += message.byteLength ?? message.length;
    return (
      rate.count > (number ? kMostGuestEachSecond : kMostEachSecond) ||
      rate.texts > kMostTextEachSecond ||
      rate.bytes > kMostBytesEachSecond
    );
  }

  webSocketMessage(socket, message) {
    const { number } = socket.deserializeAttachment();
    if (this.tooMuch(socket, number, message)) return socket.close(kTooMuch);
    if (typeof message === "string") return this.takeText(socket, number, message);
    if (message.byteLength > kMostMessage || message.byteLength < 2) return;
    const bytes = new Uint8Array(message);
    if (number) return this.host()?.send(joined([Uint8Array.of(number), bytes]));
    if (bytes[0]) return this.guest(bytes[0])?.send(bytes.subarray(1));
    const byGuest = new Map();
    for (const part of parts(bytes, 1, 1)) {
      if (!byGuest.has(part.number)) byGuest.set(part.number, []);
      byGuest.get(part.number).push(part.sized);
    }
    for (const [to, pieces] of byGuest) this.guest(to)?.send(joined(pieces));
  }

  takeText(socket, number, text) {
    if (text.length > kMostText) return;
    if (number === 0) {
      const found = /^here (\d+) (.*)$/s.exec(text);
      if (found) this.guest(Number(found[1]))?.send(`here ${found[2]}`);
      return;
    }
    if (!text.startsWith("here ")) return;
    socket.serializeAttachment({ number, here: text.slice(5) });
    const host = this.host();
    if (host) this.introduce(host, socket);
  }

  async webSocketClose(socket) {
    this.rates.delete(socket);
    const { number } = socket.deserializeAttachment();
    if (number) return this.host()?.send(`gone ${number}`);
    if (!this.host()) await this.ctx.storage.setAlarm(Date.now() + kHostAwayFor);
  }
  webSocketError(socket) {
    return this.webSocketClose(socket);
  }

  // the host has not come back
  async alarm() {
    if (this.host()) return;
    for (const guest of this.guests()) guest.close(kGone);
    await this.ctx.storage.deleteAll();
  }
}
