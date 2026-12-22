#include "recipe.h"

namespace nhllegacy::hut {

std::string AddRecipeToml(Recipe&, std::string_view name, std::string_view) {
  return std::string(name) + ": the recipe reader isn't written yet";
}

}  // namespace nhllegacy::hut
