#include <atomic>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>

#include "log.h"
#include "server.h"

static std::atomic<bool> shutdownFlag{false};

static void signalHandler(int) { chess::server::stopServer(shutdownFlag); }

static void printUsage(const char* prog)
{
    std::cout << "Usage: " << prog << " [options]\n"
              << "  --port <N>        Listen port (default: 5555)\n"
              "  --host <addr>     Bind address (default: 0.0.0.0)\n"
              "  --max-clients <N> Max simultaneous clients (default: 64)\n"
              "  --timeout <secs>  Idle timeout in seconds (default: 0 = disabled)\n"
              "  --grace-ms <ms>   Reconnect grace for dropped players (11.2,\n"
              "                    default: 30000)\n"
              "  --arena-rounds <N> Games per entrant before the arena ends\n"
              "                    (12.3, default: 3)\n"
              "  --swiss-join-ms <ms> Swiss join window before round 1 (18.3,\n"
              "                    default: 30000)\n"
              "  --bot-personas <spec> Persona presets for spawned bots (17.3):\n"
              "                    Name=depth:movetime[:skill], comma-separated\n"
              "                    (e.g. \"Sable=4:500:6,Oracle=0:2000\"; bots\n"
              "                    cycle through the table and take its names)\n"
              "  --bots            Enable matchmaking bots: a solo join spawns\n"
              "                    a bot opponent (also implied by --bot-personas)\n"
              "  --log-file <path> Log to file in addition to stdout\n"
              "  --db <path>       SQLite file for accounts/games (default: off)\n"
              "  --log-level <L>   Min log level: info, warn, error (default: info)\n"
              "  --help            Show this help\n";
}

int main(int argc, char* argv[])
{
    chess::server::ServerConfig config;
    std::string logFile;
    LogLevel logLevel = LogLevel::Info;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "--port" && i + 1 < argc) {
            int p = std::atoi(argv[++i]);
            if (p < 1 || p > 65535) {
                LOG_ERROR("Port must be 1-65535");
                return 1;
            }
            config.port = static_cast<unsigned short>(p);
        } else if (arg == "--host" && i + 1 < argc) {
            config.host = argv[++i];
        } else if (arg == "--max-clients" && i + 1 < argc) {
            int m = std::atoi(argv[++i]);
            if (m < 1) {
                LOG_ERROR("Max clients must be at least 1");
                return 1;
            }
            config.maxClients = static_cast<std::size_t>(m);
        } else if (arg == "--timeout" && i + 1 < argc) {
            config.timeout = std::atoll(argv[++i]);
            if (config.timeout < 0) {
                LOG_ERROR("Timeout must be non-negative");
                return 1;
            }
        } else if (arg == "--grace-ms" && i + 1 < argc) {
            config.reconnectGraceMs = std::atoll(argv[++i]);
            if (config.reconnectGraceMs < 0) {
                LOG_ERROR("Grace must be non-negative");
                return 1;
            }
        } else if (arg == "--arena-rounds" && i + 1 < argc) {
            config.arenaRounds = std::atoi(argv[++i]);
            if (config.arenaRounds < 1) {
                LOG_ERROR("Arena rounds must be at least 1");
                return 1;
            }
        } else if (arg == "--swiss-join-ms" && i + 1 < argc) {
            config.swissJoinMs = std::atoll(argv[++i]);
            if (config.swissJoinMs < 0) {
                LOG_ERROR("Swiss join window must be non-negative");
                return 1;
            }
        } else if (arg == "--bots") {
            // Audit: botsEnabled could never be true from the shipped
            // binary — no flag reached it, so a solo join never spawned a
            // bot and the whole persona table was dead in production.
            config.botsEnabled = true;
        } else if (arg == "--bot-personas" && i + 1 < argc) {
            // 17.3: persona table for spawned bots; malformed entries are
            // skipped by the parser, so a bad flag never kills startup.
            // Providing personas implies the bots feature.
            config.botPersonas =
                chess::server::parseBotPersonas(argv[++i]);
            config.botsEnabled = true;
            if (config.botPersonas.empty())
                LOG_WARN("No usable bot personas parsed - falling back to "
                         "the flat bot naming");
        } else if (arg == "--log-file" && i + 1 < argc) {
            logFile = argv[++i];
        } else if (arg == "--db" && i + 1 < argc) {
            config.dbPath = argv[++i];
        } else if (arg == "--log-level" && i + 1 < argc) {
            std::string level = argv[++i];
            if (level == "warn") logLevel = LogLevel::Warn;
            else if (level == "error") logLevel = LogLevel::Error;
            else if (level != "info") {
                LOG_ERROR("Invalid log level: " + level);
                return 1;
            }
        } else {
            LOG_ERROR("Unknown option: " + arg);
            printUsage(argv[0]);
            return 1;
        }
    }

    logSetLevel(logLevel);
    if (!logFile.empty())
        logSetFile(logFile);

    std::signal(SIGINT, signalHandler);

    auto port = chess::server::runServer(config, shutdownFlag);
    return port == 0 ? 1 : 0;
}
