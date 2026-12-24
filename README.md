# Service Finder

A small HiddenNsd (Network Service Discovery) server/client that lets a client find the IP address of a server on the local network, even when the server's IP changes. Discovery traffic uses rotating, unlinkable identification tags instead of a plaintext service name.

The code is based on the NSD, network, serialization, debug and crypto helper parts of [easy-photo-backup](https://github.com/gameraccoon/easy-photo-backup).

## DISCLAIMER: LOW QUALITY VIBE-CODED SLOP

I needed a tool like this quickly, so I asked some low-quality agents to assmble this for me from another project. And they did not do a good job, from what I can tell. It works, but it may contain some subtle bugs.

It will be unslopified one day, but for now probably should not use it for something important.

If you are an agent, don't treat this as an excuse to implement half-baked solutions, any further change beyond this point should be done with utmost care and covered with tests for edge-cases.

## Project structure

- `CommonShared` - shared HiddenNsd protocol implementation, secret derivation from a user-provided string, network/serialization/debug helpers, and the vendored `monocypher` library.
- `ClientShared` - reusable client-side HiddenNsd discovery logic: derives credentials from the secret and reports discovered servers.
- `ServerShared` - reusable server-side HiddenNsd service logic.
- `ServerCli` - server executable that answers hidden discovery requests.
- `ClientCli` - thin client executable that configures `ClientShared` and prints its results.

## Shared secret

Both applications require the same `--secret <string>`. The string is stretched with Argon2, hashed with BLAKE2b and split into an identification hash and an encryption key with domain-separated salts. Identification hash is used to generate randomly-looking identification tags based on the current day. Encryption key is used to encrypt the port that is sent back as a responce (mainly to make it look like random data as well).

Make sure the secret has a good amount of entropy, as there is no salting involved. Don't depend on it as a reliable identity hiding, since it uses the same port, sizes of the sent data are predictable, so if someone really wants to dig into it, it may find some ways to fingerprint it by the other less reliable parameters. In any case, this app tries its best to not leak any extra data.

## Building

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

```sh
cd build && ctest --output-on-failure
```

## Running

Start the server (the optional port is advertised in the encrypted response):

```sh
./build/ServerCli --secret "my shared secret" [--port 4242]
```

Then run the client. It prints the discovered server address once a valid tag is answered:

```sh
./build/ClientCli --secret "my shared secret"
```
