#include "analysis_screen.h"

#include "analysis_notes.h"
#include "connection_pump.h"
#include "explorer_format.h"
#include "game_review.h"
#include "move_quality.h"
#include "study.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "ui_helpers.h"
#include "widgets/layout.h"
#include "widgets/panel.h"

#include <chess/movegen.h>
#include <chess/pgn.h>
#include <chess/san.h>
#include <chess/uci_move.h>
#include <chess/variant.h>

#include <SFML/System/String.hpp>
#include <SFML/Window/Clipboard.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {
float evalToBarFraction(int cp)
{
    float score = static_cast<float>(cp) / 100.f;
    float clamped = std::clamp(score, -6.f, 6.f);
    return 0.5f + clamped / 12.f;
}

std::string formatScore(bool isMate, int mateIn, int scoreCp)
{
    if (isMate) {
        if (mateIn == 0) return tr("M0");
        if (mateIn > 0)
            return format("M+{0}", {std::to_string(mateIn)});
        return format("M{0}", {std::to_string(mateIn)});
    }
    float pawns = static_cast<float>(scoreCp) / 100.f;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", pawns);
    return buf;
}

std::string formatEval(const PlyEval& e)
{
    return formatScore(e.isMate, e.mateIn, e.score_cp);
}
}

AnalysisScreen::AnalysisScreen(App& app,
                               Board initialBoard,
                               std::vector<chess::Move> moves,
                               std::vector<std::string> sanMoves,
                               std::string result)
    : app_(app)
    , resultText_(std::move(result))
    , boardView_(static_cast<float>(App::WindowWidth),
                 static_cast<float>(App::WindowHeight),
                 Color::White,
                 app.boardTheme(),
                 app.showCoordinates(),
                 app.coordinateStyle())
    , panelLayout_(layout::composeBoardLayout(
          app.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
          layout::BoardLayoutOptions{false, true}))
{
    // Identity + notes hash BEFORE the board is moved into the navigator.
    const std::string startFen = initialBoard.toFen();
    const std::vector<std::string> sans = sanMoves;
    notesHash_ = notes::gameHash(startFen, sans);
    key_ = evalKeyFor(0, startFen, sans);

    navigator_.setGame(std::move(initialBoard), std::move(moves), std::move(sanMoves));
    evals_.resize(navigator_.totalPlies() + 1);
    evalDone_.assign(navigator_.totalPlies() + 1, false);

    resultLabel_.setText(resultText_);
    resultLabel_.setFontSize(14);
    resultLabel_.setColor(ui::pal::textMuted);

    analysisLabel_.setText(tr("Analysis"));
    analysisLabel_.setFontSize(18);
    analysisLabel_.setColor(ui::pal::textSecondary);

    plyLabel_.setText("");
    plyLabel_.setFontSize(14);
    plyLabel_.setColor(ui::pal::textFaded);

    hint_.setText(tr("Esc: back"));
    hint_.setFontSize(12);
    hint_.setColor(ui::pal::stroke);

    evalTextLabel_.setFontSize(14);
    evalTextLabel_.setColor(ui::pal::textSecondary);
    turnLabel_.setFontSize(14);
    turnLabel_.setColor(ui::pal::textFaded);

    // 16.4 PV-arrows toggle: full principal-variation arrows on, the single
    // best-move arrow off. Persisted via the 9.5 config file.
    pvToggle_.setLabel(tr("PV arrows"));
    pvToggle_.setChecked(app.config().getBool("analysis.pv_arrows", false));
    pvToggle_.setOnToggle([this](bool on) {
        app_.config().set("analysis.pv_arrows", on ? "true" : "false");
        app_.config().save();
    });

    // 21.1 explorer toggle: swaps the move list for archive statistics of
    // the shown position (server answers only when a live connection has an
    // archive, so an offline replay simply finds nothing).
    explorerToggle_.setLabel(tr("Explorer"));
    explorerToggle_.setChecked(app.config().getBool("analysis.explorer", false));
    explorerToggle_.setOnToggle([this](bool on) {
        app_.config().set("analysis.explorer", on ? "true" : "false");
        app_.config().save();
        if (on)
            linesToggle_.setChecked(false);
        else
            clearScratch();
    });

    // 25.1 Multi-PV: top engine lines replace the move grid (explorer parity).
    linesToggle_.setLabel(tr("Lines"));
    const bool explorerOn = app.config().getBool("analysis.explorer", false);
    linesToggle_.setChecked(
        app.config().getBool("analysis.lines", true) && !explorerOn);
    linesToggle_.setOnToggle([this](bool on) {
        app_.config().set("analysis.lines", on ? "true" : "false");
        app_.config().save();
        if (on) {
            explorerToggle_.setChecked(false);
            clearScratch();
        }
    });

    loadNotes();
    layoutPanel();

    // 21.3: PGN import / study controls. One field serves both roles — a
    // file path for Import, a study name for Save/Open; Enter imports.
    pathField_.setPlaceholder(tr("PGN path or study name"));
    pathField_.setMaxLength(200);
    pathField_.setInputMode(InputMode::Utf8);
    pathField_.setOnCommit([this] { importPgnFile(pathField_.text()); });

    importBtn_.setLabel(tr("Import"));
    ui::ButtonStyle compact = ui::buttonSubtle();
    compact.textSize = ui::type::Small;
    importBtn_.setStyle(compact);
    importBtn_.setOnClick([this] { importPgnFile(pathField_.text()); });
    saveStudyBtn_.setLabel(tr("Save"));
    saveStudyBtn_.setStyle(compact);
    saveStudyBtn_.setOnClick([this] { saveStudy(pathField_.text()); });
    openStudyBtn_.setLabel(tr("Open"));
    openStudyBtn_.setStyle(compact);
    openStudyBtn_.setOnClick([this] { openStudy(pathField_.text()); });

    // 25.2 whole-game review controls reuse the title/info rows' right side.
    reviewBtn_.setLabel(tr("Review"));
    reviewBtn_.setStyle(compact);
    reviewBtn_.setOnClick([this] { startReview(); });
    prevMistakeBtn_.setLabel(tr("Prev mistake"));
    prevMistakeBtn_.setStyle(compact);
    prevMistakeBtn_.setEnabled(false);
    prevMistakeBtn_.setOnClick([this] { jumpToMistake(false); });
    nextMistakeBtn_.setLabel(tr("Next mistake"));
    nextMistakeBtn_.setStyle(compact);
    nextMistakeBtn_.setEnabled(false);
    nextMistakeBtn_.setOnClick([this] { jumpToMistake(true); });

    // 25.3 free play + board editing controls.
    freeUndoBtn_.setLabel(tr("Undo"));
    freeUndoBtn_.setStyle(compact);
    freeUndoBtn_.setEnabled(false);
    freeUndoBtn_.setOnClick([this] {
        if (scratch_.active() && scratch_.undo()) {
            cancelPromotion();
            clearBoardInput();
        }
    });
    freeResetBtn_.setLabel(tr("Reset"));
    freeResetBtn_.setStyle(compact);
    freeResetBtn_.setEnabled(false);
    freeResetBtn_.setOnClick([this] {
        if (!scratch_.active()) return;
        scratch_.reset();
        cancelPromotion();
        clearBoardInput();
    });
    gameLineBtn_.setLabel(tr("Game line"));
    gameLineBtn_.setStyle(compact);
    gameLineBtn_.setEnabled(false);
    gameLineBtn_.setOnClick([this] { clearScratch(); });

    fenField_.setPlaceholder(tr("FEN"));
    fenField_.setMaxLength(120);
    fenField_.setInputMode(InputMode::Utf8);
    fenField_.setOnCommit([this] { loadFenFromField(); });
    loadFenBtn_.setLabel(tr("Load"));
    loadFenBtn_.setStyle(compact);
    loadFenBtn_.setOnClick([this] { loadFenFromField(); });
    pasteFenBtn_.setLabel(tr("Paste"));
    pasteFenBtn_.setStyle(compact);
    pasteFenBtn_.setOnClick([this] { pasteFen(); });

    const char* envPath = std::getenv("CHESS_ENGINE_PATH");
    std::string enginePath = envPath ? envPath : "stockfish";
    engine_ = std::make_unique<uci::UciEngine>(enginePath);
    auto info = engine_->init();
    if (!info.name.empty() || engine_->isRunning()) {
        engine_->setOption("Threads", "1");
        engine_->setOption("Hash", "64");
        engine_->setOption("MultiPV", std::to_string(analysis_lines::kMultiPv));
        engine_->newGame();
        engineReady_ = true;
        engine_->onInfo([this](const uci::SearchInfo& si) {
            std::lock_guard<std::mutex> lock(evalMutex_);
            // One atomic read: the ply must not change between the bounds
            // check and the use.
            const int ply = analysisPly_.load(std::memory_order_relaxed);
            if (ply < 0 || ply >= static_cast<int>(evals_.size()))
                return;
            if (si.multipv >= 1 && si.multipv <= analysis_lines::kMaxLines
                && !si.pv.empty()) {
                if (lines_.size() < static_cast<std::size_t>(analysis_lines::kMaxLines))
                    lines_.resize(static_cast<std::size_t>(analysis_lines::kMaxLines));
                lines_[static_cast<std::size_t>(si.multipv - 1)] = si;
            }
            // Only the best line feeds the single-eval arrays (graph, bar,
            // arrows, eval text) — secondary lines would make them flap.
            if (si.multipv != 1)
                return;
            evals_[ply].score_cp = si.score_cp;
            evals_[ply].isMate = si.score_is_mate;
            evals_[ply].mateIn = si.mate_in;
            if (!si.pv.empty()) {
                evals_[ply].bestMove = si.pv[0];
                evals_[ply].pv = si.pv; // full line for the toggle
                evalDone_[ply] = true;  // eval-graph data point
            }
        });
        startEngineAnalysis();
    }
}

AnalysisScreen::~AnalysisScreen()
{
    app_.evalHarness().stop();
    if (engine_) engine_->quit();
}

void AnalysisScreen::relayout()
{
    panelLayout_ = layout::composeBoardLayout(
        app_.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
        layout::BoardLayoutOptions{false, true});
    layoutPanel();
}

void AnalysisScreen::layoutPanel()
{
    resultLabel_.setPosition({panelLayout_.panelX, panelLayout_.analysisTitleY});
    analysisLabel_.setPosition({panelLayout_.panelX, panelLayout_.analysisInfoY});
    plyLabel_.setPosition({panelLayout_.panelX, panelLayout_.analysisPlyY});
    hint_.setPosition({panelLayout_.panelX, panelLayout_.hintY});

    navigator_.setLayout(panelLayout_.moveList, panelLayout_.navRowA);

    evalTextLabel_.setPosition({panelLayout_.panelX, panelLayout_.evalTextY});
    turnLabel_.setPosition({panelLayout_.panelX, panelLayout_.evalTurnY});

    // Three equal cells for PV arrows, Explorer and Lines.
    constexpr float Gap = 4.f;
    const float cellW = (panelLayout_.panelWidth - 2.f * Gap) / 3.f;
    const float y = panelLayout_.pvToggleY;
    pvToggle_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX, y), sf::Vector2f(cellW, 20.f)));
    explorerToggle_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + cellW + Gap, y),
        sf::Vector2f(cellW, 20.f)));
    linesToggle_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + 2.f * (cellW + Gap), y),
        sf::Vector2f(cellW, 20.f)));

    const float right = panelLayout_.panelX + panelLayout_.panelWidth;
    constexpr float ReviewW = 84.f;
    reviewBtn_.setRect(sf::FloatRect(
        sf::Vector2f(right - ReviewW, panelLayout_.analysisTitleY),
        sf::Vector2f(ReviewW, 20.f)));
    constexpr float MistakeW = 96.f;
    constexpr float MistakeGap = 4.f;
    nextMistakeBtn_.setRect(sf::FloatRect(
        sf::Vector2f(right - MistakeW, panelLayout_.analysisInfoY),
        sf::Vector2f(MistakeW, 20.f)));
    prevMistakeBtn_.setRect(sf::FloatRect(
        sf::Vector2f(right - 2.f * MistakeW - MistakeGap,
                     panelLayout_.analysisInfoY),
        sf::Vector2f(MistakeW, 20.f)));

    // 25.3 free-play row: three equal cells (Undo / Reset / Game line).
    const float fw = (panelLayout_.panelWidth - 2.f * Gap) / 3.f;
    const float fy = panelLayout_.freeButtonsY;
    freeUndoBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX, fy), sf::Vector2f(fw, 20.f)));
    freeResetBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + fw + Gap, fy),
        sf::Vector2f(fw, 20.f)));
    gameLineBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + 2.f * (fw + Gap), fy),
        sf::Vector2f(fw, 20.f)));

    // FEN row: field plus Load / Paste buttons.
    constexpr float FenBtnW = 52.f;
    const float fieldW = panelLayout_.panelWidth - 2.f * (FenBtnW + Gap);
    const float feny = panelLayout_.fenFieldY;
    fenField_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX, feny),
        sf::Vector2f(fieldW, 22.f)));
    loadFenBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + fieldW + Gap, feny + 1.f),
        sf::Vector2f(FenBtnW, 20.f)));
    pasteFenBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + fieldW + 2.f * (FenBtnW + Gap),
                     feny + 1.f),
        sf::Vector2f(FenBtnW, 20.f)));

    layoutIoRow();
}

void AnalysisScreen::layoutIoRow()
{
    pathField_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX, panelLayout_.ioFieldY),
        sf::Vector2f(panelLayout_.panelWidth, 22.f)));

    constexpr float Gap = 4.f;
    const float w = (panelLayout_.panelWidth - 2.f * Gap) / 3.f;
    const float y = panelLayout_.ioButtonsY;
    importBtn_.setRect(sf::FloatRect(sf::Vector2f(panelLayout_.panelX, y),
                                     sf::Vector2f(w, 20.f)));
    saveStudyBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + w + Gap, y), sf::Vector2f(w, 20.f)));
    openStudyBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + 2.f * (w + Gap), y),
        sf::Vector2f(w, 20.f)));
}

void AnalysisScreen::startEngineAnalysis()
{
    if (!engineReady_ || !engine_) return;

    engine_->stop();
    // The stop's bestmove (async) belongs to the killed search, not to the
    // position about to be analyzed — the update() poll must drop it
    // instead of stopping the fresh infinite search with it.
    dropNextBestMove_ = true;
    engine_->position(navigator_.board().toFen());
    analysisPly_ = navigator_.currentPly();
    lastAnalyzedPly_ = navigator_.currentPly();
    {
        std::lock_guard<std::mutex> lock(evalMutex_);
        lines_.clear();
    }
    engine_->go(0, 0, true);
}

void AnalysisScreen::loadNotes()
{
    notes_.assign(navigator_.totalPlies() + 1, BoardAnnotations{});
    for (int ply = 0; ply <= navigator_.totalPlies(); ++ply) {
        const std::string key =
            "analysis." + notesHash_ + "." + std::to_string(ply);
        const std::string value = app_.config().get(key);
        if (!value.empty()) notes::decodeAnnotations(value, notes_[ply]);
    }
}

void AnalysisScreen::saveCurrentNotes()
{
    const int ply = navigator_.currentPly();
    if (ply < 0 || ply >= static_cast<int>(notes_.size())) return;
    const std::string key =
        "analysis." + notesHash_ + "." + std::to_string(ply);
    const std::string value = notes::encodeAnnotations(notes_[ply]);
    if (value.empty())
        app_.config().remove(key);
    else
        app_.config().set(key, value);
    app_.config().save();
}

void AnalysisScreen::setStatus(std::string text)
{
    statusText_ = std::move(text);
    statusSec_ = 3.f;
}

void AnalysisScreen::loadGame(Board initialBoard, std::vector<chess::Move> moves,
                              std::vector<std::string> sanMoves,
                              std::string result)
{
    // Identity hashes BEFORE the navigator takes the moves.
    const std::string startFen = initialBoard.toFen();
    notesHash_ = notes::gameHash(startFen, sanMoves);
    key_ = evalKeyFor(0, startFen, sanMoves);
    clearScratch();
    fenField_.setText("");
    app_.evalHarness().stop();
    reviewStarted_ = false;
    lastReviewDone_ = -1;
    seededNodes_ = 0;
    lastReviewState_ = EvalState::Idle;
    reviewState_ = EvalState::Idle;
    reviewDone_ = 0;
    reviewTotal_ = 0;
    mistakes_.clear();
    prevMistakeBtn_.setEnabled(false);
    nextMistakeBtn_.setEnabled(false);
    reviewBtn_.setEnabled(true);

    navigator_.setGame(std::move(initialBoard), std::move(moves),
                       std::move(sanMoves));
    navigator_.goEnd();
    navigator_.setClassLayer(std::vector<signed char>{});
    classLayer_.clear();

    // Audit 13: the engine callback writes evals_/evalDone_ under evalMutex_
    // on the UCI reader thread; a bare reassign here would free the strings
    // it is writing into. Park the ply too so a late info line cannot stamp
    // the previous game's eval into the new one.
    {
        std::lock_guard<std::mutex> lock(evalMutex_);
        analysisPly_ = -1;
        evals_.assign(navigator_.totalPlies() + 1, PlyEval{});
        evalDone_.assign(navigator_.totalPlies() + 1, false);
        lines_.clear();
        lineHits_.clear();
    }
    loadNotes();

    resultText_ = std::move(result);
    resultLabel_.setText(resultText_);

    // startEngineAnalysis() stops the old search and re-points it.
    if (engineReady_) startEngineAnalysis();
}

void AnalysisScreen::importPgnFile(const std::string& path)
{
    if (path.empty()) {
        setStatus(tr("Type a PGN file path first"));
        return;
    }
    // Audit 13: stat before reading — the old 2 MB cap ran after the whole
    // file was slurped, so it bounded nothing (a huge file was an uncaught
    // bad_alloc). A failed stat falls through to the open-error message.
    std::error_code sizeEc;
    const auto size = std::filesystem::file_size(path, sizeEc);
    if (!sizeEc && size > 2u * 1024u * 1024u) {
        setStatus(tr("PGN file too large"));
        return;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        setStatus(tr("Can't open that file"));
        return;
    }
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (text.size() > 2u * 1024u * 1024u) {
        setStatus(tr("PGN file too large"));
        return;
    }

    auto game = chess::parsePgn(text);
    if (!game) {
        auto games = chess::parsePgnMulti(text);
        if (games.empty()) {
            setStatus(tr("That file is not a readable PGN"));
            return;
        }
        game = std::move(games.front());
    }
    if (game->moves.empty()) {
        setStatus(tr("That PGN has no moves"));
        return;
    }
    if (game->moves.size() > study::kMaxMoves) {
        setStatus(tr("That PGN is too long"));
        return;
    }

    Board startBoard = Board::fromStartPos();
    if (!game->startPosition.empty()) {
        auto parsedStart = Board::fromFen(game->startPosition);
        if (!parsedStart) {
            setStatus(tr("That PGN has a bad FEN"));
            return;
        }
        startBoard = *parsedStart;
    }

    // A PGN Variant header preserves non-standard rules on replay (the FEN
    // alone cannot say Chess960); unknown tags degrade to standard.
    for (const auto& [key, value] : game->headers) {
        if (key != "Variant") continue;
        startBoard.setVariant(variantFromTag(value).value_or(Variant::Standard));
        break;
    }

    Board board = startBoard;
    std::vector<std::string> sans;
    sans.reserve(game->moves.size());
    for (const chess::Move& move : game->moves) {
        sans.push_back(san::toSan(board, move));
        board.makeMove(move);
    }

    const std::string count = std::to_string(sans.size());
    loadGame(std::move(startBoard), std::move(game->moves), std::move(sans),
             game->result);
    setStatus(format("Imported {0} moves", {count}));
}

void AnalysisScreen::saveStudy(const std::string& name)
{
    const std::string path = study::pathFor(name);
    if (path.empty()) {
        setStatus(tr("Study name: 1-48 letters, digits, space, - or _"));
        return;
    }

    study::Study studyToSave;
    studyToSave.startFen = navigator_.initialBoard().toFen();
    studyToSave.result = resultText_.empty() ? "*" : resultText_;
    studyToSave.variant =
        std::string(variantTag(navigator_.initialBoard().variant()));
    studyToSave.sans = navigator_.sans();
    studyToSave.notes.resize(static_cast<std::size_t>(navigator_.totalPlies()) + 1);
    for (std::size_t ply = 0; ply < studyToSave.notes.size(); ++ply) {
        if (ply < notes_.size())
            studyToSave.notes[ply] = notes::encodeAnnotations(notes_[ply]);
    }

    std::error_code ec;
    std::filesystem::create_directories(
        std::filesystem::path(path).parent_path(), ec);
    std::ofstream out(path, std::ios::trunc | std::ios::binary);
    if (!out) {
        setStatus(tr("Couldn't write the study file"));
        return;
    }
    out << study::serialize(studyToSave);
    setStatus(format("Saved study '{0}'", {name}));
}

void AnalysisScreen::openStudy(const std::string& name)
{
    const std::string path = study::pathFor(name);
    if (path.empty()) {
        setStatus(tr("Study name: 1-48 letters, digits, space, - or _"));
        return;
    }
    // Audit 13: same pre-read size guard as importPgnFile.
    std::error_code sizeEc;
    const auto size = std::filesystem::file_size(path, sizeEc);
    if (!sizeEc && size > 2u * 1024u * 1024u) {
        setStatus(tr("Study file too large"));
        return;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        setStatus(format("No study named '{0}'", {name}));
        return;
    }
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (text.size() > 2u * 1024u * 1024u) {
        setStatus(tr("Study file too large"));
        return;
    }
    auto parsed = study::parse(text);
    if (!parsed) {
        setStatus(tr("That file is not a study"));
        return;
    }

    auto startBoard = Board::fromFen(parsed->startFen);
    if (!startBoard) {
        setStatus(tr("That study has a bad FEN"));
        return;
    }
    startBoard->setVariant(study::variantForTag(parsed->variant));
    std::vector<chess::Move> moves;
    moves.reserve(parsed->sans.size());
    Board board = *startBoard;
    for (const std::string& san : parsed->sans) {
        auto move = san::fromSan(board, san);
        if (!move) {
            setStatus(tr("That study has an illegal move"));
            return;
        }
        moves.push_back(*move);
        board.makeMove(*move);
    }

    std::vector<std::string> sans = parsed->sans;
    std::vector<std::string> studyNotes = parsed->notes;
    loadGame(*startBoard, std::move(moves), std::move(sans), parsed->result);

    // The study's non-empty notes override the config copy for this game, so
    // editing continues from here (16.4's per-game config keys).
    for (int ply = 0; ply < static_cast<int>(studyNotes.size()); ++ply) {
        if (studyNotes[ply].empty() || ply >= static_cast<int>(notes_.size()))
            continue;
        notes::decodeAnnotations(studyNotes[ply], notes_[ply]);
        app_.config().set(
            "analysis." + notesHash_ + "." + std::to_string(ply),
            studyNotes[ply]);
    }
    app_.config().save();
    setStatus(format("Opened study '{0}'", {name}));
}

void AnalysisScreen::startReview()
{
    if (navigator_.totalPlies() == 0) {
        setStatus(tr("No moves to review"));
        return;
    }
    EvalHarness& harness = app_.evalHarness();
    if (!harness.ensureEngine() || !harness.hasEngine()) {
        setStatus(tr("No chess engine found - review unavailable"));
        return;
    }
    auto nodes = evalNodes(navigator_.initialBoard().toFen(),
                           navigator_.sans());
    if (!nodes) {
        setStatus(tr("This game's moves cannot be analyzed"));
        return;
    }
    // One worker job at a time: start() on a busy harness is a no-op, so
    // park any other key's job first (its cached nodes resume later).
    harness.stop();
    harness.start(key_, std::move(*nodes), kEvalMovetimeMs);
    reviewStarted_ = true;
}

void AnalysisScreen::applyReviewSnapshot(const EvalReport& report)
{
    auto snapshot = review::build(
        report, navigator_.initialBoard(), navigator_.moves(),
        navigator_.sans(), quality::bookPlies(navigator_.sans()));
    if (!snapshot.classLayer.empty()) {
        classLayer_ = std::move(snapshot.classLayer);
        navigator_.setClassLayer(classLayer_);
    }
    mistakes_ = std::move(snapshot.mistakes);

    // Seed eval graph/arrow data from newly valid report nodes (per-node
    // evals ride the mover's seat exactly like the live engine's info).
    int valid = 0;
    while (valid < static_cast<int>(report.evals.size())
           && report.evals[static_cast<std::size_t>(valid)].valid)
        ++valid;
    std::lock_guard<std::mutex> lock(evalMutex_);
    const int limit = std::min<int>(valid, static_cast<int>(evals_.size()));
    for (int i = seededNodes_; i < limit; ++i) {
        const auto& ne = report.evals[static_cast<std::size_t>(i)].eval;
        evals_[static_cast<std::size_t>(i)].score_cp = ne.scoreCp;
        evals_[static_cast<std::size_t>(i)].isMate = ne.isMate;
        evals_[static_cast<std::size_t>(i)].mateIn = ne.mateIn;
        // SAN -> UCI for the arrow renderer (full PV is not cached).
        if (static_cast<std::size_t>(i) < report.nodes.size()) {
            if (auto board = Board::fromFen(
                    report.nodes[static_cast<std::size_t>(i)].fen)) {
                if (auto move = san::fromSan(*board, ne.bestSan))
                    evals_[static_cast<std::size_t>(i)].bestMove =
                        toUci(*move);
            }
        }
        evalDone_[static_cast<std::size_t>(i)] = true;
    }
    seededNodes_ = std::max(seededNodes_, limit);
}

void AnalysisScreen::pollReview()
{
    EvalHarness& harness = app_.evalHarness();
    const auto progress = harness.progress(key_);
    reviewState_ = progress.state;
    reviewDone_ = progress.done;
    reviewTotal_ = progress.total;
    reviewBtn_.setEnabled(progress.state != EvalState::Running);

    if (progress.state == EvalState::Running) {
        reviewStarted_ = true;
    } else if (progress.state == EvalState::Done
               && lastReviewState_ != EvalState::Done) {
        if (reviewStarted_) {
            setStatus(tr("Review complete"));
            reviewStarted_ = false;
        }
    } else if (progress.state == EvalState::Failed
               && lastReviewState_ != EvalState::Failed) {
        setStatus(tr("Review failed - press Review to retry"));
        reviewStarted_ = false;
    }

    // Partial reports classify the completed move pairs as they stream in;
    // a cached Done report seeds everything on the first poll.
    if (progress.done > lastReviewDone_) {
        if (auto report = harness.report(key_)) {
            applyReviewSnapshot(*report);
            lastReviewDone_ = progress.done;
        }
    }
    lastReviewState_ = progress.state;
    const bool hasMistakes = !mistakes_.empty();
    prevMistakeBtn_.setEnabled(hasMistakes);
    nextMistakeBtn_.setEnabled(hasMistakes);
}

void AnalysisScreen::jumpToMistake(bool forward)
{
    const int target = review::jumpMistake(
        mistakes_, navigator_.currentPly(), forward);
    if (target < 0) return;
    clearScratch();
    navigator_.goToPly(target);
}

void AnalysisScreen::syncHighlights()
{
    const Board& shown = shownBoard();
    hl_.lastMoveFrom.reset();
    hl_.lastMoveTo.reset();
    if (scratch_.active()) {
        if (!scratch_.moves().empty()) {
            const chess::Move& last = scratch_.moves().back();
            if (!last.isDrop() && last.from != SquareNone) {
                hl_.lastMoveFrom = {
                    static_cast<int>(chess::fileOf(last.from)),
                    static_cast<int>(chess::rankOf(last.from))};
                hl_.lastMoveTo = {
                    static_cast<int>(chess::fileOf(last.to)),
                    static_cast<int>(chess::rankOf(last.to))};
            }
        }
    } else {
        hl_.lastMoveFrom = navigator_.lastMoveFrom();
        hl_.lastMoveTo = navigator_.lastMoveTo();
    }
    Color stm = shown.sideToMove();
    hl_.checkSquare = chess::inCheck(shown, stm)
        ? findKingSquare(shown, stm)
        : std::optional<std::pair<int, int>>{};
}

const Board& AnalysisScreen::shownBoard() const
{
    return scratch_.active() ? scratch_.board() : navigator_.board();
}

void AnalysisScreen::refreshExplorer()
{
    if (!explorerToggle_.isChecked()) return;
    const std::string fen = shownBoard().toFen();
    if (fen == explorerReplyFen_ || fen == explorerRequestFen_) return;

    explorerRows_.clear();
    explorerWaiting_ = false;
    explorerNote_.clear();
    explorerReplyFen_.clear();
    if (app_.connection().state() != ConnectionState::Connected) {
        explorerNote_ = tr("Connect to a server to browse the archive");
        explorerReplyFen_ = fen; // don't re-note every frame
        return;
    }
    explorerRequestFen_ = fen;
    explorerWaiting_ = true;
    // Audit 13 (11.13 rule): a failed send used to leave the panel on
    // "Loading..." forever with no note and no retry.
    if (!app_.connection().send(net::ExplorerRequestMsg{fen, 12})) {
        explorerWaiting_ = false;
        explorerRequestFen_.clear();
        explorerReplyFen_ = fen; // don't re-note every frame
        explorerNote_ = tr("Connection lost - explorer not sent");
    }
}

bool AnalysisScreen::applyExplorerReply(const net::ExplorerReplyMsg& msg)
{
    // Consumed either way: a reply for a position the user already left is
    // stale and must not sit at the inbox front blocking later messages.
    if (explorerRequestFen_.empty() || msg.fen != explorerRequestFen_)
        return true;
    explorerRows_ = msg.rows;
    explorerReplyFen_ = msg.fen;
    explorerRequestFen_.clear();
    explorerWaiting_ = false;
    return true;
}

int AnalysisScreen::explorerRowAt(float y) const
{
    constexpr float HeaderH = 26.f;
    constexpr float RowH = 18.f;
    const float listTop = panelLayout_.moveList.position.y;
    const float listH = panelLayout_.moveList.size.y;
    const int visible = static_cast<int>((listH - HeaderH) / RowH);
    const int index = static_cast<int>((y - listTop - HeaderH) / RowH);
    if (y < listTop + HeaderH || index < 0 || index >= visible
        || index >= static_cast<int>(explorerRows_.size()))
        return -1;
    return index;
}

void AnalysisScreen::invalidateExplorerCache()
{
    explorerRows_.clear();
    explorerReplyFen_.clear();
    explorerRequestFen_.clear();
    explorerWaiting_ = false;
    explorerNote_.clear();
}

void AnalysisScreen::exploreMove(const std::string& san)
{
    const Board& base = shownBoard();
    const auto move = san::fromSan(base, san);
    if (!move) return;
    if (!scratch_.active()) {
        scratch_.start(base);
        scratchBasePly_ = navigator_.currentPly();
    }
    if (!scratch_.play(*move)) return;
    deselect();
    invalidateExplorerCache();
}

void AnalysisScreen::previewLine(const std::vector<std::string>& uci)
{
    if (uci.empty()) return;
    boardedit::Line preview;
    preview.start(navigator_.board());
    for (const std::string& token : uci) {
        auto move = chess::fromUci(preview.board(), token);
        if (!move) return;
        if (!preview.play(*move)) return;
    }
    scratch_ = std::move(preview);
    scratchBasePly_ = navigator_.currentPly();
    deselect();
    invalidateExplorerCache();
}

void AnalysisScreen::clearScratch()
{
    const bool wasActive = scratch_.active();
    scratch_.clear();
    scratchBasePly_ = navigator_.currentPly();
    promo_.reset();
    promoHover_ = -1;
    clearBoardInput();
    deselect();
    scratchNotes_.clear();
    scratchNotesKey_.clear();
    if (wasActive)
        invalidateExplorerCache();
}

void AnalysisScreen::loadFenFromField()
{
    auto parsed = boardedit::parseFen(fenField_.text(),
        navigator_.initialBoard().variant());
    if (!parsed) {
        setStatus(tr("That FEN is not valid"));
        return;
    }
    scratch_.start(*parsed);
    scratchBasePly_ = navigator_.currentPly();
    promo_.reset();
    promoHover_ = -1;
    clearBoardInput();
    deselect();
    invalidateExplorerCache();
    scratchNotes_.clear();
    scratchNotesKey_.clear();
    fenField_.setFocused(false);
}

void AnalysisScreen::pasteFen()
{
    fenField_.setText(sf::Clipboard::getString().toAnsiString());
    loadFenFromField();
}

void AnalysisScreen::selectPiece(int file, int rank)
{
    hl_.selectedSquare = {file, rank};
    hl_.legalMoveTargets.clear();
    const Square from = chess::squareOf(file, rank);
    const auto moves = chess::generateLegalMoves(shownBoard());
    for (const auto& m : moves) {
        if (m.from == from)
            hl_.legalMoveTargets.push_back({
                static_cast<int>(chess::fileOf(m.to)),
                static_cast<int>(chess::rankOf(m.to))});
    }
}

void AnalysisScreen::deselect()
{
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
}

bool AnalysisScreen::ownPieceAt(int file, int rank) const
{
    const Piece piece = shownBoard().pieceAt(chess::squareOf(file, rank));
    return !piece.isNone() && piece.color == shownBoard().sideToMove();
}

void AnalysisScreen::tryScratchMove(int targetFile, int targetRank)
{
    if (!hl_.selectedSquare) return;
    const Board& board = shownBoard();
    const Square from = chess::squareOf(hl_.selectedSquare->first,
                                        hl_.selectedSquare->second);
    const Square to = chess::squareOf(targetFile, targetRank);
    const auto moves = chess::generateLegalMoves(board);
    const chess::Move* found = nullptr;
    std::vector<chess::Move> promos;
    for (const auto& m : moves) {
        if (m.from == from && m.to == to) {
            found = &m;
            if (m.isPromotion()) promos.push_back(m);
        }
    }
    if (!found) {
        setStatus(tr("Illegal move"));
        deselect();
        return;
    }
    if (found->isPromotion()) {
        if (app_.autoQueen()) {
            if (auto qm = autoQueenMove(promos)) {
                applyScratchMove(*qm);
                return;
            }
        }
        buildPromotion(hl_.selectedSquare->first, hl_.selectedSquare->second,
                       targetFile, targetRank);
        return;
    }
    applyScratchMove(*found);
}

void AnalysisScreen::applyScratchMove(const chess::Move& m)
{
    if (!scratch_.active()) {
        scratch_.start(shownBoard());
        scratchBasePly_ = navigator_.currentPly();
    }
    if (!scratch_.play(m)) {
        deselect();
        return;
    }
    promo_.reset();
    promoHover_ = -1;
    clearBoardInput();
    deselect();
    invalidateExplorerCache();
}

void AnalysisScreen::buildPromotion(int fromFile, int fromRank, int toFile,
                                    int toRank)
{
    PromotionState ps;
    ps.fromFile = fromFile;
    ps.fromRank = fromRank;
    ps.toFile = toFile;
    ps.toRank = toRank;
    const Square from = chess::squareOf(fromFile, fromRank);
    const Square to = chess::squareOf(toFile, toRank);
    for (const auto& m : chess::generateLegalMoves(shownBoard())) {
        if (m.from == from && m.to == to && m.isPromotion())
            ps.candidates.push_back(m);
    }
    promo_ = std::move(ps);
    promoHover_ = -1;
}

void AnalysisScreen::applyPromotionMove(chess::PieceType type)
{
    if (!promo_) return;
    for (const auto& m : promo_->candidates) {
        if (m.promotion == type) {
            const chess::Move chosen = m;
            promo_.reset();
            promoHover_ = -1;
            applyScratchMove(chosen);
            return;
        }
    }
    cancelPromotion();
}

void AnalysisScreen::cancelPromotion()
{
    promo_.reset();
    promoHover_ = -1;
    deselect();
}

void AnalysisScreen::clearBoardInput()
{
    drag_.cancel();
    dragFrom_.reset();
}

PromoCell AnalysisScreen::promoCell(int index) const
{
    if (!promo_)
        return {{0.f, 0.f}, 0.f};
    return promoStackCell(boardView_.squareSize(), boardView_.boardOrigin(),
                          boardView_.isFlipped(), promo_->toFile,
                          promo_->toRank, index);
}

std::optional<chess::PieceType>
AnalysisScreen::promoTypeForKey(sf::Keyboard::Key key) const
{
    switch (key) {
        case sf::Keyboard::Key::Q:
        case sf::Keyboard::Key::Num1: return chess::PieceType::Queen;
        case sf::Keyboard::Key::R:
        case sf::Keyboard::Key::Num2: return chess::PieceType::Rook;
        case sf::Keyboard::Key::B:
        case sf::Keyboard::Key::Num3: return chess::PieceType::Bishop;
        case sf::Keyboard::Key::N:
        case sf::Keyboard::Key::Num4: return chess::PieceType::Knight;
        default: return std::nullopt;
    }
}

std::string AnalysisScreen::scratchNotesKey() const
{
    return "analysis."
        + notes::gameHash(scratch_.root().toFen(), scratch_.sans())
        + "." + std::to_string(scratch_.size());
}

void AnalysisScreen::syncScratchNotes()
{
    if (!scratch_.active()) {
        scratchNotesKey_.clear();
        scratchNotes_.clear();
        return;
    }
    const std::string key = scratchNotesKey();
    if (key == scratchNotesKey_) return;
    scratchNotesKey_ = key;
    scratchNotes_.clear();
    const std::string value = app_.config().get(key);
    if (!value.empty()) notes::decodeAnnotations(value, scratchNotes_);
}

void AnalysisScreen::saveScratchNotes()
{
    if (!scratch_.active()) return;
    const std::string key = scratchNotesKey();
    scratchNotesKey_ = key;
    const std::string value = notes::encodeAnnotations(scratchNotes_);
    if (value.empty())
        app_.config().remove(key);
    else
        app_.config().set(key, value);
    app_.config().save();
}

void AnalysisScreen::handleEvent(const sf::Event& event)
{
    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);

    // 21.3/25.3: both text fields take typed input first; only one may hold
    // the keyboard. Enter fires the commit, Escape steps out, other keys
    // are swallowed rather than stepping the navigator under a half-typed
    // path/FEN.
    if (pathField_.handleEvent(event, local)) {
        fenField_.setFocused(false);
        return;
    }
    if (fenField_.handleEvent(event, local)) {
        pathField_.setFocused(false);
        return;
    }
    if (pathField_.isFocused() || fenField_.isFocused()) {
        if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
            if (kp->code == sf::Keyboard::Key::Escape) {
                pathField_.setFocused(false);
                fenField_.setFocused(false);
            }
            return;
        }
    }

    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (promo_) {
                cancelPromotion();
                return;
            }
            clearBoardInput();
            // Esc backs out of free play to the game line before leaving.
            if (scratch_.active()) {
                clearScratch();
                return;
            }
            if (hl_.selectedSquare) {
                deselect();
                return;
            }
            app_.goBack();
            return;
        }
        if (promo_) {
            if (kp->code == sf::Keyboard::Key::Space) {
                cancelPromotion();
                return;
            }
            if (auto t = promoTypeForKey(kp->code)) {
                applyPromotionMove(*t);
                return;
            }
            return;
        }
        if (navigator_.handleEvent(event, {0.f, 0.f})) return;
        return;
    }

    // Promotion picker owns mouse input while open.
    if (promo_) {
        if (const auto* mm = event.getIf<sf::Event::MouseMoved>()) {
            cursor_ = local;
            promoHover_ = -1;
            for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                auto cell = promoCell(i);
                if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                    promoHover_ = i;
                    break;
                }
            }
            return;
        }
        if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
            if (mb->button == sf::Mouse::Button::Left) {
                for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                    auto cell = promoCell(i);
                    if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                        applyPromotionMove(promo_->candidates[i].promotion);
                        return;
                    }
                }
                cancelPromotion();
            } else if (mb->button == sf::Mouse::Button::Right) {
                cancelPromotion();
            }
            return;
        }
        if (event.getIf<sf::Event::MouseButtonReleased>()) return;
    }

    if (event.getIf<sf::Event::MouseMoved>()) {
        cursor_ = local;
        if (drag_.isActive()) drag_.move(local.x, local.y);
    }

    // 16.4/21.1: the PV and explorer checkboxes share the toggle row.
    if (pvToggle_.handleEvent(event, local)) return;
    if (explorerToggle_.handleEvent(event, local)) return;
    if (linesToggle_.handleEvent(event, local)) return;

    // 25.2 review + mistake jump controls.
    if (reviewBtn_.handleEvent(event, local)) return;
    if (prevMistakeBtn_.handleEvent(event, local)) return;
    if (nextMistakeBtn_.handleEvent(event, local)) return;

    // 25.3 free-play controls + FEN row.
    if (freeUndoBtn_.handleEvent(event, local)) return;
    if (freeResetBtn_.handleEvent(event, local)) return;
    if (gameLineBtn_.handleEvent(event, local)) return;
    if (loadFenBtn_.handleEvent(event, local)) return;
    if (pasteFenBtn_.handleEvent(event, local)) return;

    // 21.3 import/study buttons.
    if (importBtn_.handleEvent(event, local)) return;
    if (saveStudyBtn_.handleEvent(event, local)) return;
    if (openStudyBtn_.handleEvent(event, local)) return;

    // Explorer open: its rows replace the move grid, so clicks in the list
    // rect walk the archive instead of the navigator. The nav row below the
    // rect still drives the navigator (which drops the scratch line).
    if (explorerToggle_.isChecked()
        && panelLayout_.moveList.contains(local)) {
        if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
            if (mb->button == sf::Mouse::Button::Left) {
                const int index = explorerRowAt(local.y);
                if (index >= 0)
                    exploreMove(explorerRows_[index].san);
            }
            return;
        }
        if (event.getIf<sf::Event::MouseButtonReleased>()
            || event.getIf<sf::Event::MouseMoved>()
            || event.getIf<sf::Event::MouseWheelScrolled>())
            return;
    }

    if (linesToggle_.isChecked()
        && panelLayout_.moveList.contains(local)) {
        if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
            if (mb->button == sf::Mouse::Button::Left) {
                for (const auto& hit : lineHits_) {
                    if (hit.rect.contains(local)) {
                        previewLine(hit.prefix);
                        break;
                    }
                }
            }
            return;
        }
        if (event.getIf<sf::Event::MouseButtonReleased>()
            || event.getIf<sf::Event::MouseMoved>()
            || event.getIf<sf::Event::MouseWheelScrolled>())
            return;
    }

    if (const auto* we = event.getIf<sf::Event::MouseWheelScrolled>()) {
        if (app_.toLocal(we->position).x >= panelLayout_.panelX) {
            navigator_.handleScroll(we->delta);
            return;
        }
    }

    // 25.3: left-mouse scratch board input (click / drag). Starting a move
    // activates the scratch line; the navigator stays on its game ply.
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left) {
            if (auto square = boardView_.pixelToSquare(local)) {
                cursor_ = local;
                drag_.press(local.x, local.y);
                dragFrom_ = *square;
                if (ownPieceAt(square->first, square->second)) {
                    const bool sameSelected = hl_.selectedSquare
                        && *hl_.selectedSquare == *square;
                    const auto from = chess::squareOf(square->first,
                                                      square->second);
                    if (sameSelected
                        && !selfCastleMove(shownBoard(), from))
                        deselect();
                    else
                        selectPiece(square->first, square->second);
                }
                return;
            }
            drag_.cancel();
            dragFrom_.reset();
        } else if (mb->button == sf::Mouse::Button::Right) {
            if (boardView_.pixelToSquare(local)) {
                drag_.cancel();
                dragFrom_.reset();
                deselect();
                rightDrag_.press(local.x, local.y);
                return;
            }
        }
    }
    if (event.getIf<sf::Event::MouseMoved>()) {
        if (rightDrag_.isActive()) {
            rightDrag_.move(local.x, local.y);
            return;
        }
    }
    if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>()) {
        if (rb->button == sf::Mouse::Button::Left && dragFrom_) {
            const bool wasDragging = drag_.release();
            auto square = boardView_.pixelToSquare(local);
            cursor_ = local;
            if (wasDragging) {
                if (square && *square != *dragFrom_
                    && ownPieceAt(dragFrom_->first, dragFrom_->second)) {
                    selectPiece(dragFrom_->first, dragFrom_->second);
                    tryScratchMove(square->first, square->second);
                }
            } else if (hl_.selectedSquare) {
                if (square && *square == *hl_.selectedSquare) {
                    const auto from = chess::squareOf(square->first,
                                                      square->second);
                    if (selfCastleMove(shownBoard(), from))
                        tryScratchMove(square->first, square->second);
                } else if (square && ownPieceAt(square->first, square->second)) {
                    selectPiece(square->first, square->second);
                } else if (square) {
                    tryScratchMove(square->first, square->second);
                } else {
                    deselect();
                }
            }
            dragFrom_.reset();
            return;
        }
        if (rb->button == sf::Mouse::Button::Right && rightDrag_.isActive()) {
            const bool dragged = rightDrag_.release();
            const auto from = boardView_.pixelToSquare(
                {rightDrag_.pressX(), rightDrag_.pressY()});
            const auto to = boardView_.pixelToSquare(local);
            if (to) {
                if (scratch_.active()) {
                    syncScratchNotes();
                    if (dragged && from && *from != *to)
                        scratchNotes_.addArrow(from->first, from->second,
                                               to->first, to->second);
                    else if (!dragged)
                        scratchNotes_.toggleCircle(to->first, to->second);
                    saveScratchNotes();
                } else {
                    const int ply = navigator_.currentPly();
                    if (ply >= 0 && ply < static_cast<int>(notes_.size())) {
                        if (dragged && from && *from != *to)
                            notes_[ply].addArrow(from->first, from->second,
                                                 to->first, to->second);
                        else if (!dragged)
                            notes_[ply].toggleCircle(to->first, to->second);
                        saveCurrentNotes();
                    }
                }
            }
            return;
        }
    }

    if (navigator_.handleEvent(event, local)) {
        clearBoardInput();
        deselect();
        return;
    }
}

void AnalysisScreen::update(float dtSec)
{
    // Audit 9.2: pump before anything else — a pairing (the arena pass
    // re-pairs idle GameOver seats ~1 s after a game ends) hands the
    // screen over here, and the rematch conversation stays queued for
    // GameOverScreen. The explorer reply is the only message this screen
    // owns (a failure lands as ErrorMsg while a request is in flight).
    // Everything below is dead code on a handover frame.
    if (pumpPairing(app_, [this](const net::ServerMessage& msg) {
            if (auto* reply = std::get_if<net::ExplorerReplyMsg>(&msg))
                return applyExplorerReply(*reply);
            auto* error = std::get_if<net::ErrorMsg>(&msg);
            if (error != nullptr && explorerWaiting_) {
                explorerWaiting_ = false;
                explorerNote_ = error->message;
                explorerReplyFen_ = explorerRequestFen_;
                explorerRequestFen_.clear();
                return true;
            }
            return false;
        }))
        return;

    // 21.3: the import/study status is a timed hint-line message.
    if (statusSec_ > 0.f)
        statusSec_ = std::max(0.f, statusSec_ - dtSec);
    pathField_.update(dtSec);
    fenField_.update(dtSec);

    freeUndoBtn_.setEnabled(scratch_.active() && !scratch_.atRoot());
    freeResetBtn_.setEnabled(scratch_.active() && !scratch_.atRoot());
    gameLineBtn_.setEnabled(scratch_.active());

    // A navigator step (nav button / key / grid) ends the scratch line.
    if (scratch_.active() && navigator_.currentPly() != scratchBasePly_)
        clearScratch();
    syncScratchNotes();
    refreshExplorer();
    pollReview();

    if (!engineReady_ || !engine_) return;

    if (!engine_->isRunning()) {
        engineReady_ = false;
        return;
    }

    if (analysisPly_ == navigator_.currentPly()) {
        auto move = engine_->tryGetBestMove(navigator_.board());
        if (move) {
            if (dropNextBestMove_) {
                // Stop artifact from the killed search — see
                // startEngineAnalysis; the fresh infinite search keeps
                // running.
                dropNextBestMove_ = false;
            } else {
                engine_->stop();
                analysisPly_ = -1;
            }
        }
    } else if (analysisPly_ >= 0
               && analysisPly_ != navigator_.currentPly()) {
        // Round-4 audit: navigating away from an in-flight search used to
        // wedge analysis forever — analysisPly_ parks at the old ply, the
        // -1 re-arm below requires a COMPLETED search, but an infinite
        // search never completes, so the old position was analyzed (and
        // burned CPU) for the rest of the session. A ply change while a
        // search is live restarts the analysis on the shown position.
        startEngineAnalysis();
    } else if (analysisPly_ == -1
               && lastAnalyzedPly_ != navigator_.currentPly()) {
        // Audit: after a search completes, analysisPly_ parks at -1 and
        // nothing ever re-armed it — navigating to a fresh ply showed the
        // stale arrow/eval of whichever ply was analyzed last, forever.
        startEngineAnalysis();
    }
}

void AnalysisScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();
    const Board& shown = shownBoard();

    boardView_.drawSquares(window);
    syncHighlights();
    boardView_.drawHighlights(window, hl_, shown);
    boardView_.drawLabels(window, font);
    boardView_.drawPieces(window, font, shown, app_);

    if (drag_.isDragging() && dragFrom_) {
        Piece dragged = shown.pieceAt(
            chess::squareOf(dragFrom_->first, dragFrom_->second));
        if (!dragged.isNone())
            boardView_.drawDraggedPiece(window, font, dragged, cursor_, app_);
    }

    syncScratchNotes();
    if (scratch_.active()) {
        if (!scratchNotes_.empty())
            boardView_.drawAnnotations(window, scratchNotes_.arrows(),
                                       scratchNotes_.circles());
    } else {
        const int ply = navigator_.currentPly();
        if (ply >= 0 && ply < static_cast<int>(notes_.size())
            && !notes_[ply].empty())
            boardView_.drawAnnotations(window, notes_[ply].arrows(),
                                       notes_[ply].circles());
    }

    // The engine evaluates the navigator position; while a scratch line is
    // on the board its bar/arrows would describe another position.
    if (!scratch_.active()) {
        drawEvalBar(window);
        drawBestMoveArrows(window);
    }

    if (promo_) {
        const Color promoColor = shown.sideToMove();
        for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
            auto c = promoCell(i);
            sf::RectangleShape cell({c.size, c.size});
            cell.setPosition(c.pos);
            cell.setFillColor(ui::overlay::cellFill);
            cell.setOutlineColor(ui::overlay::cellStroke);
            cell.setOutlineThickness(ui::overlay::promoStrokeW);
            window.draw(cell);

            if (i == promoHover_) {
                sf::RectangleShape hover({c.size, c.size});
                hover.setPosition(c.pos);
                hover.setFillColor(ui::overlay::cellHover);
                window.draw(hover);
            }

            chess::PieceType pt = promo_->candidates[i].promotion;
            float pieceSize = c.size * 0.8f;
            float offset = (c.size - pieceSize) / 2.f;
            if (app_.piecesLoaded()) {
                const auto& tex = app_.pieceTexture(promoColor, pt);
                sf::Sprite sprite(tex);
                float scale = pieceSize / static_cast<float>(tex.getSize().x);
                sprite.setScale({scale, scale});
                sprite.setPosition({c.pos.x + offset, c.pos.y + offset});
                window.draw(sprite);
            } else {
                const char letters[] = { 'P', 'N', 'B', 'R', 'Q', 'K' };
                unsigned int letterSize = static_cast<unsigned int>(c.size * 0.5f);
                if (letterSize < 12) letterSize = 12;
                ui::ScaledText letter(font,
                    std::string(1, letters[static_cast<int>(pt)]), letterSize);
                letter.setFillColor(ui::overlay::cellGlyph);
                auto lb = letter.getLocalBounds();
                letter.setPosition({
                    c.pos.x + (c.size - lb.size.x) / 2.f - lb.position.x,
                    c.pos.y + (c.size - lb.size.y) / 2.f - lb.position.y
                });
                letter.draw(window);
            }
        }
    }

    // 24.2: shared card surface behind the analysis stack.
    Panel panelCard(panelLayout_.panelCard);
    panelCard.draw(window);
    navigator_.draw(window, font);
    drawExplorer(window);
    drawLines(window);
    if (!scratch_.active())
        drawEvalText(window);
    drawEvalGraph(window);
    pvToggle_.draw(window, font);
    explorerToggle_.draw(window, font);
    linesToggle_.draw(window, font);
    reviewBtn_.draw(window, font);
    prevMistakeBtn_.draw(window, font);
    nextMistakeBtn_.draw(window, font);
    freeUndoBtn_.draw(window, font);
    freeResetBtn_.draw(window, font);
    gameLineBtn_.draw(window, font);
    fenField_.draw(window, font);
    loadFenBtn_.draw(window, font);
    pasteFenBtn_.draw(window, font);
    pathField_.draw(window, font);
    importBtn_.draw(window, font);
    saveStudyBtn_.draw(window, font);
    openStudyBtn_.draw(window, font);

    resultLabel_.draw(window, font);
    analysisLabel_.draw(window, font);

    plyLabel_.setText(scratch_.active()
        ? format("Free play - ply {0} - Esc: return",
                 {std::to_string(scratch_.size())})
        : format("Position {0} / {1}",
                 {std::to_string(navigator_.currentPly()),
                  std::to_string(navigator_.totalPlies())}));
    plyLabel_.draw(window, font);

    if (statusSec_ > 0.f) {
        hint_.setText(safeTruncate(statusText_, 48));
        hint_.setColor(ui::pal::textMuted);
    } else if (reviewState_ == EvalState::Running) {
        const std::string progress = format("Analyzing {0} / {1}",
            {std::to_string(reviewDone_), std::to_string(reviewTotal_)});
        hint_.setText(safeTruncate(progress, 48));
        hint_.setColor(ui::pal::textMuted);
    } else if (scratch_.active()) {
        hint_.setText(tr("Esc: game line"));
        hint_.setColor(ui::pal::stroke);
    } else {
        hint_.setText(tr("Esc: back"));
        hint_.setColor(ui::pal::stroke);
    }
    hint_.draw(window, font);
}

void AnalysisScreen::drawEvalBar(sf::RenderWindow& window) const
{
    sf::Vector2f origin = boardView_.boardOrigin();
    float boardH = boardView_.squareSize() * 8.f;

    Panel bg(sf::FloatRect(
        sf::Vector2f(origin.x - EvalBarWidth - 4.f, origin.y),
        sf::Vector2f(EvalBarWidth, boardH)),
        ui::pal::evalTrack); // eval bar track (analysis-only)
    bg.draw(window);

    int ply = navigator_.currentPly();
    if (ply < 0 || ply >= static_cast<int>(evals_.size()))
        return;

    int scoreCp;
    {
        std::lock_guard<std::mutex> lock(evalMutex_);
        scoreCp = evals_[ply].score_cp;
    }

    float frac = evalToBarFraction(scoreCp);
    float whiteH = frac * boardH;

    sf::RectangleShape whiteBar({EvalBarWidth, whiteH});
    whiteBar.setPosition({origin.x - EvalBarWidth - 4.f, origin.y + boardH - whiteH});
    whiteBar.setFillColor(ui::pal::textPrimary); // eval bar white side
    window.draw(whiteBar);

    sf::RectangleShape blackBar({EvalBarWidth, boardH - whiteH});
    blackBar.setPosition({origin.x - EvalBarWidth - 4.f, origin.y});
    blackBar.setFillColor(ui::pal::evalBlack); // eval bar black side
    window.draw(blackBar);
}

void AnalysisScreen::drawBestMoveArrows(sf::RenderWindow& window) const
{
    int ply = navigator_.currentPly();
    if (ply < 0 || ply >= static_cast<int>(evals_.size()))
        return;
    const Board& shown = navigator_.board();

    // Arrow chain to draw: the full PV when the toggle is on, the single
    // best move otherwise. Tokens replay from the SHOWN board via fromUci
    // (full legality), so junk or stale lines degrade to nothing.
    std::vector<std::pair<int, int>> squares;
    {
        std::lock_guard<std::mutex> lock(evalMutex_);
        const PlyEval& pe = evals_[ply];
        if (pvToggle_.isChecked() && !pe.pv.empty()) {
            Board scratch = shown;
            for (const std::string& uci : pe.pv) {
                auto m = chess::fromUci(scratch, uci);
                if (!m) break;
                auto sq = [](Square s) {
                    return std::make_pair(static_cast<int>(fileOf(s)),
                                          static_cast<int>(rankOf(s)));
                };
                squares.push_back(sq(m->from));
                squares.push_back(sq(m->to));
                scratch.makeMove(*m);
            }
        } else if (pe.bestMove.size() >= 4) {
            squares.emplace_back(pe.bestMove[0] - 'a', pe.bestMove[1] - '1');
            squares.emplace_back(pe.bestMove[2] - 'a', pe.bestMove[3] - '1');
        }
    }
    if (squares.size() < 2) return;

    sf::Vector2f origin = boardView_.boardOrigin();
    float sq = boardView_.squareSize();
    bool flipped = boardView_.isFlipped();

    auto fileRankToPixel = [&](int file, int rank) -> sf::Vector2f {
        int col = flipped ? (7 - file) : file;
        int row = flipped ? rank : (7 - rank);
        return { origin.x + static_cast<float>(col) * sq + sq / 2.f,
                 origin.y + static_cast<float>(row) * sq + sq / 2.f };
    };

    auto drawArrow = [&](sf::Vector2f from, sf::Vector2f to) {
        sf::Vector2f dir = to - from;
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len < 1.f) return;

        sf::Vector2f unit = dir / len;

        float shaftLen = len - sq * 0.4f;
        sf::Vector2f shaftEnd = from + unit * shaftLen;

        float shaftW = sq * 0.12f;
        sf::Vector2f perp(-unit.y, unit.x);

        sf::ConvexShape shaft(4);
        shaft.setPoint(0, from + perp * shaftW);
        shaft.setPoint(1, shaftEnd + perp * shaftW);
        shaft.setPoint(2, shaftEnd - perp * shaftW);
        shaft.setPoint(3, from - perp * shaftW);
        shaft.setFillColor(sf::Color(ui::pal::bestMoveGreen.r,
                                     ui::pal::bestMoveGreen.g,
                                     ui::pal::bestMoveGreen.b, 140));
        window.draw(shaft);

        sf::Vector2f headBase = shaftEnd;

        sf::ConvexShape head(3);
        head.setPoint(0, to);
        head.setPoint(1, headBase + perp * (sq * 0.22f));
        head.setPoint(2, headBase - perp * (sq * 0.22f));
        head.setFillColor(sf::Color(ui::pal::bestMoveGreen.r,
                                    ui::pal::bestMoveGreen.g,
                                    ui::pal::bestMoveGreen.b, 140));
        window.draw(head);
    };

    for (std::size_t i = 0; i + 1 < squares.size(); i += 2) {
        const auto& fromSq = squares[i];
        const auto& toSq = squares[i + 1];
        if (fromSq.first < 0 || fromSq.first > 7 || fromSq.second < 0
            || fromSq.second > 7 || toSq.first < 0 || toSq.first > 7
            || toSq.second < 0 || toSq.second > 7)
            break;
        if (fromSq == toSq) continue; // castle-style from==to tokens
        drawArrow(fileRankToPixel(fromSq.first, fromSq.second),
                  fileRankToPixel(toSq.first, toSq.second));
    }
}

void AnalysisScreen::drawEvalText(sf::RenderWindow& window)
{
    auto& font = app_.font();
    int ply = navigator_.currentPly();

    if (ply >= 0 && ply < static_cast<int>(evals_.size())) {
        std::string evalStr;
        {
            std::lock_guard<std::mutex> lock(evalMutex_);
            evalStr = formatEval(evals_[ply]);
        }
        evalTextLabel_.setText(format("Eval: {0}", {evalStr}));
    }
    evalTextLabel_.draw(window, font);

    Color sideToMove = navigator_.board().sideToMove();
    turnLabel_.setText(sideToMove == Color::White
        ? tr("White to move") : tr("Black to move"));
    turnLabel_.draw(window, font);
}

// 21.1: archive statistics over the navigator's move grid. The panel is the
// move-list rect; nav buttons stay usable below it.
void AnalysisScreen::drawExplorer(sf::RenderWindow& window)
{
    if (!explorerToggle_.isChecked()) return;

    const sf::FloatRect list = panelLayout_.moveList;
    Panel bg(list, ui::pal::bgPanel, ui::overlay::panelStroke, 1.f);
    bg.draw(window);

    auto& font = app_.font();
    ui::ScaledText header(font, tr("Opening explorer"), 14);
    header.setFillColor(ui::pal::textSecondary);
    header.setPosition({list.position.x + 6.f, list.position.y + 2.f});
    header.draw(window);

    constexpr float HeaderH = 26.f;
    constexpr float RowH = 18.f;
    std::string note;
    if (explorerWaiting_)
        note = tr("Loading...");
    else if (explorerRows_.empty())
        note = explorerNote_.empty()
            ? tr("No archived games for this position") : explorerNote_;
    if (!note.empty()) {
        ui::ScaledText noteText(font, safeTruncate(note, 62), 13);
        noteText.setFillColor(ui::pal::textMuted);
        noteText.setPosition({list.position.x + 6.f, list.position.y + HeaderH});
        noteText.draw(window);
        return;
    }

    const int visible = static_cast<int>((list.size.y - HeaderH) / RowH);
    for (int i = 0; i < visible
         && i < static_cast<int>(explorerRows_.size()); ++i) {
        ui::ScaledText rowText(font,
            safeTruncate(explorerfmt::rowLabel(explorerRows_[i]), 62), 13);
        rowText.setFillColor(ui::pal::textPrimary);
        rowText.setPosition({list.position.x + 6.f,
                             list.position.y + HeaderH + RowH * float(i)});
        rowText.draw(window);
    }
}

// 25.1 Multi-PV: top engine lines over the move-list rect (same panel slot as
// the explorer). Each SAN token is clickable and previews that line prefix on
// the shared scratch board.
void AnalysisScreen::drawLines(sf::RenderWindow& window)
{
    lineHits_.clear();
    if (!linesToggle_.isChecked()) return;

    const sf::FloatRect list = panelLayout_.moveList;
    Panel bg(list, ui::pal::bgPanel, ui::overlay::panelStroke, 1.f);
    bg.draw(window);

    auto& font = app_.font();
    ui::ScaledText header(font, tr("Engine lines"), 14);
    header.setFillColor(ui::pal::textSecondary);
    header.setPosition({list.position.x + 6.f, list.position.y + 2.f});
    header.draw(window);

    std::vector<uci::SearchInfo> lines;
    {
        std::lock_guard<std::mutex> lock(evalMutex_);
        lines = lines_;
    }

    constexpr float HeaderH = 26.f;
    constexpr float MetaH = 18.f;
    constexpr float RowH = 38.f;
    const float left = list.position.x + 6.f;
    const float right = list.position.x + list.size.x - 6.f;
    const float bottom = list.position.y + list.size.y - 4.f;
    bool any = false;
    int slot = 0;
    for (const auto& si : lines) {
        if (si.pv.empty()) continue;
        const float y = list.position.y + HeaderH + RowH * static_cast<float>(slot);
        if (y + MetaH + 14.f > bottom) break;
        any = true;

        const std::string meta = format(
            "{0}. {1} d{2} ({3} nodes)",
            {std::to_string(slot + 1),
             formatScore(si.score_is_mate, si.mate_in, si.score_cp),
             std::to_string(si.depth), std::to_string(si.nodes)});
        ui::ScaledText metaText(font, safeTruncate(meta, 44), 13);
        metaText.setFillColor(ui::pal::textPrimary);
        metaText.setPosition({left, y});
        metaText.draw(window);

        const auto tokens = analysis_lines::sanLine(navigator_.board(), si.pv);
        float tx = left;
        const float ty = y + MetaH;
        std::vector<std::string> prefix;
        for (const auto& token : tokens) {
            ui::ScaledText tok(font, token.san, 13);
            const auto lb = tok.getLocalBounds();
            const float w = lb.size.x;
            if (tx + w > right) break;
            tok.setFillColor(ui::pal::textBody);
            tok.setPosition({tx - lb.position.x, ty - lb.position.y});
            tok.draw(window);
            prefix.push_back(token.uci);
            lineHits_.push_back({sf::FloatRect({tx - 1.f, ty - 1.f},
                                               {w + 4.f, 16.f}),
                                 prefix});
            tx += w + 6.f;
        }
        ++slot;
    }
    if (!any) {
        ui::ScaledText noteText(font, tr("No engine lines yet"), 13);
        noteText.setFillColor(ui::pal::textMuted);
        noteText.setPosition({left, list.position.y + HeaderH});
        noteText.draw(window);
    }
}

// 16.4 eval graph: the 8.5 eval-graph promise, upgraded — a win% polyline
// (White's seat, White advantage up) across every analyzed ply, with the
// chip layer's classified plies marked in their class color. Plies the
// engine never scored are gaps, not fake midlines.
void AnalysisScreen::drawEvalGraph(sf::RenderWindow& window)
{
    const float x = panelLayout_.panelX;
    const float w = panelLayout_.panelWidth;
    const float y = panelLayout_.evalGraphY;
    const float h = panelLayout_.evalGraphH;
    if (w <= 0.f || h <= 0.f) return;

    sf::RectangleShape bg({w, h});
    bg.setPosition({x, y});
    bg.setFillColor(ui::pal::bgSunken);
    bg.setOutlineColor(ui::pal::stroke);
    bg.setOutlineThickness(1.f);
    window.draw(bg);

    // 50% midline.
    sf::Vertex mid[2] = {
        sf::Vertex{sf::Vector2f(x + 1.f, y + h / 2.f), ui::pal::strokeFaint},
        sf::Vertex{sf::Vector2f(x + w - 1.f, y + h / 2.f), ui::pal::strokeFaint},
    };
    window.draw(mid, 2, sf::PrimitiveType::Lines);

    const int total = navigator_.totalPlies();
    if (total <= 0) return;

    // Mover at ply p alternates from the START board's side to move, so
    // FEN-start replays (history archive) keep White's seat honest.
    const bool whiteStarts =
        navigator_.initialBoard().sideToMove() == Color::White;
    auto moverAt = [&](int ply) {
        const bool white = whiteStarts == (ply % 2 == 0);
        return white ? Color::White : Color::Black;
    };

    auto pointAt = [&](int ply) -> sf::Vector2f {
        float whiteWin;
        {
            std::lock_guard<std::mutex> lock(evalMutex_);
            const PlyEval& pe = evals_[ply];
            const float moverWin = pe.isMate
                ? (pe.mateIn > 0 ? 100.f : 0.f)
                : quality::winPercent(pe.score_cp);
            const Color mover = moverAt(ply);
            whiteWin = mover == Color::White ? moverWin : 100.f - moverWin;
        }
        return {
            x + 1.f + (static_cast<float>(ply) / static_cast<float>(total))
                * (w - 2.f),
            y + 1.f + (1.f - whiteWin / 100.f) * (h - 2.f),
        };
    };

    // doneCopy: the engine callback flips evalDone_ under the mutex, so
    // the draw path reads it under the mutex too (a plain read is a data
    // race). Snapshot once, then draw — pointAt re-locks per call.
    std::vector<char> doneCopy;
    {
        std::lock_guard<std::mutex> lock(evalMutex_);
        doneCopy.assign(evalDone_.begin(), evalDone_.end());
    }

    // Polyline segments only between consecutive analyzed plies.
    for (int ply = 0; ply < total; ++ply) {
        if (!doneCopy[ply] || !doneCopy[ply + 1]) continue;
        sf::Vertex seg[2] = {
            sf::Vertex{pointAt(ply), ui::pal::selectionBlue},
            sf::Vertex{pointAt(ply + 1), ui::pal::selectionBlue},
        };
        window.draw(seg, 2, sf::PrimitiveType::Lines);
    }

    // Classified markers ride the chip layer's colors.
    for (int ply = 0;
         ply < static_cast<int>(classLayer_.size()) && ply <= total; ++ply) {
        if (classLayer_[ply] < 0 || !doneCopy[ply]) continue;
        sf::CircleShape mark(3.f);
        mark.setPosition(pointAt(ply) - sf::Vector2f(3.f, 3.f));
        switch (static_cast<quality::MoveClass>(classLayer_[ply])) {
            case quality::MoveClass::Best:
                mark.setFillColor(ui::chips::best); break;
            case quality::MoveClass::Brilliant:
                mark.setFillColor(ui::chips::brilliant); break;
            case quality::MoveClass::Good:
                mark.setFillColor(ui::chips::good); break;
            case quality::MoveClass::Inaccuracy:
                mark.setFillColor(ui::chips::inaccuracy); break;
            case quality::MoveClass::Mistake:
                mark.setFillColor(ui::chips::mistake); break;
            case quality::MoveClass::Blunder:
                mark.setFillColor(ui::chips::blunder); break;
            case quality::MoveClass::Book:
                mark.setFillColor(ui::chips::book); break;
        }
        window.draw(mark);
    }

    // Current-ply cursor: a thin white tick for orientation.
    const int ply = navigator_.currentPly();
    if (ply >= 0 && ply <= total && doneCopy[ply]) {
        sf::Vector2f p = pointAt(ply);
        sf::Vertex tick[2] = {
            sf::Vertex{sf::Vector2f(p.x, y + 1.f), ui::pal::white},
            sf::Vertex{sf::Vector2f(p.x, y + h - 1.f), ui::pal::white},
        };
        window.draw(tick, 2, sf::PrimitiveType::Lines);
    }
}

} // namespace chess::client