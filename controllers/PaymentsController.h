#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class PaymentsController : public drogon::HttpController<PaymentsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(PaymentsController::initPayment,    "/contracts/{1}/payments/init",   Post, "JwtAuthFilter");
    ADD_METHOD_TO(PaymentsController::capturePayment, "/payments/{1}/capture",          Post, "JwtAuthFilter");
  METHOD_LIST_END

  void initPayment(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId);
  void capturePayment(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string paymentId);
};
