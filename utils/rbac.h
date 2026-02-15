#pragma once
#include <string>

inline bool isBuyer(const std::string& role){
  return role=="buyer_b2b" || role=="buyer_c2b" || role=="admin";
}

inline bool isSeller(const std::string& role){
  // seller can be seller_b2b or farmer (supplier)
  return role=="seller_b2b" || role=="farmer" || role=="admin";
}

inline bool isRegulator(const std::string& role){
  return role=="gov" || role=="admin";
}

inline bool isBankPartner(const std::string& role){
  return role=="bank" || role=="admin";
}

inline bool isLogisticsPartner(const std::string& role){
  return role=="logistic_partner" || role=="admin";
}

inline bool isAi(const std::string& role){
  return role=="ai_module" || role=="admin";
}
