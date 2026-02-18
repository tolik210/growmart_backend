// JwtAuthFilter.cc (внутри doFilter после decode токена)
std::string uid = payload["uid"].asString();
std::string jti = payload.isMember("jti") ? payload["jti"].asString() : "";
if (jti.empty()) return fcb(jsonErr("token missing jti", 401));

auto db = drogon::app().getDbClient();
db->execSqlAsync(
  "SELECT 1 FROM user_sessions "
  "WHERE user_id=$1::uuid AND access_jti=$2 "
  "AND revoked_at IS NULL AND expires_at>now()",
  [=](const drogon::orm::Result& r){
    if (r.empty()) return fcb(jsonErr("session invalid", 401));

    try { req->attributes()->insert("uid", uid); } catch (...) {}
    try { req->attributes()->insert("role", payload["role"].asString()); } catch (...) {}
    try { if (payload.isMember("iin_bin")) req->attributes()->insert("iin_bin", payload["iin_bin"].asString()); } catch (...) {}

    fccb();
  },
  [=](const drogon::orm::DrogonDbException& e){
    fcb(jsonErr(std::string("db error: ")+e.base().what(), 500));
  },
  uid, jti
);
