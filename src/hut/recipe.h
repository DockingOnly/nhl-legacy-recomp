// nhllegacy - the local HUT server: the recipe, HUT's economy as numbers.
//
// The files are assets/hut/recipe/*.toml: cards (catalog.cpp), rewards (hut_rewards.cpp), store
// (hut_packs.cpp, hut_newplayer.cpp), tournaments and auction. Keys here are the table and key
// joined by dots, with the file's name first: store.toml's [packs.bronze] price is
// "store.packs.bronze.price".
//
// Every reader passes its default, so a missing file or key never stops the server.

#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "common.h"

namespace nhllegacy::hut {

class Recipe {
 public:
  i64 Int(std::string_view key, i64 fallback) const;
  double Num(std::string_view key, double fallback) const;
  bool Bool(std::string_view key, bool fallback) const;
  std::string Str(std::string_view key, std::string_view fallback) const;
  std::vector<double> Nums(std::string_view key, std::vector<double> fallback) const;
  std::vector<std::string> Strs(std::string_view key, std::vector<std::string> fallback) const;
  // The names one level under `prefix`, in the order they were set: Children("store.packs") is
  // {"bronze", "silver", ...}.
  std::vector<std::string> Children(std::string_view prefix) const;

  void Set(std::string key, std::string value) { SetList(std::move(key), {std::move(value)}); }
  void SetList(std::string key, std::vector<std::string> values);

 private:
  const std::vector<std::string>* Get(std::string_view key) const;
  std::map<std::string, std::vector<std::string>, std::less<>> values_;
  std::vector<std::string> order_;
};

// Adds a TOML file's values under `name` (its file name without .toml); values already there are
// replaced, so a player's own file can go over the built-in one. Takes the TOML the recipe files
// use: tables, integers, floats, booleans, strings and flat arrays. "" or what is wrong and where
// (recipe_toml.cpp).
std::string AddRecipeToml(Recipe& recipe, std::string_view name, std::string_view text);

}  // namespace nhllegacy::hut
