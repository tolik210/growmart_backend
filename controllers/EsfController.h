#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class EsfController : public drogon::HttpController<EsfController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(EsfController::createDraft, "/contracts/{1}/esf", Post, "JwtAuthFilter");
    ADD_METHOD_TO(EsfController::sendEsf,     "/contracts/{1}/esf/{2}/send", Post, "JwtAuthFilter");
  METHOD_LIST_END

  void createDraft(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId);
  void sendEsf(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId, std::string esfId);
};
