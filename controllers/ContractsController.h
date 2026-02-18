#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class ContractsController : public HttpController<ContractsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(ContractsController::myContracts, "/contracts/my", Get, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::getOne,      "/contracts/{1}", Get, "JwtAuthFilter");
  METHOD_LIST_END

  void myContracts(const HttpRequestPtr& req,
                   std::function<void(const HttpResponsePtr&)>&& cb);

  void getOne(const HttpRequestPtr& req,
              std::function<void(const HttpResponsePtr&)>&& cb,
              std::string contractId);
};
