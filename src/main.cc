#include <drogon/drogon.h>
#include "../services/OutboxWorker.h"

using namespace drogon;

int main() {
  drogon::app().createDbClient(
    "postgresql",
    "127.0.0.1",
    5432,
    "growmart",
    "growmart_user",
    "growmart_pass",
    4
  );

  drogon::app().registerHandler(
    "/health",
    [](const HttpRequestPtr&, std::function<void (const HttpResponsePtr&)>&& cb){
      Json::Value j;
      j["ok"] = true;
      cb(HttpResponse::newHttpJsonResponse(j));
    },
    {Get}
  );

  startOutboxWorker();
    drogon::app().addListener("127.0.0.1", 8080);
    drogon::app().run();
    return 0;

}
