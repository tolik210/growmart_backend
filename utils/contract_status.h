#pragma once
#include <string>

inline bool canTransition(const std::string& from, const std::string& to) {
  if (from == "draft" && to == "signed") return true;
  if (from == "signed" && to == "active") return true;
  if (from == "active" && to == "delivered") return true;
  if (from == "delivered" && to == "completed") return true;
  return false;
}
