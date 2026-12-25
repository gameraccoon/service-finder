# Service Finder

A small HiddenNsd (Network Service Discovery) server/client that lets a client find the IP address of a server on the local network, even when the server's IP changes. Discovery traffic uses rotating, unlinkable identification tags that are indistinguishable from random (instead of a plaintext service name, which some other similar protocols like Bonjour or Avahi use).

The code is based on the NSD, network, serialization, debug and crypto wrappers from [easy-photo-backup](https://github.com/gameraccoon/easy-photo-backup).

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

Both `ServerCli` and `ClientCli` prompt for the same shared secret when adding a pairing. The string is stretched with Argon2, hashed with BLAKE2b and split into an identification hash and an encryption key with domain-separated salts. Identification hash is used to generate randomly-looking identification tags based on the current day. Encryption key is used to encrypt the port that is sent back as a responce (mainly to make it look like random data as well).

Make sure the secret has a good amount of entropy, as there is no salting involved. Don't depend on it as a reliable identity hiding, since it uses predictable broadcast port, and the sizes of the sent data are predictable as well, so if someone really wants to dig into it, they may find ways to fingerprint it by other less reliable parameters. In any case, this app tries its best to not leak any extra data.

## Building

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

```sh
cd build && ctest --output-on-failure
```

## Running

All commands below accept `[--workingDir <path>]` to choose where configuration is stored (defaults to `.`).

Register a client on the server (you'll be prompted for the shared secret; the optional `--port` is the port that will be sent with the answer):

```sh
./build/ServerCli add <client-name> [--port 4242] [--workingDir <path>]
./build/ServerCli list [--workingDir <path>]
./build/ServerCli remove <client-name> [--workingDir <path>]
./build/ServerCli set-port <client-name> --port <port> [--workingDir <path>]
```

Start the server service to answer hidden discovery requests:

```sh
./build/ServerService [--workingDir <path>] [--discoveryPort <port>] [--tagsPerPeriod <count>]
```

Register the same shared secret on the client (you'll be prompted for it), then `resolve` the server's address:

```sh
./build/ClientCli add <server-name> [--workingDir <path>]
./build/ClientCli list [--workingDir <path>]
./build/ClientCli remove <server-name> [--workingDir <path>]
./build/ClientCli resolve <server-name> [--discoveryPort <port>] [--workingDir <path>]
```

`ClientCli resolve` prints the discovered server address with the advertised port.
