add_library(chessclient STATIC
src/connection.cpp
    src/app.cpp
    src/boardview.cpp
    src/board_interaction.cpp
    src/config.cpp
    src/sfx.cpp
    src/avatars.cpp
    src/eval_harness.cpp
    src/move_quality.cpp
    src/analysis_notes.cpp
    src/study.cpp
    src/rush.cpp
    src/daily.cpp
    src/lessons.cpp
    src/bot_personas.cpp
    src/widgets/label.cpp
    src/widgets/panel.cpp
    src/widgets/button.cpp
    src/widgets/text_field.cpp
    src/widgets/move_navigator.cpp
    src/widgets/checkbox.cpp
    src/widgets/player_card.cpp
    src/ui/strings.cpp
    src/screens/connect_screen.cpp
    src/screens/daily_screen.cpp
    src/screens/challenge_screen.cpp
    src/screens/lobby_screen.cpp
    src/screens/menu_screen.cpp
    src/screens/settings_screen.cpp
    src/screens/game_screen.cpp
    src/screens/game_over_screen.cpp
    src/screens/history_screen.cpp
    src/screens/leaderboard_screen.cpp
    src/screens/lesson_screen.cpp
    src/screens/profile_screen.cpp
    src/screens/friends_screen.cpp
    src/screens/local_game_screen.cpp
    src/screens/persona_select_screen.cpp
    src/screens/play_hub_screen.cpp
    src/screens/puzzle_screen.cpp
    src/screens/rush_screen.cpp
    src/screens/tournament_lobby_screen.cpp
    src/puzzles.cpp
    src/screens/analysis_screen.cpp
    src/screens/report_screen.cpp
    src/screens/hud.cpp
    src/screens/board_layout.cpp)
target_include_directories(chessclient PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(chessclient PUBLIC chessnet chesscore chessuci
    ${CHESS_SFML_GRAPHICS_TARGET}
    ${CHESS_SFML_WINDOW_TARGET}
    ${CHESS_SFML_NETWORK_TARGET}
    ${CHESS_SFML_AUDIO_TARGET})

add_executable(chess-client src/main.cpp)
target_link_libraries(chess-client PRIVATE chessclient
    ${CHESS_SFML_GRAPHICS_TARGET}
    ${CHESS_SFML_WINDOW_TARGET}
    ${CHESS_SFML_NETWORK_TARGET}
    ${CHESS_SFML_AUDIO_TARGET})
