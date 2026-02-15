#include "AuthService.h"
#include <drogon/drogon.h>
#include <openssl/sha.h>
#include <iomanip>
#include <sstream>
#include <random>
#include <jwt-cpp/jwt.h>

static std::string jwtSecret() {
  // Лучше читать из env: JWT_SECRET
  const char* s = std::getenv("JWT_SECRET");
  return s ? std::string(s) : std::string("DEV_SECRET_CHANGE_ME");
}

std::string AuthService::randomSalt(size_t n) {
  static const char* chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  std::random_device rd;
  std::mt19937 gen(rd());
  std::uniform_int_distribution<> dis(0, 61);

  std::string out;
  out.reserve(n);
  for (size_t i=0;i<n;i++) out.push_back(chars[dis(gen)]);
  return out;
}

std::string AuthService::sha256Hex(const std::string& s) {
  unsigned char hash[SHA256_DIGEST_LENGTH];
  SHA256(reinterpret_cast<const unsigned char*>(s.data()), s.size(), hash);
  std::ostringstream oss;
  for (int i=0;i<SHA256_DIGEST_LENGTH;i++)
    oss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
  return oss.str();
}

std::string AuthService::hashPassword(const std::string& password, const std::string& salt) {
  // MVP: sha256(salt + password)
  return sha256Hex(salt + password);
}

bool AuthService::verifyPassword(const std::string& password, const std::string& salt, const std::string& hash) {
  return hashPassword(password, salt) == hash;
}

std::string AuthService::issueJwt(const AuthUser& u) {
  using namespace std::chrono;
  auto now = system_clock::now();
  auto exp = now + hours(24*7); // 7 дней

  auto token = jwt::create()
    .set_issuer("growmart")
    .set_type("JWS")
    .set_issued_at(now)
    .set_expires_at(exp)
    .set_payload_claim("uid", jwt::claim(u.userId))
    .set_payload_claim("role", jwt::claim(u.role))
    .set_payload_claim("iin_bin", jwt::claim(u.iinBin))
    .sign(jwt::algorithm::hs256{jwtSecret()});

  return token;
}

bool AuthService::verifyJwt(const std::string& token, AuthUser& out, std::string& err) {
  try {
    auto decoded = jwt::decode(token);
    auto verifier = jwt::verify()
      .allow_algorithm(jwt::algorithm::hs256{jwtSecret()})
      .with_issuer("growmart");

    verifier.verify(decoded);

    out.userId = decoded.get_payload_claim("uid").as_string();
    out.role = decoded.get_payload_claim("role").as_string();
    out.iinBin = decoded.get_payload_claim("iin_bin").as_string();
    return true;
  } catch (const std::exception& e) {
    err = e.what();
    return false;
  }
}
