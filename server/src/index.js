// Rooms for online play: introduces the PCs of a match to each other by a six letter code, and passes their packets on
// while they cannot reach each other directly. One Durable Object a room. The other end is src/common/online.cpp.
//
// A text message is a word, a guest's number (to and from the host only) and the rest; a binary one is a packet, with
// the guest's number as its first byte to and from the host.
import { DurableObject } from "cloudflare:workers";

const kLetters = "BCDFGHJKLMNPQRSTVWXZ"; // those of the game's codename keyboard, and no words
const kCodeLength = 6;
const kMostGuests = 6;
const kMostPacket = 1401;
const kMostText = 512;
const kMostEachSecond = 1200; // of one PC's messages
const kHostAwayFor = 60_000; // ms the room waits for its host to come back

const kGone = 4000, kFull = 4001, kVersion = 4002, kTaken = 4003, kTooMuch = 4004;

function newCode() {
  const bytes = crypto.getRandomValues(new Uint8Array(kCodeLength));
  return Array.from(bytes, (b) => kLetters[b % kLetters.length]).join("");
}

const isCode = (code) => code?.length === kCodeLength && [...code].every((c) => kLetters.includes(c));

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const [, role, given] = url.pathname.split("/");
    if (role !== "host" && role !== "join") return new Response("Nightfire online rooms\n");
    if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") return new Response(null, { status: 426 });
    if (role === "join" && !isCode(given)) return new Response(null, { status: 404 });
    // a host that lost its connection asks for its old code
    const code = isCode(given) ? given : newCode();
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
    const number = room.next;
    await this.ctx.storage.put("room", { ...room, next: (number % 250) + 1 });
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

  tooMuch(socket) {
    const second = Math.floor(Date.now() / 1000);
    const rate = this.rates.get(socket);
    if (rate?.second !== second) {
      this.rates.set(socket, { second, count: 1 });
      return false;
    }
    return ++rate.count > kMostEachSecond;
  }

  webSocketMessage(socket, message) {
    if (this.tooMuch(socket)) return socket.close(kTooMuch);
    const { number } = socket.deserializeAttachment();
    if (typeof message === "string") return this.takeText(socket, number, message);
    if (message.byteLength > kMostPacket || message.byteLength < 2) return;
    if (number === 0) {
      const bytes = new Uint8Array(message);
      this.guest(bytes[0])?.send(bytes.subarray(1));
      return;
    }
    const passed = new Uint8Array(message.byteLength + 1);
    passed[0] = number;
    passed.set(new Uint8Array(message), 1);
    this.host()?.send(passed);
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
