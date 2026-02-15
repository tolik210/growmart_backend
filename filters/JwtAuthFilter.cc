#include "JwtAuthFilter.h"
#include "../utils/jwt_hmac.h"
#include <drogon/drogon.h>

static drogon::HttpResponsePtr jsonErr(const std::string& msg, int code) {
  Json::Value j; j["error"]=msg;
  auto r = drogon::HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((drogon::HttpStatusCode)code);
  return r;
}

static std::string envOr(const char* k, const std::string& defv){
  const char* v = std::getenv(k);
  return v ? std::string(v) : defv;
}

void JwtAuthFilter::doFilter(const drogon::HttpRequestPtr& req,
                             drogon::FilterCallback&& fcb,
                             drogon::FilterChainCallback&& fccb) {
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

  // ✅ put attributes (compatible with older drogon)
  try { req->attributes()->insert("uid", payload["uid"].asString()); } catch (...) {}
  try { req->attributes()->insert("role", payload["role"].asString()); } catch (...) {}
  try {
    if (payload.isMember("iin_bin")) req->attributes()->insert("iin_bin", payload["iin_bin"].asString());
  } catch (...) {}

  fccb();
}
