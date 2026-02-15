#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class IntegrationsController : public HttpController<IntegrationsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(IntegrationsController::bankWebhook, "/integrations/bank/webhook", Post);
  METHOD_LIST_END

  void bankWebhook(const HttpRequestPtr& req,
                   std::function<void(const HttpResponsePtr&)>&& cb);
};
