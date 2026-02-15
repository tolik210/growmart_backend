#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class PaymentsController : public HttpController<PaymentsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(PaymentsController::capturePayment, "/payments/{1}/capture", Post, "JwtAuthFilter");
    ADD_METHOD_TO(PaymentsController::initPayment, "/payments/init", Post, "JwtAuthFilter");
    ADD_METHOD_TO(PaymentsController::getPayment,  "/payments/{1}", Get, "JwtAuthFilter");
    ADD_METHOD_TO(PaymentsController::listPayments, "/payments", Get, "JwtAuthFilter"); // ?contract_id=
  METHOD_LIST_END

  void initPayment(const HttpRequestPtr& req,
                   std::function<void(const HttpResponsePtr&)>&& cb);

  void getPayment(const HttpRequestPtr& req,
                  std::function<void(const HttpResponsePtr&)>&& cb,
                  std::string paymentId);

  void listPayments(const HttpRequestPtr& req,
                    std::function<void(const HttpResponsePtr&)>&& cb);

  void capturePayment(const HttpRequestPtr& req,
                    std::function<void(const HttpResponsePtr&)>&& cb,
                    std::string paymentId);
};
