#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class ContractsSignController : public drogon::HttpController<ContractsSignController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(ContractsSignController::getSigningPayload, "/contracts/{1}/signing-payload", Get, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsSignController::postSignature,     "/contracts/{1}/signatures", Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsSignController::listSignatures,    "/contracts/{1}/signatures", Get, "JwtAuthFilter");
  METHOD_LIST_END

  void getSigningPayload(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId);
  void postSignature(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId);
  void listSignatures(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId);
};
