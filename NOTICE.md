# Third-party material

- **MinHook** (`third_party/minhook`), BSD 2-Clause, © Tsuda Kageyu and contributors: see `third_party/minhook/LICENSE.txt`.
- **GTA VI NativeDB** (`data/nativedb.json`), CC BY 4.0, from ScriptHook VI's NativeDB as published in ViceHook
  (https://github.com/0x000NULL/vicehook): names, ids and parameter types of the game's script functions.
  `src/core/natives.gen.h` is generated from it. Licence: `data/LICENSE-nativedb`.
- How GTA VI's script-function handlers carry their own ids, and that PLAYER_PED_ID runs every frame on the game's
  script threads, was learned from ViceHook's documentation (MIT, https://github.com/0x000NULL/vicehook). JokerMenu's
  engine (`src/core/`) is written from scratch.

No code, art or data from Rockstar Games / Take-Two is included. GTA VI is a trademark of Take-Two Interactive.
