#pragma once
#include <drogon/HttpController.h>

using namespace drogon;

class RfqController : public HttpController<RfqController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(RfqController::createRfq, "/rfq", Post, "JwtAuthFilter");                          // buyer
    ADD_METHOD_TO(RfqController::listRfq,   "/rfq", Get, "JwtAuthFilter");                           // buyer/seller
    ADD_METHOD_TO(RfqController::getRfq,    "/rfq/{1}", Get, "JwtAuthFilter");                       // buyer/seller
    ADD_METHOD_TO(RfqController::createOffer, "/rfq/{1}/offer", Post, "JwtAuthFilter");              // seller
    ADD_METHOD_TO(RfqController::acceptOffer, "/rfq/{1}/offers/{2}/accept", Post, "JwtAuthFilter");  // buyer
  METHOD_LIST_END

  void createRfq(const HttpRequestPtr& req,
                 std::function<void(const HttpResponsePtr&)>&& cb);

  void listRfq(const HttpRequestPtr& req,
               std::function<void(const HttpResponsePtr&)>&& cb);

  void getRfq(const HttpRequestPtr& req,
              std::function<void(const HttpResponsePtr&)>&& cb,
              std::string rfqId);

  void createOffer(const HttpRequestPtr& req,
                   std::function<void(const HttpResponsePtr&)>&& cb,
                   std::string rfqId);

  void acceptOffer(const HttpRequestPtr& req,
                   std::function<void(const HttpResponsePtr&)>&& cb,
                   std::string rfqId,
                   std::string offerId);
};
