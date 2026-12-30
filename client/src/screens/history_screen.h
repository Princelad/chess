#pragma once

#include "app.h"
#include "archive_pgn.h"
#include "widgets/button.h"
#include "widgets/checkbox.h"
#include "widgets/label.h"
#include "widgets/panel.h"

#include <chess/board.h>
#include <chess/move.h>
#include <chess/san.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chess::client {

// Match-archive browser (10.3): requests ArchiveListMsg on open, shows the
// rows ("Ada vs Bob · 1-0 · date"), and offers per-game detail with replay
// ("Watch") and PGN export ("Copy PGN"). Assumes an established connection;
// the server answers requests in any connection state.
class HistoryScreen : public Screen {
public:
    // Audit 9.4: `browseConnection` marks a screen opened over the connect
    // screen's browse-only link (the opener is destroyed by the switch, so
    // leaving must close the socket). A history screen pushed over the
    // game-over screen shares the match link and passes false.
    // 19.3: `initialGameId` opens that record straight after the list loads
    // (a profile's recent-game click).
    HistoryScreen(App& app, bool mineOnlyDefault,
                  bool browseConnection = false,
                  std::int64_t initialGameId = 0);
    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    enum class Phase { Busy, List, Detail };

    void request();
    void openDetail(std::int64_t id);
    void backToList();
    void copyPgn();
    void watchGame();
    void layoutWidgets();
    void leaveScreen();

    // Rebuilds the playable move chain from the record (AnalysisScreen input).
    struct Replay {
        Board initialBoard;
        std::vector<chess::Move> moves;
        std::vector<std::string> sans;
        std::string resultText;
    };
    static Replay buildReplay(const chess::net::ArchiveGameMsg& record);

    App& app_;
    Phase phase_ = Phase::Busy;
    bool mineOnly_ = false;
    bool mineToggleable_ = false;
    bool browseConnection_ = false;
    std::int64_t initialGameId_ = 0;
    std::vector<chess::net::ArchiveEntryMsg> entries_;
    std::optional<chess::net::ArchiveGameMsg> record_;
    std::size_t topRow_ = 0;      // first visible entry (window scroll)

    static constexpr int PageRows = 15;

    float panelX_ = 170.f;
    Panel bg_;
    Panel detailPanel_;
    Label title_;
    Label status_;
    Label detailTitle_;
    Label detailMeta_;
    Label detailSans_;
    Checkbox mineCheck_;
    Button backBtn_;
    Button watchBtn_;
    Button copyBtn_;
    std::vector<Button> rowButtons_;
};

} // namespace chess::client
