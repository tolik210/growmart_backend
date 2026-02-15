#pragma once
#include <drogon/WebSocketController.h>
#include <atomic>

using namespace drogon;

class NotificationsWs : public WebSocketController<NotificationsWs> {
public:
  void handleNewMessage(const WebSocketConnectionPtr&,
                        std::string&&,
                        const WebSocketMessageType&) override;

  void handleNewConnection(const HttpRequestPtr&,
                           const WebSocketConnectionPtr&) override;

  void handleConnectionClosed(const WebSocketConnectionPtr&) override;

  WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/ws/notifications");
  WS_PATH_LIST_END

private:
  void startPolling(const WebSocketConnectionPtr& conn,
                    const std::string& uid);

  std::atomic<bool> running_{true};
};
