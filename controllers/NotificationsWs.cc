#include "NotificationsWs.h"
#include <json/json.h>
#include <drogon/utils/Jwt.h>

static std::string envOr(const char* k, const std::string& defv){
  const char* v = std::getenv(k);
  return v ? std::string(v) : defv;
}

static std::string getQueryToken(const HttpRequestPtr& req){
  // /ws/notifications?token=...
  auto token = req->getParameter("token");
  return token;
}

static bool verifyJwtAndExtract(const std::string& token, std::string& uid, std::string& role, std::string& iin){
  std::string secret = envOr("JWT_SECRET", "devsecret");

  drogon::utils::Jwt jwt;
  jwt.setSecret(secret);

  if (!jwt.verify(token)) return false;

  uid = jwt.getClaim("uid");
  role = jwt.getClaim("role");
  iin = jwt.getClaim("iin_bin");
  return !uid.empty() && !role.empty();
}

static bool canUseNotificationsWs(const std::string& role){
  // всем авторизованным можно, но можешь ограничить
  return !role.empty();
}

void NotificationsWs::handleNewConnection(const HttpRequestPtr& req,
                                          const WebSocketConnectionPtr& conn) {
  std::string token = getQueryToken(req);
  if (token.empty()) {
    Json::Value j; j["error"]="missing token";
    conn->send(j.toStyledString());
    conn->shutdown();
    return;
  }

  std::string uid, role, iin;
  if (!verifyJwtAndExtract(token, uid, role, iin) || !canUseNotificationsWs(role)) {
    Json::Value j; j["error"]="unauthorized";
    conn->send(j.toStyledString());
    conn->shutdown();
    return;
  }

  conn->setContext(std::make_shared<std::string>(uid));

  Json::Value hello;
  hello["type"]="hello";
  hello["uid"]=uid;
  hello["role"]=role;
  conn->send(hello.toStyledString());

  startPolling(conn, uid);
}

void NotificationsWs::handleNewMessage(const WebSocketConnectionPtr& conn,
                                       std::string&& msg,
                                       const WebSocketMessageType& type) {
  (void)type;
  Json::Value j;
  j["type"]="echo";
  j["msg"]=msg;
  conn->send(j.toStyledString());
}

void NotificationsWs::handleConnectionClosed(const WebSocketConnectionPtr& conn) {
  (void)conn;
}

void NotificationsWs::startPolling(const WebSocketConnectionPtr& conn,
                                   const std::string& uid) {
  auto db = app().getDbClient();
  auto loop = app().getLoop();

  auto lastId = std::make_shared<long long>(0);

  std::function<void()> tick;
  tick = [=]() mutable {
    if (!conn->connected()) return;

    db->execSqlAsync(
      "SELECT id::bigint AS id, type, title, body, payload::text, created_at::text "
      "FROM notifications "
      "WHERE user_id=$1::uuid AND id > $2 "
      "ORDER BY id ASC LIMIT 50",
      [=](const drogon::orm::Result& r) mutable {
        if (!conn->connected()) return;

        if (!r.empty()) {
          Json::Value out;
          out["type"]="notifications";
          out["items"]=Json::arrayValue;

          for (auto& row: r) {
            long long idv = row["id"].as<long long>();
            if (idv > *lastId) *lastId = idv;

            Json::Value n;
            n["id"] = Json::Value((Json::Int64)idv);
            n["type"] = row["type"].as<std::string>();
            n["title"] = row["title"].as<std::string>();
            n["body"] = row["body"].as<std::string>();
            n["payload"] = row["payload"].as<std::string>();
            n["created_at"] = row["created_at"].as<std::string>();
            out["items"].append(n);
          }

          conn->send(out.toStyledString());
        }

        loop->runAfter(2.0, tick);
      },
      [=](const drogon::orm::DrogonDbException&) mutable {
        if (!conn->connected()) return;
        loop->runAfter(2.0, tick);
      },
      uid, (Json::Int64)(*lastId)
    );
  };

  loop->runAfter(0.2, tick);
}
