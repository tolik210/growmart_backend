#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class RegulatorController : public HttpController<RegulatorController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(RegulatorController::dashboard, "/regulator/dashboard", Get, "JwtAuthFilter");
    ADD_METHOD_TO(RegulatorController::contractsReport, "/regulator/reports/contracts", Get, "JwtAuthFilter");
    ADD_METHOD_TO(RegulatorController::paymentsReport, "/regulator/reports/payments", Get, "JwtAuthFilter");
    ADD_METHOD_TO(RegulatorController::stockReport, "/regulator/reports/stock", Get, "JwtAuthFilter");
  METHOD_LIST_END

  void dashboard(const HttpRequestPtr& req,
                 std::function<void(const HttpResponsePtr&)>&& cb);

  void contractsReport(const HttpRequestPtr& req,
                       std::function<void(const HttpResponsePtr&)>&& cb);

  void paymentsReport(const HttpRequestPtr& req,
                      std::function<void(const HttpResponsePtr&)>&& cb);

  void stockReport(const HttpRequestPtr& req,
                   std::function<void(const HttpResponsePtr&)>&& cb);
};
