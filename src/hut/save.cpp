#include "save.h"

namespace nhllegacy::hut {

std::unique_ptr<SaveStore> OpenSaveFolder(std::filesystem::path, LogFn log) {
  if (log) log(LogLevel::kWarning, "hut: the save file isn't written yet; progress is kept in memory only");
  return std::make_unique<MemorySaveStore>();
}

}  // namespace nhllegacy::hut
