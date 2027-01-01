if(BUILD_TESTING)
    include(FetchContent)

    set(BUILD_GMOCK OFF CACHE BOOL "Build gmock" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "Install gtest" FORCE)

    set(_gtest_build_testing ${BUILD_TESTING})
    set(BUILD_TESTING OFF CACHE BOOL "Build tests" FORCE)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.17.0
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(googletest)
    set(BUILD_TESTING ${_gtest_build_testing} CACHE BOOL "Build tests" FORCE)

    add_executable(chess-tests
        test_main.cpp
        core/types_test.cpp
        core/board_test.cpp
        core/state_test.cpp
        core/startpos_test.cpp
        core/move_test.cpp
        core/fen_test.cpp
        core/movegen_test.cpp
        core/makemove_test.cpp
        core/san_test.cpp
        core/chess960_test.cpp
        core/variant_test.cpp
        core/perft_test.cpp
        core/endgame_test.cpp
        core/uci_move_test.cpp
        core/pgn_test.cpp
        db/sha256_test.cpp
        db/database_test.cpp
        db/auth_test.cpp
        db/glicko2_test.cpp
        db/player_store_test.cpp
        db/rating_class_test.cpp
        db/game_store_test.cpp
        db/daily_store_test.cpp
        db/moderation_store_test.cpp
        net/protocol_test.cpp
        server/clock_test.cpp
        server/matchmaker_test.cpp
        server/challenges_test.cpp
        server/daily_test.cpp
        server/match_test.cpp
        server/spectator_test.cpp
        server/spectate_select_test.cpp
        server/bot_match_test.cpp
        server/tournament_test.cpp
        server/swiss_test.cpp
        client/connection_test.cpp
        client/move_navigator_test.cpp
        client/board_interaction_test.cpp
        client/config_test.cpp
        client/chat_test.cpp
        client/ui_helpers_test.cpp
        client/keyboard_test.cpp
        client/move_animator_test.cpp
        client/premove_test.cpp
        client/eco_test.cpp
        client/sfx_test.cpp
        client/widget_test.cpp
        client/theme_test.cpp
        client/motion_test.cpp
        client/icons_test.cpp
        client/avatars_test.cpp
        client/archive_pgn_test.cpp
        client/game_over_transition_test.cpp
        client/screen_graveyard_test.cpp
        client/offer_prompt_test.cpp
        client/strings_test.cpp
        uci/engine_test.cpp
        e2e/e2e_test.cpp
        e2e/rated_test.cpp
        e2e/reconnect_test.cpp
        e2e/takeback_test.cpp
        e2e/rematch_test.cpp
        e2e/chess960_test.cpp
        e2e/bot_queue_test.cpp
        e2e/arena_test.cpp
        e2e/spectator_test.cpp
        e2e/challenge_test.cpp
        e2e/lobby_test.cpp
        e2e/swiss_test.cpp
        e2e/friends_test.cpp
        e2e/profile_test.cpp
        e2e/invite_test.cpp
        e2e/lobby_chat_test.cpp
        e2e/explorer_test.cpp
        e2e/daily_test.cpp
        e2e/moderation_test.cpp
        client/puzzle_test.cpp
        client/puzzle_tactics_test.cpp
        client/board_layout_test.cpp
        client/canvas_layout_test.cpp
        client/eval_harness_test.cpp
        client/move_quality_test.cpp
        client/analysis_notes_test.cpp
        client/analysis_lines_test.cpp
        client/board_edit_test.cpp
        client/game_review_test.cpp
        client/study_test.cpp
        client/rush_test.cpp
        client/daily_test.cpp
        client/persona_test.cpp
        client/lobby_format_test.cpp
        client/sparkline_test.cpp
        client/report_reasons_test.cpp
        client/explorer_format_test.cpp
        client/daily_games_test.cpp
        client/spectators_test.cpp
        client/lessons_test.cpp
        server/bot_personas_test.cpp
        server/invites_test.cpp
        server/fair_play_test.cpp)

    target_link_libraries(chess-tests PRIVATE chesscore chessnet chessclient chessserver chessuci chessdb GTest::gtest_main)
    target_compile_definitions(chess-tests PRIVATE
        CHESS_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets"
        CHESS_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

    if(WIN32)
        add_executable(mock_engine uci/mock_engine_main.cpp)
        add_dependencies(chess-tests mock_engine)
        set_target_properties(mock_engine PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
            RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_BINARY_DIR}"
            RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_BINARY_DIR}"
            RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_CURRENT_BINARY_DIR}"
            RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_CURRENT_BINARY_DIR}")
        set(_mock_copy_commands)
        foreach(_mock_stem
                mock_engine_fen mock_engine_none mock_engine_once
                mock_engine_stale mock_engine_multipv mock_engine_slow
                mock_engine_mute mock_engine_late_die)
            list(APPEND _mock_copy_commands COMMAND ${CMAKE_COMMAND} -E copy
                $<TARGET_FILE:mock_engine>
                $<TARGET_FILE_DIR:mock_engine>/${_mock_stem}${CMAKE_EXECUTABLE_SUFFIX})
        endforeach()
        add_custom_command(TARGET mock_engine POST_BUILD ${_mock_copy_commands} VERBATIM)
        set(CHESS_MOCK_ENGINE_PATH
            "${CMAKE_CURRENT_BINARY_DIR}/mock_engine${CMAKE_EXECUTABLE_SUFFIX}")
    else()
        set(CHESS_MOCK_ENGINE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/uci/mock_engine.py")
    endif()

    include(GoogleTest)
    gtest_discover_tests(chess-tests PROPERTIES
        ENVIRONMENT "MOCK_ENGINE_PATH=${CHESS_MOCK_ENGINE_PATH}")
endif()
