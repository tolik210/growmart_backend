#include "UserController.h"
#include <drogon/drogon.h>

void UserController::me(const drogon::HttpRequestPtr& req,
                        std::function<void(const drogon::HttpResponsePtr&)>&& cb) {
  Json::Value out;
  out["id"] = req->attributes()->get<std::string>("uid");
  out["role"] = req->attributes()->get<std::string>("role");
  out["iin_bin"] = req->attributes()->get<std::string>("iin_bin");
  cb(drogon::HttpResponse::newHttpJsonResponse(out));
}
