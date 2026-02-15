#include "NotifyHub.h"
#include <drogon/drogon.h>

std::mutex NotifyHub::mx;
std::unordered_map<std::string, std::unordered_set<drogon::WebSocketConnectionPtr>> NotifyHub::connsByRole;

void NotifyHub::handleNewConnection(const drogon::HttpRequestPtr& req,
                                    const drogon::WebSocketConnectionPtr& conn) {
  // JwtAuthFilter уже положил роль/uid в attributes
  auto role = req->attributes()->get<std::string>("role");
  auto uid  = req->attributes()->get<std::string>("uid");

  conn->setContext(std::make_shared<std::string>(uid)); // для удаления

  std::lock_guard<std::mutex> lock(mx);
  connsByRole[role].insert(conn);

  Json::Value hello;
  hello["type"] = "ws.connected";
  hello["role"] = role;
  conn->send(Json::writeString(Json::StreamWriterBuilder(), hello));
}

void NotifyHub::handleNewMessage(const drogon::WebSocketConnectionPtr& conn,
                                 std::string&& message,
                                 const drogon::WebSocketMessageType& type) {
  // MVP: можно игнорировать входящие
  (void)conn; (void)message; (void)type;
}

void NotifyHub::handleConnectionClosed(const drogon::WebSocketConnectionPtr& conn) {
  std::lock_guard<std::mutex> lock(mx);
  for (auto& kv : connsByRole) kv.second.erase(conn);
}

void NotifyHub::notifySellers(const Json::Value& payload) {
  std::lock_guard<std::mutex> lock(mx);
  auto it = connsByRole.find("seller");
  if (it == connsByRole.end()) return;

  Json::Value msg;
  msg["type"] = "notification";
  msg["payload"] = payload;

  std::string out = Json::writeString(Json::StreamWriterBuilder(), msg);
  for (auto& c : it->second) {
    if (c) c->send(out);
  }
}
