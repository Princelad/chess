#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <chess/types.h>

namespace chess {
namespace net {

enum class GameResult : int {
    WhiteWins,
    BlackWins,
    Draw,
    Resignation,
    Abort,
};

enum class GameOverReason : int {
    Checkmate,
    Stalemate,
    FiftyMove,
    Repetition,
    InsufficientMaterial,
    Resignation,
    Disconnection,
    Abort,
    AgreedDraw,
    Timeout, // flag fall (11.1); appended last for protocol v2 compatibility
    // Variant endings (20): all appended after Timeout so no old tag moves.
    KingToCenter,
    ThreeChecks,
    AntichessWin,
    VariantDraw,
};

// Time control in the wire form ("5+3"). Empty = the unlimited game,
// exactly what every pre-clock message still produces.
struct TimeControl {
    std::int64_t baseSeconds = 0;
    std::int64_t incrementSeconds = 0;
    bool unlimited = true;
};

// Parses the JoinMsg/WelcomeMsg form: "base+increment" (minutes). Anything
// malformed — empty, no '+', non-digit parts — is the unlimited game,
// never trust the payload.
TimeControl parseTimeControl(std::string_view tc);

// Parses the daily/correspondence pacing form "<days>d" (22.2): 1..14 days
// per move, the lichess-style range. Lives BESIDE parseTimeControl on
// purpose: a daily string is not a live clock, so parseTimeControl keeps
// reading it as unlimited and a live match can never start one. Anything
// else (a "5+3" control, junk, 0 or >14 days) is not a daily control.
std::optional<int> parseDailyTimeControl(std::string_view tc);

// Game-variant tag carried by JoinMsg/WelcomeMsg (12.1). Exactly
// "chess960" selects the Chess960 Start Position game; anything else —
// including a hostile or future-unknown string — is the standard game,
// never trust the payload.
constexpr const char* Chess960Variant = "chess960";
std::string sanitizeVariant(std::string_view variant);

// ── Client → Server ─────────────────────────────────────────────────────────

// The time control requested at pairing ("5+3" style, or empty for the
// legacy unlimited game) plus the game variant (sanitizeVariant form).
// Pairing only matches clients equal on both strings.
struct JoinMsg {
    std::string name;
    std::string timeControl = {};
    std::string variant = {};  // empty = standard (12.1; trailing, append-only)
};

struct MoveMsg {
    std::string san;
};

struct DrawOfferMsg {};
struct DrawAcceptMsg {};
struct DrawDeclineMsg {};
struct ResignMsg {};

struct ChatMsg {
    std::string text;
};

struct PingMsg {};

// Password login / transparent registration. Guests never send it.
struct LoginMsg {
    std::string name;
    std::string password;
};

// Game-archive request: the latest completed games, optionally restricted to
// one's own account (mineOnly applies to logged-in players; a guest gets the
// global list server-side). limit 0 = server default; values above 100 clamp
// (the server's clamp mirrors the MaxArchiveEntries wire guard).
struct ArchiveRequestMsg {
    int limit = 50;
    bool mineOnly = false;
};

// Fetch one completed game by archive id; answered with ArchiveGameMsg or
// an ErrorMsg when the id is unknown.
struct ArchiveGetMsg {
    std::int64_t id = 0;
};

// Leaderboard request (10.4): top-N registered accounts by rating. limit 0 or
// negative = server default; the server clamps to its wire maximum. Answered
// in any connection state, like the archive messages.
struct LeaderboardRequestMsg {
    int limit = 50;
};

// Token-based rejoin (11.2): sent on a fresh connection to reclaim one's
// seat in a live game after a mid-game drop. The token arrives per seat in
// WelcomeMsg; anything else unlocks nothing.
struct ResumeMsg {
    std::string token;
};

// Takeback (11.3): a player asks to retract the last full move (their own
// ply plus the opponent's reply), returning the board to the position where
// they went on move. Heard only while the requester is exactly in that
// frame (on the move, >= 2 plies, everyone still seated); the asked seat
// answers accept/decline — a server bot answers itself. A pending request
// dissolves on the next accepted move, a decline (or the requester's own
// self-cancel), a disconnect, or the game ending.
struct TakebackRequestMsg {};
struct TakebackAcceptMsg {};
struct TakebackDeclineMsg {};

// Rematch (11.7): a post-game offer to play the same pairing again with
// colors swapped, on the connection that just finished. Heard only while
// the finished match still sits in its retention window and the opponent's
// seat is present; the asked seat answers accept/decline — a server bot
// answers itself. There is no separate "accepted" server message: the
// fresh WelcomeMsg of the newly created match is the acceptance signal for
// both seats. A pending offer dissolves on a decline (or the requester's
// own self-cancel), either seat's departure, or the retention window
// lapsing.
struct RematchRequestMsg {};
struct RematchAcceptMsg {};
struct RematchDeclineMsg {};

// Arena (12.3) / Swiss (18.3): join the tournament lobby for one
// (timeControl, variant) combination. The name rides along only for guest
// connections (the same validation JoinMsg applies server-side); logged-in
// players leave it empty — the server keeps the account name. Joining an
// event already joined by this connection is an idempotent re-affirmation;
// joining a different event silently moves this connection over.
// `rounds` 0 = arena; 3/5/7 = Swiss with that many rounds (anything else is
// treated as arena). Appended last: legacy packets fail deserialization.
struct TournamentJoinMsg {
    std::string name;
    std::string timeControl;
    std::string variant;
    int rounds = 0;
};

// Stop pairing me in the arena: the row (and its scores) drops and no
// further pairing includes this connection. Refused while a game is still
// being played — finish it first.
struct TournamentLeaveMsg {};

// Standings refresh for the arena the connection belongs to. Answered in
// any connection state, like the archive/leaderboard reads; a connection
// without arena membership gets an ErrorMsg.
struct TournamentStandingsRequestMsg {};

// Spectators (12.4): watch a live game. `name` identifies either seat's
// player name; empty = the server picks any game in progress. A watching
// connection is read-only over the board — moves, clocks and the result
// arrive exactly as the seats see them, replies to play verbs are the
// ordinary in-match errors.
struct SpectateMsg {
    std::string name;
};

// Stop watching the current live game; the connection stays open and may
// spectate another game (or idle). The game-over broadcast releases every
// watcher by itself.
struct SpectateStopMsg {};

// ── Private challenges (18.1) ───────────────────────────────────────────────

// Create a "play a friend" challenge. `color` is the creator's seat:
// 0 = White, 1 = Black, 2 = random (resolved server-side at creation).
// `name` carries the guest display name — accounts keep their login name,
// the same rule TournamentJoinMsg applies. One live challenge per
// connection; a second create is refused.
struct ChallengeCreateMsg {
    std::string timeControl;
    std::string variant;
    int color = 2;
    std::string name;
};

// Accept a challenge by its 6-character code (case-insensitive). `name` as
// above (guest display name; ignored for accounts).
struct ChallengeAcceptMsg {
    std::string code;
    std::string name;
};

// Cancel one's own live challenge; a code owned by someone else is a no-op.
struct ChallengeCancelMsg {
    std::string code;
};

// ── Open-game lobby (18.2) ──────────────────────────────────────────────────

// Ask for a read-only snapshot of the queue and the live games. Answered in
// any connection state (archive/leaderboard parity).
struct LobbyRequestMsg {
};

// Directed pairing: play the named queued player on the exact terms the
// clicked row showed. A stale row (left the queue, re-queued elsewhere) is
// refused server-side. `name` is the guest display name (accounts ignore it).
struct PairWithMsg {
    std::string opponent;
    std::string timeControl;
    std::string variant;
    std::string name;
};

// ── Friends (19.1/19.2) ─────────────────────────────────────────────────────

// Read the account's friend list. Answered in any connection state
// (archive/leaderboard parity); guests get an ErrorMsg.
struct FriendListRequestMsg {};

// The four mutation verbs all name the other account. The server resolves
// the name case-insensitively; every success answers with a fresh
// FriendListMsg, and the other side (when online) gets a FriendNoticeMsg.
struct FriendRequestMsg {
    std::string name;
};
struct FriendAcceptMsg {
    std::string name;
};
struct FriendDeclineMsg {
    std::string name;
};
struct FriendRemoveMsg {
    std::string name;
};

// Read-only public profile of any account (19.3). Answered in every
// connection state; guests may ask. The five rating classes always come
// back (factory defaults where the account has not played) and the recent
// games list is capped at MaxProfileGames.
struct PlayerProfileRequestMsg {
    std::string name;
};

// ── Direct invites (19.4) ───────────────────────────────────────────────────

// Invite an online account to a private game on the sender's terms.
// `color` is the sender's seat: 0 = White, 1 = Black, 2 = random (resolved
// server-side when the invite is accepted). One live invite per connection;
// it expires after 60 s or when either side moves on.
struct InviteMsg {
    std::string target;
    std::string timeControl;
    std::string variant;
    int color = 2;
    // Guest display name (accounts keep their login name), as in the
    // challenge payloads.
    std::string name;
};

// Accept the live invite from the named account (case-insensitive).
struct InviteAcceptMsg {
    std::string from;
    std::string name;
};

// Decline an incoming invite, or withdraw one's own; a name with no live
// invite is a no-op.
struct InviteDeclineMsg {
    std::string from;
    std::string name;
};

// ── Lobby chat (19.5) ──────────────────────────────────────────────────────

// One line for the open-game lobby. Idle connections only (seats and
// spectators are refused); `name` is the guest display name as in the
// challenge/invite payloads (accounts keep their login name).
struct LobbyChatMsg {
    std::string text;
    std::string name;
};

// ── Opening explorer (21.1) ────────────────────────────────────────────────

// Archive-derived move statistics for one position. `fen` is any FEN for the
// position — the server keeps only its four identity fields (placement, side
// to move, castling, en passant). limit 0 = server default; the server clamps
// to MaxExplorerRows. Answered in any connection state.
struct ExplorerRequestMsg {
    std::string fen;
    int limit = 10;
};

// ── Daily / correspondence (22.3) ──────────────────────────────────────────

// Start a daily game as White with the Black seat open; another account
// claims it with DailyJoinMsg. daysPerMove 1..14 (the "Nd" wire form).
struct DailyCreateMsg {
    std::string variant;  // sanitizeVariant form; empty = standard
    int daysPerMove = 1;
};

// Claim the open Black seat of a waiting daily game.
struct DailyJoinMsg {
    std::int64_t id = 0;
};

// Every daily game this account seats, newest first.
struct DailyListRequestMsg {};

// Fetch one daily game (the full SAN chain + seats + deadlines).
struct DailyOpenMsg {
    std::int64_t id = 0;
};

struct DailyMoveMsg {
    std::int64_t id = 0;
    std::string san;
};

struct DailyResignMsg {
    std::int64_t id = 0;
};

// Offer a draw; persisted for 24 h and answered on the opponent's next open.
struct DailyDrawOfferMsg {
    std::int64_t id = 0;
};

struct DailyDrawAnswerMsg {
    std::int64_t id = 0;
    bool accept = false;
};

// Fair-play report (23.5): report an opponent by display name with a short
// reason. Answered in any connection state; the server stores the row for
// admin review (`chess-server --reports`) and never bans automatically.
struct ReportPlayerMsg {
    std::string target;
    std::string reason;
};

using ClientMessage = std::variant<
    JoinMsg,
    MoveMsg,
    DrawOfferMsg,
    DrawAcceptMsg,
    DrawDeclineMsg,
    ResignMsg,
    ChatMsg,
    PingMsg,
    LoginMsg,
    ArchiveRequestMsg,
    ArchiveGetMsg,
    LeaderboardRequestMsg,
    ResumeMsg,
    TakebackRequestMsg,
    TakebackAcceptMsg,
    TakebackDeclineMsg,
    RematchRequestMsg,
    RematchAcceptMsg,
    RematchDeclineMsg,
    TournamentJoinMsg,
    TournamentLeaveMsg,
    TournamentStandingsRequestMsg,
    SpectateMsg,
    SpectateStopMsg,
    ChallengeCreateMsg,
    ChallengeAcceptMsg,
    ChallengeCancelMsg,
    LobbyRequestMsg,
    PairWithMsg,
    FriendListRequestMsg,
    FriendRequestMsg,
    FriendAcceptMsg,
    FriendDeclineMsg,
    FriendRemoveMsg,
    PlayerProfileRequestMsg,
    InviteMsg,
    InviteAcceptMsg,
    InviteDeclineMsg,
    LobbyChatMsg,
    ExplorerRequestMsg,
    DailyCreateMsg,
    DailyJoinMsg,
    DailyListRequestMsg,
    DailyOpenMsg,
    DailyMoveMsg,
    DailyResignMsg,
    DailyDrawOfferMsg,
    DailyDrawAnswerMsg,
    ReportPlayerMsg
>;

// ── Server → Client ─────────────────────────────────────────────────────────

struct WelcomeMsg {
    Color color;
    std::string opponent;
    double rating = 1500.0;   // opponent's pre-game rating
    double deviation = 350.0;
    bool rated = false;       // both players registered and the game counts
    std::string timeControl = {};  // "5+3" or empty = unlimited (11.1)
    // Per-seat rejoin credential (11.2): a mid-game drop is recovered on a
    // fresh connection by sending it back in ResumeMsg.
    std::string resumeToken = {};
    // Game variant (12.1, sanitizeVariant form) and the Chess960 start
    // position the server rolled at pairing; both empty = standard start.
    // Trailing appended fields — legacy-shaped packets fail to deserialize
    // as intended.
    std::string variant = {};
    std::string startFen = {};
    // Arena game (12.3): the pairing came from a tournament lobby rather
    // than the matchmaking queue. Arena games never rate; the client's
    // game-over screen swaps its rematch controls for "return to arena".
    // `rounds` distinguishes the formats on the return path: 0 = arena,
    // N = a Swiss event of N rounds. Trailing appended — legacy-shaped
    // packets fail to deserialize.
    bool arena = false;
    int rounds = 0;
};

struct OpponentJoinedMsg {
    std::string name;
};

struct OpponentLeftMsg {};

struct ServerMoveMsg {
    std::string san;
    // Remaining time of the player now on the move, in milliseconds.
    // 0 = no clock (unlimited game). 11.1: synced with every move broadcast.
    std::int32_t remainingMs = 0;
    // How many spectators are watching the match (12.4). Trailing appended
    // — legacy-shaped packets fail to deserialize as intended. The count
    // rides the move broadcast so seats and watchers refresh it exactly
    // when the position changes; 0 = nobody watching.
    std::int32_t spectators = 0;
};

struct ServerDrawOfferMsg {};
struct ServerDrawDeclineMsg {};

struct GameOverMsg {
    GameResult result;
    GameOverReason reason;
};

struct ServerChatMsg {
    std::string name;
    std::string text;
};

struct PongMsg {};

struct ErrorMsg {
    std::string message;
};

// Identity/own rating; sent after login and re-sent whenever a rated game
// changes the account's rating.
struct ProfileMsg {
    std::string name;
    double rating = 1500.0;
    double deviation = 350.0;
    bool isGuest = true;
    // Open daily games where it is this account's move (22.3); trailing
    // append-only field, stamped at login.
    std::int32_t dailyYourMove = 0;
};// One row of the game archive: enough for a list, not the moves themselves.
struct ArchiveEntryMsg {
    std::int64_t id = 0;
    std::string whiteName;
    std::string blackName;
    int result = 0;      // chess::net::GameResult, range-checked on read
    std::int64_t playedAt = 0;
    bool rated = false;
};

// The list requested with ArchiveRequestMsg. Entries are ordered newest first.
struct ArchiveListMsg {
    std::vector<ArchiveEntryMsg> games;
};

// A single archived game with everything needed for replay/PGN export
// (the SAN list is the move source; reconstruction chains san::fromSan).
struct ArchiveGameMsg {
    std::int64_t id = 0;
    std::string whiteName;
    std::string blackName;
    int result = 0;         // chess::net::GameResult, range-checked on read
    int reason = 0;         // chess::net::GameOverReason, range-checked on read
    std::string timeControl;
    std::string startFen;
    std::string sanMoves;
    std::int64_t playedAt = 0;
    bool rated = false;
    // Rules variant of the archive row (20.x): exact tag, empty = standard.
    // Trailing appended field — legacy-shaped packets fail as intended.
    std::string variant = {};
};

// One row of the leaderboard (10.4): a registered account as stored in the
// players table. Rank is the entry's position in LeaderboardListMsg.players
// (highest rating first). Only accounts with finished rated games appear.
struct LeaderboardEntryMsg {
    std::string name;
    double rating = 1500.0;
    double deviation = 350.0;
    int wins = 0;
    int losses = 0;
    int draws = 0;
};

// The list requested with LeaderboardRequestMsg, highest rating first.
struct LeaderboardListMsg {
    std::vector<LeaderboardEntryMsg> players;
};

// Full resync after a token rejoin (11.2): the seat is re-bound and the
// client rebuilds the board by replaying `sans` (chaining san::fromSan from
// `fen`, always the standard start position today). The clock figures are
// both sides' remaining time sampled at the resync (0 = no clock).
struct ResumeStateMsg {
    Color color = Color::White;
    std::string opponent;
    double rating = 1500.0;
    double deviation = 350.0;
    bool rated = false;
    std::string timeControl;
    std::string fen;
    std::vector<std::string> sans;
    std::int32_t whiteRemainingMs = 0;
    std::int32_t blackRemainingMs = 0;
};

// The opponent's connection dropped mid-game; the match lives for this many
// seconds awaiting their token rejoin (11.2). The seat's clock keeps running
// meanwhile — a flag fall inside the grace window still loses on time.
struct OpponentReconnectingMsg {
    std::int32_t graceSeconds = 0;
};

// The rejoining seat is bound again: clear the reconnecting notice and play on.
struct OpponentResumedMsg {};

// ── Takeback (11.3) ─────────────────────────────────────────────────────────

// Forwarded to the seat that must agree; empty, the interesting payload is
// the answer below.
struct ServerTakebackRequestMsg {};

// A takeback went through: `sans` is the full remaining move list (the two
// retracted plies are gone). Both clients rebuild by replaying the list
// from the start position — the exact reconstruction used for token
// resumes — and the requester ends up on the move. Clocks are not refunded:
// the time the two plies spent stays spent, and the re-established turn
// simply continues running from where it was.
struct TakebackAcceptedMsg {
    std::vector<std::string> sans;
};

// Sent to the requester only: the asked seat declined, or the requester
// self-cancelled their own pending request.
struct ServerTakebackDeclineMsg {};

// ── Rematch (11.7) ─────────────────────────────────────────────────────────

// Forwarded to the seat that must agree — the other player of the game that
// just ended, still seated on its game-over screen. The fresh WelcomeMsg of
// the rematched game (same time control, swapped colors) is the acceptance
// signal; no separate "accepted" message exists.
struct ServerRematchRequestMsg {};

// Sent to the requester only: the asked seat declined outright (withdrawn
// = false), or the offer was cancelled — the requester themself left or
// dropped (withdrawn = true, the self-cancel path).
struct ServerRematchDeclineMsg {
    bool withdrawn = false;
};

// ── Arena (12.3) ────────────────────────────────────────────────────────────

// One row of an arena/Swiss standings table. Arena points run W=2 / D=1 / L=0;
// Swiss rows carry the same encoding (half-points, bye = 2) and the client
// halves them when mode is Swiss. Rows are ordered points-DESC, then name
// ASC (server-side sort, deterministic). `self` marks the recipient's own
// row; `playing` marks a row whose player is seated in a live game right
// now.
struct TournamentRowMsg {
    std::string name;
    int points = 0;
    int wins = 0;
    int losses = 0;
    int draws = 0;
    bool self = false;
    bool playing = false;
};

// Full standings snapshot: broadcast to every arena/Swiss member after
// joins, leaves and finished games, and answered single-copy to
// TournamentStandingsRequestMsg. phase: 0 = running, 1 = final.
// mode 0 = arena (W=2/D=1, fixed quota), 1 = Swiss (points are half-points:
// halve them for display; `round` is 0 during the join window, else 1..N).
// roundsTarget is the arena quota or the Swiss round count.
struct TournamentStateMsg {
    int phase = 0;
    int roundsTarget = 0;
    std::vector<TournamentRowMsg> rows;
    int mode = 0;
    int round = 0;
};

// ── Spectators (12.4) ───────────────────────────────────────────────────────

// The full live view handed to a fresh watcher: the same SAN-chain replay
// a resumed seat does (sans chained from startFen; empty = the standard
// start), both seat names/ratings for the HUD cards, and both clocks'
// remaining time sampled at the spectate (0 = unlimited).
struct SpectateStateMsg {
    std::string whiteName;
    std::string blackName;
    double whiteRating = 1500.0;
    double whiteDeviation = 350.0;
    double blackRating = 1500.0;
    double blackDeviation = 350.0;
    std::string timeControl;
    std::string startFen;
    std::vector<std::string> sans;
    std::int32_t whiteRemainingMs = 0;
    std::int32_t blackRemainingMs = 0;
    std::int32_t spectators = 0;
    // Rules variant of the watched game (20.x): exact tag, empty = standard.
    // Trailing appended field — legacy-shaped packets fail as intended.
    std::string variant;
    // Watcher display names (12.4), same length as `spectators`; anonymous
    // watchers arrive as "Guest". Trailing appended field.
    std::vector<std::string> spectatorNames;
};

// Live watcher roster (12.4) broadcast to both seats and every watcher off
// the stands whenever someone joins, leaves or switches games. `names`
// holds the display names in stand order; anonymous watchers are "Guest".
struct SpectateListMsg {
    std::vector<std::string> names;
};

// The live challenge just registered for ChallengeCreateMsg: the code to
// share plus the agreed terms. Both players learn their seats from the
// ordinary WelcomeMsg of the paired game.
struct ChallengeCreatedMsg {
    std::string code;
    std::string timeControl;
    std::string variant;
};

// One waiting player: the display name, their per-class rating for the row's
// time control (11.1b; guests read 1500), and the terms they queued on.
struct LobbyPlayerMsg {
    std::string name;
    double rating = 1500.0;
    std::string timeControl;
    std::string variant;
};

// One live game: both seat names (empty when the seat is away), the terms
// the match was built with, and the current watcher count.
struct LobbyGameMsg {
    std::string whiteName;
    std::string blackName;
    std::string timeControl;
    std::string variant;
    std::int32_t spectators = 0;
};

// A lobby snapshot, each list capped at net::MaxLobbyRows.
struct LobbyListMsg {
    std::vector<LobbyPlayerMsg> waiting;
    std::vector<LobbyGameMsg> games;
};

// One friend row (19.2): the flat players rating (per-class joins in 19.3),
// whether any live connection holds the account right now, and the viewer's
// perspective — 0 accepted, 1 incoming pending request, 2 outgoing pending
// request.
struct FriendEntryMsg {
    std::string name;
    bool online = false;
    double rating = 1500.0;
    int status = 0;
};

// The account's friend list, name-ordered; online players first when the
// server can tell (it just re-sorts the same rows).
struct FriendListMsg {
    std::vector<FriendEntryMsg> friends;
};

// A change the recipient should reflect: 0 = a new request arrived,
// 1 = the request was accepted, 2 = the friend came online, 3 = the friend
// went offline. The client re-requests its list on any notice.
struct FriendNoticeMsg {
    int kind = 0;
};

// One rating-class row on a profile (19.3). `history` is the class's most
// recent rating figures, oldest first (the sparkline; at most
// net::MaxProfileHistory points).
struct ProfileClassRowMsg {
    std::string ratingClass;
    double rating = 1500.0;
    double deviation = 350.0;
    int wins = 0;
    int losses = 0;
    int draws = 0;
    std::vector<double> history;
};

// A player's public profile (19.3). friendStatus is from the viewer's
// perspective: 0 none, 1 friends, 2 incoming request, 3 outgoing request.
// The flat figures mirror the players table (what the leaderboard shows);
// classes always carries the five class rows.
struct PlayerProfileMsg {
    std::string name;
    bool online = false;
    std::int64_t joinedAt = 0;
    double rating = 1500.0;
    double deviation = 350.0;
    int wins = 0;
    int losses = 0;
    int draws = 0;
    int friendStatus = 0;
    std::vector<ProfileClassRowMsg> classes;
    std::vector<ArchiveEntryMsg> recentGames;
    // Appended in 19.3: the name matched no account and the profile was
    // built from guest archive rows. Trailing field.
    bool isGuest = false;
};

// A direct invite arrived (19.4). `from` is the inviter's display name;
// `color` is the inviter's requested seat (2 = random at accept time).
struct ServerInviteMsg {
    std::string from;
    std::string timeControl;
    std::string variant;
    int color = 2;
};

// The named account declined (or withdrew) an invite from us.
struct InviteDeclinedMsg {
    std::string from;
};

// One lobby chat line relayed to every idle connection (sender included;
// the echo is the append point, so the client never logs its own send).
struct LobbyChatBroadcastMsg {
    std::string name;
    std::string text;
};

// One candidate move from the requested explorer position, aggregated over
// the whole archive.
struct ExplorerRowMsg {
    std::string san;
    int games = 0;
    int whiteWins = 0;
    int draws = 0;
    int blackWins = 0;
    double avgRating = 1500.0; // mover's current account rating; guests = 1500
};

// Explorer statistics ordered by game count (highest first). `fen` echoes the
// request so a late reply for a position the user already left can be
// ignored.
struct ExplorerReplyMsg {
    std::string fen;
    std::vector<ExplorerRowMsg> rows;
};

// ── Daily / correspondence (22.3) ──────────────────────────────────────────

// One daily game summary. `yourColor` is the requesting account's seat
// (0 white, 1 black); `blackName` empty = waiting for an opponent and
// `yourTurn` false until both seats exist.
struct DailyGameRowMsg {
    std::int64_t id = 0;
    std::string whiteName;
    std::string blackName;
    std::string variant;
    int daysPerMove = 1;
    int yourColor = 0;
    bool finished = false;
    int result = 0;
    int reason = 0;
    bool yourTurn = false;
    int drawOfferBy = 0; // 0 none, 1 white, 2 black
    std::int64_t nextDeadline = 0;
    std::int64_t lastMoveAt = 0;
};

struct DailyListMsg {
    std::vector<DailyGameRowMsg> games;
};

// One daily game with everything replay needs: the SAN chain, both seats,
// the start position and the pending draw offer.
struct DailyStateMsg {
    DailyGameRowMsg row;
    std::string startFen;
    std::string sanMoves;
    bool rated = false;
    std::int64_t createdAt = 0;
};

// A change in a daily game the recipient seats: kind 0 joined, 1 moved,
// 2 finished, 3 draw offered, 4 draw declined.
struct DailyNoticeMsg {
    std::int64_t id = 0;
    int kind = 0;
};

using ServerMessage = std::variant<
    WelcomeMsg,
    OpponentJoinedMsg,
    OpponentLeftMsg,
    ServerMoveMsg,
    ServerDrawOfferMsg,
    ServerDrawDeclineMsg,
    GameOverMsg,
    ServerChatMsg,
    PongMsg,
    ErrorMsg,
    ProfileMsg,
    ArchiveListMsg,
    ArchiveGameMsg,
    LeaderboardListMsg,
    ResumeStateMsg,
    OpponentReconnectingMsg,
    OpponentResumedMsg,
    ServerTakebackRequestMsg,
    TakebackAcceptedMsg,
    ServerTakebackDeclineMsg,
    ServerRematchRequestMsg,
    ServerRematchDeclineMsg,
    TournamentStateMsg,
    SpectateStateMsg,
    ChallengeCreatedMsg,
    LobbyListMsg,
    FriendListMsg,
    FriendNoticeMsg,
    PlayerProfileMsg,
    ServerInviteMsg,
    InviteDeclinedMsg,
    LobbyChatBroadcastMsg,
    ExplorerReplyMsg,
    DailyListMsg,
    DailyStateMsg,
    DailyNoticeMsg,
    SpectateListMsg
>;

} // namespace net
} // namespace chess
