#pragma once
#include <drogon/drogon.h>
#include <json/json.h>
#include <exception>

inline void auditLogAsync(const drogon::HttpRequestPtr& req,
                          const std::string& action,
                          const std::string& entityType,
                          const std::string& entityId,
                          const Json::Value& meta = Json::Value(Json::objectValue)) {
  auto db = drogon::app().getDbClient();

  std::string uid = "";
  std::string role = "";

  // ✅ Compatible with older Drogon: try/catch get<>
  try { uid = req->attributes()->get<std::string>("uid"); } catch (...) {}
  try { role = req->attributes()->get<std::string>("role"); } catch (...) {}

  std::string ip = req->peerAddr().toIp();
  std::string ua = req->getHeader("User-Agent");

  Json::StreamWriterBuilder w; w["indentation"]="";
  std::string metaStr = Json::writeString(w, meta);

  db->execSqlAsync(
    "INSERT INTO audit_log(actor_user_id, actor_role, action, entity_type, entity_id, ip, user_agent, meta) "
    "VALUES(NULLIF($1,'' )::uuid, NULLIF($2,''), $3, NULLIF($4,''), NULLIF($5,''), $6, $7, $8::jsonb)",
    [](const drogon::orm::Result&){},
    [](const drogon::orm::DrogonDbException&){},
    uid, role, action, entityType, entityId, ip, ua, metaStr
  );
}
