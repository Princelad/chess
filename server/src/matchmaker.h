#pragma once

#include <optional>
#include <utility>
#include <vector>

struct Client;

class Matchmaker {
public:
    std::optional<std::pair<Client*, Client*>> enqueue(Client& client);
    void remove(Client& client);

    // 18.2: read-only view of the waiting queue (oldest first) for the lobby
    // snapshot. Entries are live Client pointers, reaped before their owner
    // is erased.
    const std::vector<Client*>& waiting() const { return queue_; }

private:
    std::vector<Client*> queue_;
};
