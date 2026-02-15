#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class PartnerController : public drogon::HttpController<PartnerController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(PartnerController::listShipments, "/partner/logistics/shipments", Get, "JwtAuthFilter");
    ADD_METHOD_TO(PartnerController::createShipment, "/partner/logistics/shipments", Post, "JwtAuthFilter");
    ADD_METHOD_TO(PartnerController::updateShipmentStatus, "/partner/logistics/shipments/{1}/status", Post, "JwtAuthFilter");
  METHOD_LIST_END

  void listShipments(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb);
  void createShipment(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb);
  void updateShipmentStatus(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string shipmentId);
};
