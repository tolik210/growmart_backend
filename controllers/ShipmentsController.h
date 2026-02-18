#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class ShipmentsController : public drogon::HttpController<ShipmentsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(ShipmentsController::createShipment,  "/contracts/{1}/shipments", Post, "JwtAuthFilter");
    ADD_METHOD_TO(ShipmentsController::deliverShipment, "/shipments/{1}/deliver",   Post, "JwtAuthFilter");
  METHOD_LIST_END

  void createShipment(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId);
  void deliverShipment(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string shipmentId);
};
