#pragma once
#include <drogon/WebSocketController.h>
#include <unordered_map>
#include <unordered_set>
#include <mutex>

class NotifyHub : public drogon::WebSocketController<NotifyHub> {
public:
  WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/ws", "JwtAuthFilter"); // WS тоже защищаем JWT
  WS_PATH_LIST_END

  void handleNewMessage(const drogon::WebSocketConnectionPtr&,
                        std::string&&,
                        const drogon::WebSocketMessageType&) override;

  void handleNewConnection(const drogon::HttpRequestPtr&,
                           const drogon::WebSocketConnectionPtr&) override;

  void handleConnectionClosed(const drogon::WebSocketConnectionPtr&) override;

  // отправка всем продавцам (онлайн)
  static void notifySellers(const Json::Value& payload);

private:
  static std::mutex mx;
  static std::unordered_map<std::string, std::unordered_set<drogon::WebSocketConnectionPtr>> connsByRole;
};
