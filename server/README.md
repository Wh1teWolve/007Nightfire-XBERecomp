# The room server

Online matches meet here: a host gets a six-letter code, the others join by it, and the server tells the PCs of each other so that they can connect directly. Where they cannot, it passes their packets on. It is a Cloudflare Worker with one Durable Object a room ([src/index.js](src/index.js)); the game's side is [src/common/online.cpp](../src/common/online.cpp). It keeps nothing of a room once its host has been gone for a minute.

It runs on Cloudflare's free plan. Past a day's free use it stops answering until the next day, and costs nothing.

To run one of your own:

```
npm install
npx wrangler login
npm run deploy
```

Then everyone puts its address in `online_server` in `settings.toml`, as `wss://nightfire-online.<your name>.workers.dev`.

`npm run dev` runs one on this PC for `online_server = "ws://127.0.0.1:8787"`, and `npm test` checks it.
