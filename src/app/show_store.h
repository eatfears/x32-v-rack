#pragma once
#include "console/scenes.h"
#include <optional>

namespace x32 {
// One console's show folder. Read at startup, then use a single background writer.
class ShowStore {
  public:
    explicit ShowStore(std::filesystem::path folder) : folder(std::move(folder)) {}
    ShowStore(const ShowStore&) = delete;
    ShowStore& operator=(const ShowStore&) = delete;
    Show open();
    Show openExisting();
    void save(const Show& show);
  private:
    std::filesystem::path folder;
    unsigned long long generation = 0;
    std::optional<Show> previous;
    std::array<std::string,100> remainders;
    void finishCommit();
    void saveLocked(const Show&);
};

std::string mixRemainder(const SceneMix& saved,const SceneMix& native);
void restoreMixRemainder(Scene&,const std::string&);
}
