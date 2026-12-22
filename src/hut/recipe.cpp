#include "recipe.h"

#include <algorithm>
#include <charconv>

namespace nhllegacy::hut {

namespace {

template <class T>
bool Parse(const std::string& text, T& out) {
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
  return error == std::errc() && end == text.data() + text.size();
}

// A key's first (or only) value.
template <class T>
bool Parse(const std::vector<std::string>* values, T& out) {
  return values && !values->empty() && Parse(values->front(), out);
}

}  // namespace

const std::vector<std::string>* Recipe::Get(std::string_view key) const {
  const auto it = values_.find(key);
  return it == values_.end() ? nullptr : &it->second;
}

i64 Recipe::Int(std::string_view key, i64 fallback) const {
  i64 out = 0;
  return Parse(Get(key), out) ? out : fallback;
}

double Recipe::Num(std::string_view key, double fallback) const {
  double out = 0;
  return Parse(Get(key), out) ? out : fallback;
}

bool Recipe::Bool(std::string_view key, bool fallback) const {
  const auto* v = Get(key);
  if (!v || v->empty()) return fallback;
  return v->front() == "true" ? true : v->front() == "false" ? false : fallback;
}

std::string Recipe::Str(std::string_view key, std::string_view fallback) const {
  const auto* v = Get(key);
  return v && !v->empty() ? v->front() : std::string(fallback);
}

std::vector<double> Recipe::Nums(std::string_view key, std::vector<double> fallback) const {
  const auto* v = Get(key);
  if (!v) return fallback;
  std::vector<double> out;
  for (const std::string& text : *v) {
    double n = 0;
    if (!Parse(text, n)) return fallback;
    out.push_back(n);
  }
  return out;
}

std::vector<std::string> Recipe::Strs(std::string_view key, std::vector<std::string> fallback) const {
  const auto* v = Get(key);
  return v ? *v : fallback;
}

std::vector<std::string> Recipe::Children(std::string_view prefix) const {
  std::vector<std::string> out;
  for (const std::string& key : order_) {
    if (key.size() <= prefix.size() + 1 || !key.starts_with(prefix) || key[prefix.size()] != '.') continue;
    const std::string rest = key.substr(prefix.size() + 1);
    std::string child = rest.substr(0, rest.find('.'));
    if (std::find(out.begin(), out.end(), child) == out.end()) out.push_back(std::move(child));
  }
  return out;
}

void Recipe::SetList(std::string key, std::vector<std::string> values) {
  if (!values_.contains(key)) order_.push_back(key);
  values_[std::move(key)] = std::move(values);
}

}  // namespace nhllegacy::hut
