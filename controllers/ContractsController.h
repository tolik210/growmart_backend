#pragma once
#include <drogon/HttpController.h>

class ContractsController : public drogon::HttpController<ContractsController> {
public:
  METHOD_LIST_BEGIN
    ADD_METHOD_TO(ContractsController::createContract, "/contracts", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::listContracts, "/contracts", drogon::Get, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::sendContract, "/contracts/{1}/send", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::signContract, "/contracts/{1}/sign", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::getContract, "/contracts/{1}", drogon::Get, "JwtAuthFilter");

    // Documents
    ADD_METHOD_TO(ContractsController::createDoc, "/contracts/{1}/documents", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::uploadDoc, "/contracts/{1}/documents/{2}/upload", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::sendDoc, "/contracts/{1}/documents/{2}/send", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::signDoc, "/contracts/{1}/documents/{2}/sign", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::rejectDoc, "/contracts/{1}/documents/{2}/reject", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ContractsController::downloadDoc, "/contracts/{1}/documents/{2}/download", drogon::Get, "JwtAuthFilter");
  METHOD_LIST_END

  void createContract(const drogon::HttpRequestPtr& req,
                      std::function<void(const drogon::HttpResponsePtr&)>&& cb);

  void listContracts(const drogon::HttpRequestPtr& req,
                     std::function<void(const drogon::HttpResponsePtr&)>&& cb);

  void sendContract(const drogon::HttpRequestPtr& req,
                    std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                    std::string id);

  void signContract(const drogon::HttpRequestPtr& req,
                    std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                    std::string id);

  void getContract(const drogon::HttpRequestPtr& req,
                   std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                   std::string id);

  void createDoc(const drogon::HttpRequestPtr& req,
                 std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                 std::string contractId);

  void uploadDoc(const drogon::HttpRequestPtr& req,
                 std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                 std::string contractId,
                 std::string docId);

  void sendDoc(const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& cb,
               std::string contractId,
               std::string docId);

  void signDoc(const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& cb,
               std::string contractId,
               std::string docId);

  void rejectDoc(const drogon::HttpRequestPtr& req,
                 std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                 std::string contractId,
                 std::string docId);

  void downloadDoc(const drogon::HttpRequestPtr& req,
                   std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                   std::string contractId,
                   std::string docId);
};
