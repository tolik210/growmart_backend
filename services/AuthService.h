#pragma once
#include <string>
#include <json/json.h>

struct AuthUser {
  std::string userId;
  std::string role;
  std::string iinBin;
};

class AuthService {
public:
  static std::string randomSalt(size_t n=16);
  static std::string sha256Hex(const std::string& s);
  static std::string hashPassword(const std::string& password, const std::string& salt);
  static bool verifyPassword(const std::string& password, const std::string& salt, const std::string& hash);

  static std::string issueJwt(const AuthUser& u);
  static bool verifyJwt(const std::string& token, AuthUser& out, std::string& err);
};
