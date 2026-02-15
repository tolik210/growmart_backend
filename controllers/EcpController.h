#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class EcpController : public drogon::HttpController<EcpController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(EcpController::signDocument, "/ecp/sign", Post, "JwtAuthFilter");
  METHOD_LIST_END

  void signDocument(const HttpRequestPtr& req, std::function<void (const HttpResponsePtr&)>&& cb);
};
