#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class NotificationsController : public HttpController<NotificationsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(NotificationsController::listNotifications, "/notifications", Get, "JwtAuthFilter");                 // ?unread=1
    ADD_METHOD_TO(NotificationsController::markRead, "/notifications/{1}/read", Post, "JwtAuthFilter");              // mark one
    ADD_METHOD_TO(NotificationsController::markAllRead, "/notifications/read-all", Post, "JwtAuthFilter");           // mark all
  METHOD_LIST_END

  void listNotifications(const HttpRequestPtr& req,
                         std::function<void(const HttpResponsePtr&)>&& cb);

  void markRead(const HttpRequestPtr& req,
                std::function<void(const HttpResponsePtr&)>&& cb,
                std::string id);

  void markAllRead(const HttpRequestPtr& req,
                   std::function<void(const HttpResponsePtr&)>&& cb);
};
