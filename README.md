# Service Finder

A small HiddenNsd (Network Service Discovery) server/client that lets a client find the IP address of a server on the local network, even when the server's IP changes. Discovery traffic uses rotating, unlinkable identification tags instead of a plaintext service name.

The code is based on the NSD, network, serialization, debug and crypto helper parts of [easy-photo-backup](../easy-photo-backup).

## Project structure

- `CommonShared` - shared HiddenNsd protocol implementation, secret derivation from a user-provided string, network/serialization/debug helpers, and the vendored `monocypher` library.
- `ClientShared` - reusable client-side HiddenNsd discovery logic: derives credentials from the secret and reports discovered servers.
- `ServerShared` - reusable server-side HiddenNsd service logic.
- `ServerCli` - server executable that answers hidden discovery requests.
- `ClientCli` - thin client executable that configures `ClientShared` and prints its results.

## Shared secret

Both applications require the same `--secret <string>`. The string is hashed with BLAKE2b and split into an identification hash and an encryption key with domain-separated salts. Password stretching with Argon2 is intentionally out of scope for now.

## Building

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Tests are built and run automatically by default. To disable them, configure with
`-DWITH_TESTS=OFF`. To run them manually afterwards:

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
