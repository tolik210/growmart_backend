#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class AuthController : public HttpController<AuthController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(AuthController::registerUser, "/auth/register", Post);
    ADD_METHOD_TO(AuthController::login,        "/auth/login", Post);
    ADD_METHOD_TO(AuthController::refresh,      "/auth/refresh", Post);
    ADD_METHOD_TO(AuthController::logout,       "/auth/logout", Post);
    ADD_METHOD_TO(AuthController::me,           "/auth/me", Get, "JwtAuthFilter");
  METHOD_LIST_END

  void registerUser(const HttpRequestPtr& req,
                    std::function<void(const HttpResponsePtr&)>&& cb);

  void login(const HttpRequestPtr& req,
             std::function<void(const HttpResponsePtr&)>&& cb);

  void refresh(const HttpRequestPtr& req,
               std::function<void(const HttpResponsePtr&)>&& cb);

  void logout(const HttpRequestPtr& req,
              std::function<void(const HttpResponsePtr&)>&& cb);

  void me(const HttpRequestPtr& req,
          std::function<void(const HttpResponsePtr&)>&& cb);
};
