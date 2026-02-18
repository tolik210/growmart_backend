#include "JwtAuthFilter.h"
#include "../utils/jwt_hmac.h"
#include <drogon/drogon.h>
#include <json/json.h>
#include <cstdlib>

using namespace drogon;

static HttpResponsePtr jsonErr(const std::string& msg, int code) {
  Json::Value j; j["error"] = msg;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)code);
  return r;
}

static std::string envOr(const char* k, const std::string& defv) {
  const char* v = std::getenv(k);
  return v ? std::string(v) : defv;
}

void JwtAuthFilter::doFilter(const HttpRequestPtr& req,
                             FilterCallback&& fcb,
                             FilterChainCallback&& fccb) {
  std::string auth = req->getHeader("Authorization");
  if (auth.rfind("Bearer ", 0) != 0) return fcb(jsonErr("missing bearer token", 401));

  std::string token = auth.substr(7);
  std::string secret = envOr("JWT_SECRET", "");
  if (secret.empty()) return fcb(jsonErr("JWT_SECRET not set", 500));

  Json::Value payload;
  std::string err;
  if (!jwt_hmac::decode(token, secret, payload, err)) {
    return fcb(jsonErr("invalid token: " + err, 401));
  }

  std::string uid = payload.get("uid", "").asString();
  std::string jti = payload.get("jti", "").asString();
  if (uid.empty()) return fcb(jsonErr("token missing uid", 401));
  if (jti.empty()) return fcb(jsonErr("token missing jti", 401));

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "SELECT 1 FROM user_sessions "
    "WHERE user_id=$1::uuid AND access_jti=$2 "
    "AND revoked_at IS NULL AND expires_at > now()",
    [req, fccb, fcb, payload, uid](const drogon::orm::Result& r) mutable {
      if (r.empty()) return fcb(jsonErr("session invalid", 401));

      try { req->attributes()->insert("uid", uid); } catch (...) {}
      try { req->attributes()->insert("role", payload.get("role","").asString()); } catch (...) {}
      try {
        if (payload.isMember("iin_bin")) req->attributes()->insert("iin_bin", payload["iin_bin"].asString());
      } catch (...) {}

      fccb();
    },
    [fcb](const drogon::orm::DrogonDbException& e) mutable {
      fcb(jsonErr(std::string("db error: ") + e.base().what(), 500));
    },
    uid, jti
  );
}
