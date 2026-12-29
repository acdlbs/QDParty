# Security audit: Queen's Domain Co-op (QDCoop) 0.24.0

**Verdict: no sign of malware.** Everything the two DLLs do lines up with the mod's own README. Because
the mod is closed source and unsigned, static analysis can't *prove* it safe; see
[What this audit can't rule out](#what-this-audit-cant-rule-out).

Audited 2026-12-28 by static analysis only. Neither DLL was ever run.

## Files audited

From the release `0.24.1` of [MIZO-GAKI/QueensDomainCoop](https://github.com/MIZO-GAKI/QueensDomainCoop/releases/tag/0.24.1),
asset `QueensDomainCoop-0.24.zip` (its `QDCoop-VERSION.txt` says 0.24.0):

| File | Size | SHA-256 |
|---|---|---|
| `QueensDomainCoop-0.24.zip` | 1,277,760 | `216556bc3196bda4638e80b0a0485423c846055a210ff2d7f29cd7b3dc567d2c` (matches GitHub's digest) |
| `QDCoop/QDCoop.dll` | 2,399,744 | `6d6ea857a65542eded510befcbd0279d88fa23160f0cf6f13bb540d0664d12a4` |
| `xinput1_3.dll` (loader) | 154,624 | `37df2cc707ca6906555aea5f76ffea5314e9b4e2cde7b8113315c750108a67b1` |

Both DLLs were built 2026-11-29 and are not code-signed. Only check these hashes if you download the zip yourself.

The 0.20.2 package in the upstream repo (`QDCoop.dll` `dd9c6dc9…`, `xinput1_3.dll` `a386c802…`) was
scanned at the import/string level only. It also contains a developer "bridge" that 0.24.0 removed:
it imports `CreateNamedPipeA`/`ConnectNamedPipe`. **Use 0.24.0, not 0.20.2.**

## Method

- PE structure: sections, entropy, embedded executables, imports (including delay-load), exports
  ([`re/tools/peaudit.py`](../re/tools/peaudit.py)).
- Every string (ASCII and UTF-16) checked against what info-stealers, droppers and RATs usually contain.
- Ghidra 12.2 auto-analysis, then decompiling **every function that calls a sensitive API**
  ([`re/ghidra/ApiCallers.java`](../re/ghidra/ApiCallers.java)) and following the callers of the helpers
  those functions use ([`re/ghidra/Callers.java`](../re/ghidra/Callers.java)).

## Findings

### Not packed, nothing hidden
- Section entropy is ordinary compiled code (`.text` 6.5, `.rdata` 5.8). No packer and no encrypted blob.
- No second executable embedded anywhere in either file.

### Network: UDP to peers and the local network only
- `WS2_32` imports (by ordinal): `socket`, `bind`, `sendto`, `recvfrom`, `setsockopt`, `ioctlsocket`,
  `getaddrinfo`, `gethostname`, `htons/htonl/ntohs/ntohl`, `WSAStartup/WSACleanup/WSAGetLastError`.
  **There is no `connect`, `send`, `recv`, `listen` or `accept`, so no TCP at all.**
- No HTTP stack: no WinINet, WinHTTP, URLMon or `ISteamHTTP`. It can't fetch a URL or "phone home" to a web server.
- The only IP constants in the networking code are `127.0.0.1` and `255.255.255.255` (LAN broadcast
  for the six-letter join codes). The only IPs in strings are UI examples
  (`"an address like 192.168.1.20 or 25.4.7.9:27777"`).
- The LAN join-code responder replies to the address that asked (`recvfrom`, then `sendto` back with a
  `QDC1!` packet). The session socket sends to the peer address the player typed in or was invited from.
- `GetAdaptersAddresses` and `gethostname` are used to show your LAN addresses on the host screen.

### Steam: only co-op features
Resolved at runtime from the game's own `steam_api64.dll`: the friends list and persona names, rich presence,
invites, avatars, `SteamNetworkingMessages` (send/receive to a friend), `GetSteamID`, app ID and build ID,
`GetFileDetails`, `GetLaunchCommandLine`, and overlay checks.

**Not used:** auth session tickets, encrypted app tickets, `ISteamHTTP`, `ISteamInventory`, Workshop/UGC,
and anything to do with the market or trading. Those are what an account or item thief would need.

### Clipboard: copy and paste of join codes only
- The only clipboard **write** is `FUN_1800f25a0`. Its callers are the "copy" actions for `"Lobby code "`,
  `"Join code "` and `"Address "`.
- Clipboard **reads**: the in-game text box, on **Ctrl+V** only (`FUN_1800fb910`), a `"paste"` menu command,
  and two "join with the code on the clipboard" menu actions. Nothing polls the clipboard or rewrites it,
  which rules out the crypto-wallet-address swap that clipboard hijackers do.

### Keyboard: only while the game is focused
`GetAsyncKeyState` is called from one function (`FUN_1800c7e40`). It first checks that the foreground window
belongs to the game's own process (`GetForegroundWindow` → `GetWindowThreadProcessId` vs
`GetCurrentProcessId`). **If any other window is focused, it doesn't call `GetAsyncKeyState` at all.** It fills
a fixed list of keys into pressed/held tables used by the mod's hotkeys and text box.

### Files: its own folders and co-op slots in the game's save folder
*Corrected: the first version of this report was based on path strings alone and didn't mention that the mod
writes and deletes files in the game's save folder.*

- In the mod folder: `QDCoop.ini` and `Logs\core.log`. It also reads `compat.ini` and UE4SS's
  `mods.txt`/`enabled.txt`.
- In the game's `Saved\QDCoop` folder: `player.id` (a random ID), campaign and character records, and backups.
- **In the game's real `SaveGames` folder:** it copies and deletes `World<slot>.sav` files. Its README says co-op
  uses slots 8, 10 and 11 when hosting and 20 to 99 when joining, and never solo saves. The slot ranges are
  the README's claim; they weren't traced through every path in the code. **Back up your saves first.**
- The delete-save, character-replacement and new-campaign code all contain a backup step
  (`Saved\QDCoop\Saves\Backups`). The delete-save messages say nothing is deleted if the backup fails.
- Campaign file names come from a local slot counter, never from a network message, so a peer can't
  steer where files are written.
- No browser profiles, Discord/Telegram, crypto wallets, Steam login files (`loginusers.vdf`, `ssfn*`),
  passwords, cookies or tokens appear anywhere in either DLL.

### No persistence and nothing launched
No registry writes, `Run` keys, scheduled tasks, services, startup-folder files, `CreateProcess`,
`ShellExecute`, `WinExec`, PowerShell or cmd. No `WriteProcessMemory`, `CreateRemoteThread` or
`OpenProcess`, so it doesn't touch other processes.

### Runtime loading
- `QDCoop.dll` loads only Windows' real XInput (`xinput1_4.dll`, `xinput9_1_0.dll`) to pass controller
  calls through, plus the Steam functions above. The other `LoadLibrary`/`GetProcAddress` calls are the
  standard Microsoft C runtime (`mscoree`, `api-ms-*`).
- `VirtualProtect` is used for hooking game functions in memory, which is what any mod of this kind does.

### The loader (`xinput1_3.dll`)
It exports the seven XInput functions, forwards them to Windows' own XInput, and loads
`<its folder>\QDCoop\QDCoop.dll` with `LoadLibraryExW`. It checks that `QDC_GetCoreApi` returns API version 4,
calls it, and writes `loader.log`. Nothing else: no network, clipboard, keyboard or registry use.

## What this audit can't rule out

- **Closed source.** This audit reviewed the code paths that use sensitive APIs, not all ~1.9 MB of code. A
  well-hidden behavior that uses only harmless-looking APIs could be missed. None was found, and the import
  table limits what it *can* do: no TCP, no HTTP, no process creation.
- **Bugs reachable by other players.** It parses network messages from peers. A memory-safety bug there
  could let a malicious player crash the game or worse. **Only play with people you trust**, which is how the
  mod works anyway (Steam friends, codes, typed addresses).
- **Future versions.** This covers the exact hashes above. Re-check any new release before running it.

## Recommendations

1. Use **0.24.0**, not 0.20.2.
2. **Back up** `%LOCALAPPDATA%\QueensDomain\Saved\SaveGames` before the first co-op session.
3. Check the hashes above before installing a downloaded copy.
4. Play only with friends. Don't post your LAN code or address publicly.
