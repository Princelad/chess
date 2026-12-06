# Player profiles — 19.3 first slice (design)

## Intent

Phase 19.3 gives any player a read-only profile: per-class ratings, record,
recent games, presence, and friendship state. This slice proves the whole
path — protocol, store aggregation, server reply, screen — with the two
entry points that always name an account (leaderboard rows and the friends
panel). The remaining entry points (lobby rows, chat names, game-over
opponent) and guest-shaped profiles follow in the same TODO item.

## Goals

- `PlayerProfileRequestMsg{name}` answered in any connection state; guests
  may ask (leaderboard browsing is open to guests).
- One reply carrying: account name, online flag, joined date, flat rating
  figures (same numbers the leaderboard shows), friendship state from the
  viewer's perspective, all five rating classes (missing classes read as
  factory 1500 ± 350 with 0/0/0 — no rows materialized), and up to five
  recent archived games.
- `ProfileScreen` pushed over the existing browse-only link from a
  leaderboard row and from a new Profile button in the friends panel.
- Wire guards mirror the existing append-only style; no schema change.

## Non-goals for this slice

- Rating sparkline (`rating_history` is written but not read yet).
- Guest-shaped profiles / unknown-vs-guest distinction (needs a by-name
  archive query; belongs with the chat/archive entry points).
- Lobby, chat, and game-over entry points.
- Actions on the profile (add friend, challenge, watch) — view-only.
- Direct invites (19.4) and lobby chat (19.5).

## Approach

One rich reply message, not split reads. The client already has no per-class
read over the wire, and archive reads are global/mine-only, so a split design
would add two round trips and a screen state machine for nothing. A single
`PlayerProfileMsg` matches `FriendListMsg`/`LeaderboardListMsg`: server does
the aggregation, the screen renders one state.

## Design

### net (append-only v2)

Client tag 34:

```cpp
struct PlayerProfileRequestMsg { std::string name; };
```

Server tag 28:

```cpp
struct ProfileClassRowMsg {
    std::string ratingClass;   // bullet/blitz/rapid/classical/unlimited
    double rating = 1500.0;
    double deviation = 350.0;
    int wins = 0, losses = 0, draws = 0;
};

struct PlayerProfileMsg {
    std::string name;
    bool online = false;
    std::int64_t joinedAt = 0;
    double rating = 1500.0;     // flat players-table figures
    double deviation = 350.0;
    int wins = 0, losses = 0, draws = 0;
    int friendStatus = 0;       // 0 none, 1 friends, 2 incoming, 3 outgoing
    std::vector<ProfileClassRowMsg> classes;  // always the five classes
    std::vector<ArchiveEntryMsg> recentGames; // up to 5
};
```

Read guards: name lengths, non-negative rating/deviation/counters, class
string length, classes ≤ 5, games ≤ 5, friendStatus 0..3. Serialization adds
the matching variant arms and debug strings. New name-length guard constants
beside the friend/lobby ones.

### db

`rating_class.h` gains the canonical list (single source for display order):

```cpp
inline constexpr std::array<const char*, 5> kRatingClasses =
    {"bullet", "blitz", "rapid", "classical", "unlimited"};
```

`PlayerStore::classRatingsFor(playerId)` returns one `ClassRating` per entry
of `kRatingClasses`, using the stored row when present and factory defaults
otherwise, in one SELECT. Read-only: a missing row is never inserted. Unit
test pins sparse defaults, stored values, and that the table stays empty.

Recent games reuse `GameStore::latestForPlayer(id, 5)` unchanged.

### server

`handlePlayerProfile(client, clients, players, games, name)` beside the
archive/leaderboard reads in the top-level dispatch (any connection state):

- `players == nullptr` → `ErrorMsg{"This server has no profiles"}`.
- `byName` miss → `ErrorMsg{"No account named '<name>'"}` (guests deferred).
- Clean the incoming name like the friend verbs do (bounded, no empty).
- Online: `onlineAccountClient(clients, id) != nullptr`.
- Friendship: scan the viewer's `friendsOf` for the target id (viewers
  without `playerId` read 0).
- Recent games: `games ? latestForPlayer(id, 5) : empty`, mapped with the
  existing `toArchiveEntries`.
- Fields are clamped to the wire limits before send.

### client

`client/src/screens/profile_screen.{h,cpp}`, a `Screen` shaped like
`LeaderboardScreen` (620 × 560 panel at 170,40, `Panel`/`Label`/`Button`,
tokens only):

- ctor sends the request (guarded by `ConnectionState::Connected`).
- `update()` polls the connection and consumes `PlayerProfileMsg`/`ErrorMsg`.
- Draw: title with name and an online/offline note; header with flat rating,
  deviation, W/L/D and joined date; five class rows; up to five recent-game
  rows; "OK" button and Esc both `goBack()`.
- The screen never disconnects: it is pushed over a link its opener owns;
  popping returns to the still-live leaderboard/friends screen.

Entry wiring:
- `LeaderboardScreen`: rows become clickable (`setOnClick` pushes
  `ProfileScreen`); they keep their muted row style.
- `FriendsScreen`: a Profile button on the actions row (action widths
  retuned to fit seven controls) pushes the selected account's profile.

### tests

- `tests/net/protocol_test.cpp`: round-trip of both messages incl. the
  class rows and recent games; garbage guards (counts, negative figures,
  long names, bad friend status).
- `tests/db/player_store_test.cpp`: `classRatingsFor` — five rows for a
  fresh account, stored values replace defaults, sparse DB stays empty.
- `tests/e2e/profile_test.cpp` (registered in `tests/CMakeLists.txt`): logged-in
  accounts see each other's profile (online, joinedAt > 0, five default
  classes, empty games), friendship status flips 0 → 3 → 1 → 0 across
  request/accept/remove, unknown name is an error, and a guest connection
  can read a profile.

## What is left to the builder

Exact row labels/formatting, whether the class table shows all five classes
or only non-default ones (default: all five, so the layout is stable), and
the friendship-state text.
