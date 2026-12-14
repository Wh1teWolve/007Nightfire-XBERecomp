# The room server

Online matches meet here: a host gets an eight-letter code, the others join by it, and the server passes their packets on. PCs whose players both turned HIDE MY IP ADDRESS off tell each other their addresses through it and connect directly where they can. It is a Cloudflare Worker with one Durable Object a room ([src/index.js](src/index.js)); the game's side is [src/common/online.cpp](../src/common/online.cpp). An address may open twenty connections a minute, so that codes cannot be guessed. It keeps nothing of a room once its host has been gone for a minute.

A match hosted for everyone is listed at `/games` with its code, host's name, map, mode and number of players while its host is there. The server never gives out an address; it keeps that of a listed match's host as long as the match is listed, so that one home cannot fill the list. Other matches are found by their code alone.

It runs on Cloudflare's free plan. Past a day's free use it stops answering until the next day, and costs nothing.

To run one of your own:

```
npm install
npx wrangler login
npm run deploy
```

Then everyone puts its address in `online_server` in `settings.toml`, as `wss://nightfire-online.<your name>.workers.dev`.

`npm run dev` runs one on this PC for `online_server = "ws://127.0.0.1:8787"`, and `npm test` checks it.
