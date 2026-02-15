#pragma once
#include <drogon/HttpController.h>

class UserController : public drogon::HttpController<UserController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(UserController::me, "/me", drogon::Get, "JwtAuthFilter");
  METHOD_LIST_END

  void me(const drogon::HttpRequestPtr& req,
          std::function<void(const drogon::HttpResponsePtr&)>&& cb);
};
