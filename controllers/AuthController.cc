#include "AuthController.h"
#include "../utils/jwt_hmac.h"
#include "../utils/audit.h"

#include <drogon/drogon.h>
#include <json/json.h>

#include <openssl/sha.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <sstream>
#include <iomanip>
#include <vector>
#include <set>
#include <cstdlib>

// --------------------------------------------------

static drogon::HttpResponsePtr jsonErr(const std::string& msg, int code) {
  Json::Value j;
  j["error"] = msg;
  auto r = drogon::HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((drogon::HttpStatusCode)code);
  return r;
}

static std::string envOr(const char* k, const std::string& defv) {
  const char* v = std::getenv(k);
  return v ? std::string(v) : defv;
}

static bool isProd() {
  return envOr("APP_ENV", "dev") == "prod";
}

// --------------------------------------------------
// SHA256 helper

static std::string sha256Hex(const std::string& s) {
  unsigned char hash[SHA256_DIGEST_LENGTH];
  SHA256((const unsigned char*)s.data(), s.size(), hash);
  std::ostringstream oss;
  for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
    oss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
  return oss.str();
}
static std::string newJti() {
  unsigned char buf[16];
  RAND_bytes(buf, sizeof(buf));
  return jwt_hmac::base64UrlEncode(std::string((char*)buf, sizeof(buf)));
}
// --------------------------------------------------
// Password hashing: PBKDF2-HMAC-SHA256
// format: pbkdf2$iters$salt_b64url$hash_b64url

static std::string pbkdf2Hash(const std::string& password, int iters = 120000) {
  unsigned char salt[16];
  if (RAND_bytes(salt, sizeof(salt)) != 1) return "";

  unsigned char dk[32];
  if (PKCS5_PBKDF2_HMAC(password.c_str(), password.size(),
                        salt, sizeof(salt),
                        iters,
                        EVP_sha256(),
                        sizeof(dk),
                        dk) != 1) {
    return "";
  }

  std::string saltB64 = jwt_hmac::base64UrlEncode(
      std::string((char*)salt, sizeof(salt)));
  std::string hashB64 = jwt_hmac::base64UrlEncode(
      std::string((char*)dk, sizeof(dk)));

  return "pbkdf2$" + std::to_string(iters) + "$" + saltB64 + "$" + hashB64;
}

static bool pbkdf2Verify(const std::string& password,
                         const std::string& stored) {
  if (stored.rfind("pbkdf2$", 0) != 0) return false;

  std::vector<std::string> p;
  std::stringstream ss(stored);
  std::string x;
  while (std::getline(ss, x, '$')) p.push_back(x);
  if (p.size() != 4) return false;

  int iters = std::stoi(p[1]);
  std::string salt = jwt_hmac::base64UrlDecode(p[2]);
  std::string hash = jwt_hmac::base64UrlDecode(p[3]);

  std::vector<unsigned char> dk(hash.size());
  if (PKCS5_PBKDF2_HMAC(password.c_str(), password.size(),
                        (const unsigned char*)salt.data(), salt.size(),
                        iters,
                        EVP_sha256(),
                        dk.size(),
                        dk.data()) != 1) {
    return false;
  }

  unsigned char diff = 0;
  for (size_t i = 0; i < dk.size(); i++)
    diff |= dk[i] ^ (unsigned char)hash[i];
  return diff == 0;
}

// --------------------------------------------------
// Tokens

static std::string newRefreshToken() {
  unsigned char buf[32];
  RAND_bytes(buf, sizeof(buf));
  return jwt_hmac::base64UrlEncode(std::string((char*)buf, sizeof(buf)));
}

static std::string newJti() {
  unsigned char buf[16];
  RAND_bytes(buf, sizeof(buf));
  return jwt_hmac::base64UrlEncode(std::string((char*)buf, sizeof(buf)));
}

static std::string getCookie(const drogon::HttpRequestPtr& req, const std::string& name) {
  auto cookies = req->getCookies();
  auto it = cookies.find(name);
  return it == cookies.end() ? "" : it->second;
}

static void setRefreshCookie(const drogon::HttpResponsePtr& resp, const std::string& refresh) {
  std::string cookie = "refresh_token=" + refresh + "; Path=/; HttpOnly; SameSite=Lax";
  if (isProd()) cookie += "; Secure";
  resp->addHeader("Set-Cookie", cookie);
}

static void clearRefreshCookie(const drogon::HttpResponsePtr& resp) {
  std::string cookie = "refresh_token=; Path=/; Max-Age=0; HttpOnly; SameSite=Lax";
  if (isProd()) cookie += "; Secure";
  resp->addHeader("Set-Cookie", cookie);
}

// --------------------------------------------------
// Roles

static bool isRoleAllowed(const std::string& role) {
  static const std::set<std::string> allowed = {
      "farmer",
      "buyer_b2b",
      "buyer_c2b",
      "regulator",
      "partner_bank",
      "partner_logistics",
      "admin",
      "system_ai",
      "system_integration"
  };
  return allowed.count(role) > 0;
}

// ==================================================
// REGISTER

void AuthController::registerUser(
    const drogon::HttpRequestPtr& req,
    std::function<void(const drogon::HttpResponsePtr&)>&& cb) {

  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string iin = (*body)["iin_bin"].asString();
  std::string password = (*body)["password"].asString();
  std::string role = (*body).get("role", "buyer_b2b").asString();

  if (iin.empty() || password.size() < 6)
    return cb(jsonErr("invalid input", 400));
  if (!isRoleAllowed(role))
    return cb(jsonErr("role invalid", 400));

  std::string hash = pbkdf2Hash(password);
  if (hash.empty())
    return cb(jsonErr("password hash failed", 500));

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
      "INSERT INTO users(iin_bin,password_hash,role) "
      "VALUES($1,$2,$3) RETURNING id::text",
      [=](const drogon::orm::Result& r) {
        Json::Value out;
        out["ok"] = true;
        out["id"] = r[0]["id"].as<std::string>();
        cb(drogon::HttpResponse::newHttpJsonResponse(out));
      },
      [cb](const drogon::orm::DrogonDbException& e) {
        cb(jsonErr(e.base().what(), 400));
      },
      iin, hash, role);
}

// ==================================================
// LOGIN (cookie refresh + user_sessions)

void AuthController::login(
    const drogon::HttpRequestPtr& req,
    std::function<void(const drogon::HttpResponsePtr&)>&& cb) {

  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string iin = (*body)["iin_bin"].asString();
  std::string password = (*body)["password"].asString();

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
      "SELECT id::text,password_hash,role FROM users WHERE iin_bin=$1",
      [=](const drogon::orm::Result& r) {
        if (r.empty())
          return cb(jsonErr("invalid credentials", 401));

        if (!pbkdf2Verify(password,
                          r[0]["password_hash"].as<std::string>()))
          return cb(jsonErr("invalid credentials", 401));

        std::string uid = r[0]["id"].as<std::string>();
        std::string role = r[0]["role"].as<std::string>();

        // access token payload
        std::string jti = newJti();
        Json::Value p;
        p["uid"] = uid;
        p["role"] = role;
        p["iin_bin"] = iin;
        p["jti"] = jti;

        // 15 min
        std::string token =
            jwt_hmac::encode(p, envOr("JWT_SECRET", "dev"), 15 * 60);

        // refresh
        std::string refresh = newRefreshToken();
        std::string refreshHash = sha256Hex(refresh);

        std::string ua = req->getHeader("User-Agent");
        std::string ip = req->getPeerAddr().toIp();

        db->execSqlAsync(
            "INSERT INTO user_sessions(user_id, refresh_token_hash, access_jti, user_agent, ip, expires_at) "
            "VALUES($1::uuid,$2,$3,$4,$5::inet, now()+interval '30 days')",
            [=](const drogon::orm::Result&) {
              Json::Value out;
              out["access_token"] = token;

              Json::Value u;
              u["id"] = uid;
              u["role"] = role;
              u["iin_bin"] = iin;
              out["user"] = u;

              auto resp = drogon::HttpResponse::newHttpJsonResponse(out);
              setRefreshCookie(resp, refresh);
              cb(resp);
            },
            [cb](const drogon::orm::DrogonDbException& e) {
              cb(jsonErr(e.base().what(), 500));
            },
            uid, refreshHash, jti, ua, ip);
      },
      [cb](const drogon::orm::DrogonDbException& e) {
        cb(jsonErr(e.base().what(), 500));
      },
      iin);
}

// ==================================================
// ME (from JWT attrs)

void AuthController::me(
    const drogon::HttpRequestPtr& req,
    std::function<void(const drogon::HttpResponsePtr&)>&& cb) {

  std::string uid, role, iin;
  try { uid = req->attributes()->get<std::string>("uid"); }
  catch (...) { return cb(jsonErr("unauthorized", 401)); }

  try { role = req->attributes()->get<std::string>("role"); } catch (...) {}
  try { iin = req->attributes()->get<std::string>("iin_bin"); } catch (...) {}

  Json::Value out;
  out["id"] = uid;
  out["role"] = role;
  out["iin_bin"] = iin;
  cb(drogon::HttpResponse::newHttpJsonResponse(out));
}

// ==================================================
// REFRESH (cookie refresh_token -> new access + update access_jti)

void AuthController::refresh(
    const drogon::HttpRequestPtr& req,
    std::function<void(const drogon::HttpResponsePtr&)>&& cb) {

  std::string refresh = getCookie(req, "refresh_token");
  if (refresh.empty()) return cb(jsonErr("no refresh cookie", 401));

  std::string hash = sha256Hex(refresh);

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
      "SELECT s.id::text AS sid, u.id::text AS uid, u.role, u.iin_bin "
      "FROM user_sessions s JOIN users u ON u.id=s.user_id "
      "WHERE s.refresh_token_hash=$1 AND s.revoked_at IS NULL AND s.expires_at>now()",
      [=](const drogon::orm::Result& r) {
        if (r.empty())
          return cb(jsonErr("invalid refresh", 401));

        std::string sid  = r[0]["sid"].as<std::string>();
        std::string uid  = r[0]["uid"].as<std::string>();
        std::string role = r[0]["role"].as<std::string>();
        std::string iin  = r[0]["iin_bin"].as<std::string>();

        std::string jti = newJti();
        Json::Value p;
        p["uid"] = uid;
        p["role"] = role;
        p["iin_bin"] = iin;
        p["jti"] = jti;

        std::string token =
            jwt_hmac::encode(p, envOr("JWT_SECRET", "dev"), 15 * 60);

        // update session access_jti
        db->execSqlAsync(
            "UPDATE user_sessions SET access_jti=$2 WHERE id=$1::uuid",
            [=](const drogon::orm::Result&) {
              Json::Value out;
              out["access_token"] = token;
              cb(drogon::HttpResponse::newHttpJsonResponse(out));
            },
            [cb](const drogon::orm::DrogonDbException& e) {
              cb(jsonErr(e.base().what(), 500));
            },
            sid, jti);
      },
      [cb](const drogon::orm::DrogonDbException& e) {
        cb(jsonErr(e.base().what(), 500));
      },
      hash);
}

// ==================================================
// LOGOUT (revoke by cookie refresh + clear cookie)

void AuthController::logout(
    const drogon::HttpRequestPtr& req,
    std::function<void(const drogon::HttpResponsePtr&)>&& cb) {

  std::string refresh = getCookie(req, "refresh_token");
  auto resp = drogon::HttpResponse::newHttpJsonResponse(Json::Value());
  clearRefreshCookie(resp);

  if (refresh.empty()) {
    Json::Value out; out["ok"] = true;
    resp->setBody(out.toStyledString());
    return cb(resp);
  }

  std::string hash = sha256Hex(refresh);
  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
      "UPDATE user_sessions SET revoked_at=now() WHERE refresh_token_hash=$1 AND revoked_at IS NULL",
      [=](const drogon::orm::Result&) {
        Json::Value out; out["ok"] = true;
        auto r2 = drogon::HttpResponse::newHttpJsonResponse(out);
        clearRefreshCookie(r2);
        cb(r2);
      },
      [=](const drogon::orm::DrogonDbException&) {
        Json::Value out; out["ok"] = true;
        auto r2 = drogon::HttpResponse::newHttpJsonResponse(out);
        clearRefreshCookie(r2);
        cb(r2);
      },
      hash);
}
