// The recipe files' reader (recipe_toml.cpp), and the recipe files in the repo.

#include <filesystem>
#include <fstream>
#include <iterator>

#include "check.h"
#include "recipe.h"

using namespace nhllegacy::hut;

namespace {

std::string Error(std::string_view text) {
  Recipe r;
  return AddRecipeToml(r, "t", text);
}

}  // namespace

TEST(recipe_toml_good_file) {
  Recipe r;
  const std::string error = AddRecipeToml(r, "store",
                                          "\xEF\xBB\xBF# a comment\r\n"
                                          "top = 5\r\n"
                                          "\r\n"
                                          "[packs.gold]  # another\r\n"
                                          "price = 7_500\r\n"
                                          "name = \"Gold \\\"#1\\\" \\u00e9\"\r\n"
                                          "path = 'a\\b'\r\n"
                                          "open = true\n"
                                          "odds = [0.5, +2, -1.5e1, # why\n"
                                          "  4,\n"
                                          "]\n"
                                          "[packs.bronze]\n"
                                          "price=400\n"
                                          "tags = [\"a\", 'b,c']\n"
                                          "none = []\n"
                                          "extra.deep = false\n"
                                          "[packs]\n"
                                          "count = 2");
  CHECK_EQ(error, std::string());
  CHECK_EQ(r.Int("store.top", 0), i64{5});
  CHECK_EQ(r.Int("store.packs.gold.price", 0), i64{7500});
  CHECK_EQ(r.Str("store.packs.gold.name", ""), std::string("Gold \"#1\" \xC3\xA9"));
  CHECK_EQ(r.Str("store.packs.gold.path", ""), std::string("a\\b"));
  CHECK_EQ(r.Bool("store.packs.gold.open", false), true);
  CHECK(r.Nums("store.packs.gold.odds", {}) == (std::vector<double>{0.5, 2, -15, 4}));
  CHECK(r.Strs("store.packs.bronze.tags", {}) == (std::vector<std::string>{"a", "b,c"}));
  CHECK(r.Strs("store.packs.bronze.none", {"x"}).empty());  // an empty list is a choice
  CHECK(r.Nums("store.packs.bronze.none", {1}).empty());
  CHECK_EQ(r.Int("store.packs.bronze.none", 3), i64{3});
  CHECK_EQ(r.Bool("store.packs.bronze.extra.deep", true), false);
  CHECK_EQ(r.Int("store.packs.count", 0), i64{2});
  CHECK(r.Children("store.packs") == (std::vector<std::string>{"gold", "bronze", "count"}));
}

TEST(recipe_toml_a_file_goes_over_another) {
  Recipe r;
  CHECK_EQ(AddRecipeToml(r, "cards", "a = 1\nb = 2"), std::string());
  CHECK_EQ(AddRecipeToml(r, "cards", "b = 3"), std::string());
  CHECK_EQ(r.Int("cards.a", 0), i64{1});
  CHECK_EQ(r.Int("cards.b", 0), i64{3});
  // A file with a mistake changes nothing.
  CHECK(!AddRecipeToml(r, "cards", "a = 9\nb = oops").empty());
  CHECK_EQ(r.Int("cards.a", 0), i64{1});
  CHECK_EQ(AddRecipeToml(r, "cards", ""), std::string());
}

TEST(recipe_toml_bad_files_say_where) {
  const struct {
    const char* text;
    const char* line;
  } bad[] = {
      {"a = ", "line 1"},
      {"a = 1\nb", "line 2"},
      {"a = 1\n\n# c\nb = hello", "line 4"},
      {"a = 1 2", "line 1"},
      {"a = \"open", "line 1"},
      {"a = \"open\nb = 1", "line 1"},
      {"a = \"\\q\"", "line 1"},
      {"a = \"\\ud800\"", "line 1"},
      {"a = \"\\u12", "line 1"},
      {"a = [1, 2\nb = 3", "line 2"},
      {"a = [1\n,,2]", "line 2"},
      {"a = [[1]]", "line 1"},
      {"a = {b = 1}", "line 1"},
      {"a = \"\"\"x\"\"\"", "line 1"},
      {"[[a]]", "line 1"},
      {"[a", "line 1"},
      {"[]", "line 1"},
      {"[a]\nb = 1\n[a]\nc = 2", "line 3"},
      {"a = 1\na = 2", "line 2"},
      {"a = 1\n[a]\nb = 2", "line 2"},
      {"a = 1\na.b = 2", "line 2"},
      {"a.b = 1\na = 2", "line 2"},
      {"a = 007", "line 1"},
      {"a = 1.", "line 1"},
      {"a = .5", "line 1"},
      {"a = 1__0", "line 1"},
      {"a = 1_", "line 1"},
      {"a = 0x10", "line 1"},
      {"a = -", "line 1"},
      {"a = nan", "line 1"},
      {"a = 99999999999999999999", "line 1"},
      {"a = 1e999", "line 1"},
      {"a = 2026-12-21", "line 1"},
      {"= 1", "line 1"},
      {"a..b = 1", "line 1"},
  };
  for (const auto& b : bad) {
    const std::string error = Error(b.text);
    CHECK_MSG(error.find(std::string("t.toml, ") + b.line + ":") == 0,
              std::string(b.text) + " -> \"" + error + "\"");
  }
}

// Every recipe file in the repo reads, whichever lane it came from.
TEST(recipe_files_in_the_repo_read) {
  const auto folder = std::filesystem::path(HUT_REPO_ROOT) / "assets" / "hut" / "recipe";
  if (!std::filesystem::exists(folder)) return;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    if (entry.path().extension() != ".toml") continue;
    std::ifstream in(entry.path(), std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    Recipe r;
    CHECK_EQ(AddRecipeToml(r, entry.path().stem().string(), text), std::string());
  }
}
