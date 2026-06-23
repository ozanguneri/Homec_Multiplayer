# Homec Co-op Survival Task Board

## Current Direction
Status: in-progress
Owner: codex

The project is being moved from MMO scope to a focused 4-player co-op survival game.

Primary product loop:
- Player enters with a nickname.
- Up to 4 players join the same island session.
- Players harvest resources, craft survival items, place/remove buildables, and use containers.
- Admin panel edits game content such as monsters, skills, loot, visuals, and map/gameplay tuning.

## Completed In This Pass
- Game server co-op mode clamps authenticated players and TCP connections to a 4-player session cap.
- Invalid game server integer/float environment values no longer crash startup.
- API database seed now creates/maintains a single co-op discovery entry: `Co-op Island` / `Island Session`.
- API clamps server/channel `max_players` and `current_players` to the co-op cap.
- Docker passes co-op discovery values (`SERVER_PUBLIC_IP`, `GAMESERVER_PORT`, `MAX_PLAYERS`) to the API.
- Admin API mutation surfaces now require an admin JWT role.
- Admin JWTs now include `role=admin` for admin accounts.
- Admin panel monster/skill/debug API calls now send a bearer token.
- Added API security tests that lock admin controllers to `role=admin` and verify admin JWT role emission.
- Admin panel native dependency verification now accepts vcpkg lib-only installs when runtime DLLs are not emitted.
- Client config default API URL is local by default.
- Legacy server/channel selection UI now treats full sessions as non-joinable.
- Co-op guest ids now use a shared guest-id namespace and normalized nickname keying.
- Guest id collisions now reject the new connection instead of force-logging out an unrelated player.
- File-backed co-op guests no longer load/save core state through MMO `characters` tables.
- Co-op guest position, HP/MP, hunger, thirst, stamina, and temperature now persist to `player_state.txt` beside the survival inventory save file.
- Added `scripts/smoke-coop-survival.ps1` for API discovery plus 4-authenticated-guest/5th-rejected smoke checks.

## P0 Next
- Replace default admin credentials with a real admin login/session UI in the admin panel.
- Replace nickname-only `coop:` auth with a server-issued signed guest ticket or account-backed identity.
- Run the new 4-guest smoke script against a live Docker/API/game-server stack.
- Review production docker mode before deploy; Development mode seeds dev accounts.

## P1 Next
- Create a true co-op Host/Join screen with nickname, host/IP, status, full-session messaging, and reconnect handling.
- Move survival object templates, craft recipes, and build costs out of hardcoded C++ into API/admin-managed content.
- Add admin reload/preview feedback so saved monster/skill/loot changes visibly reach the game server.
- Add persistence verification for world objects, inventory, containers, and vitals across server restart.
- Namespace all survival files by explicit world/session id instead of relying on operators to choose separate paths.

## P2 Cleanup
- Mark MMO-only class/skill/channel systems as legacy or consciously keep them as survival ARPG systems.
- Reduce docs that still call the game an MMO.
- Add CI for API build, formatter, and at least one C++ project build where Visual Studio tools are available.
