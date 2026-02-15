#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class LogisticsController : public drogon::HttpController<LogisticsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(LogisticsController::createShipment, "/partner/logistics/shipments", Post, "JwtAuthFilter");
    ADD_METHOD_TO(LogisticsController::listShipments,   "/partner/logistics/shipments", Get,  "JwtAuthFilter");
  METHOD_LIST_END

  void createShipment(const HttpRequestPtr& req, std::function<void (const HttpResponsePtr&)>&& cb);
  void listShipments(const HttpRequestPtr& req, std::function<void (const HttpResponsePtr&)>&& cb);
};
