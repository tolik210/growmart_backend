#include <drogon/drogon.h>
#include <openssl/hmac.h>
#include <sstream>
#include <iomanip>
#include "../utils/integrations/adapters.h"

using namespace drogon;

static std::string envOr(const char* k, const std::string& defv){
  const char* v = std::getenv(k);
  return v? std::string(v) : defv;
}
static std::string hexLower(const unsigned char* data, unsigned int len){
  std::ostringstream oss;
  for(unsigned int i=0;i<len;i++){
    oss << std::hex << std::setw(2) << std::setfill('0') << (int)data[i];
  }
  return oss.str();
}
static std::string hmacSha256Hex(const std::string& secret, const std::string& msg){
  unsigned int len=0;
  unsigned char out[EVP_MAX_MD_SIZE];
  HMAC(EVP_sha256(),
       (const unsigned char*)secret.data(), (int)secret.size(),
       (const unsigned char*)msg.data(), (int)msg.size(),
       out, &len);
  return hexLower(out, len);
}

class OutboxWorker {
public:
  void start() {
    app().getLoop()->runEvery(2.0, [this](){
      this->tick();
    });
  }

private:
  void tick() {
    auto db = app().getDbClient();

    db->execSqlAsync(
      "WITH picked AS ( "
      "  SELECT id FROM outbox_events "
      "  WHERE status='new' AND (locked_at IS NULL OR locked_at < now() - interval '30 seconds') "
      "  ORDER BY created_at ASC "
      "  LIMIT 10 "
      "  FOR UPDATE SKIP LOCKED "
      ") "
      "UPDATE outbox_events o SET locked_at=now(), status='processing' "
      "FROM picked WHERE o.id=picked.id "
      "RETURNING o.id::text, o.topic, o.payload::text",
      [this](const orm::Result& r){
        for (auto& row: r) {
          std::string id = row["id"].as<std::string>();
          std::string topic = row["topic"].as<std::string>();
          std::string payload = row["payload"].as<std::string>();
          handleEvent(id, topic, payload);
        }
      },
      [](const orm::DrogonDbException& e){
        LOG_ERROR << "outbox pick error: " << e.base().what();
      }
    );
  }

  void finishOk(const std::string& eventId) {
    auto db = app().getDbClient();
    db->execSqlAsync(
      "UPDATE outbox_events SET status='done', locked_at=NULL WHERE id=$1::uuid",
      [](const orm::Result&){},
      [](const orm::DrogonDbException& e){ LOG_ERROR << "outbox finish ok error: " << e.base().what(); },
      eventId
    );
  }

  void finishFail(const std::string& eventId, const std::string& err) {
    auto db = app().getDbClient();
    db->execSqlAsync(
      "UPDATE outbox_events SET status='new', locked_at=NULL, attempts=attempts+1, last_error=$2 "
      "WHERE id=$1::uuid AND attempts < 20",
      [](const orm::Result&){},
      [](const orm::DrogonDbException& e){ LOG_ERROR << "outbox finish fail error: " << e.base().what(); },
      eventId, err
    );
  }

  void handleEvent(const std::string& eventId, const std::string& topic, const std::string& payloadText) {
    if (topic == "payment.init") {
      handlePaymentInit(eventId, payloadText);
      return;
    }
    if (topic == "logistics.create") {
      handleLogisticsCreate(eventId, payloadText);
      return;
    }
    if (topic == "esf.issue") {
      handleEsfIssue(eventId, payloadText);
      return;
    }
    finishOk(eventId);
  }

  // ---- payment.init (у тебя уже было, оставляем как есть) ----
  void handlePaymentInit(const std::string& eventId, const std::string& payloadText) {
    Json::Value payload;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream iss(payloadText);
    if (!Json::parseFromStream(rb, iss, &payload, &errs)) {
      return finishFail(eventId, "bad payload json");
    }

    std::string paymentId = payload.get("payment_id","").asString();
    if (paymentId.empty()) return finishFail(eventId, "missing payment_id");

    auto db = app().getDbClient();

    db->execSqlAsync(
      "SELECT id::text, amount::float8 AS amount, currency, status "
      "FROM payments WHERE id=$1::uuid",
      [this, eventId, paymentId](const orm::Result& r){
        if (r.empty()) return finishFail(eventId, "payment not found");
        std::string st = r[0]["status"].as<std::string>();
        double amount = r[0]["amount"].as<double>();
        std::string currency = r[0]["currency"].as<std::string>();

        if (st=="captured" || st=="failed" || st=="expired") return finishOk(eventId);

        std::string providerPaymentId = "mock-" + paymentId.substr(0,8);
        std::string providerRef = "rrn-" + paymentId.substr(0,6);

        auto db2 = app().getDbClient();
        db2->execSqlAsync(
          "UPDATE payments SET provider='bank_mock', provider_payment_id=$2, provider_ref=$3 "
          "WHERE id=$1::uuid",
          [this, eventId, paymentId, providerPaymentId, providerRef, amount, currency](const orm::Result&){

            std::string secret = envOr("BANK_WEBHOOK_SECRET", "dev_secret_change_me");
            Json::Value j;
            j["event"]="payment.captured";
            j["payment_id"]=paymentId;
            j["provider_payment_id"]=providerPaymentId;
            j["provider_ref"]=providerRef;
            j["amount"]=amount;
            j["currency"]=currency;

            Json::StreamWriterBuilder wb;
            std::string body = Json::writeString(wb, j);
            std::string sig = hmacSha256Hex(secret, body);

            auto client = HttpClient::newHttpClient("http://127.0.0.1:8080");
            auto req = HttpRequest::newHttpRequest();
            req->setMethod(Post);
            req->setPath("/integrations/bank/webhook");
            req->setContentTypeCode(CT_APPLICATION_JSON);
            req->addHeader("X-Growmart-Signature", sig);
            req->setBody(body);

            client->sendRequest(req, [this, eventId](ReqResult res, const HttpResponsePtr& resp){
              if (res != ReqResult::Ok || !resp) return finishFail(eventId, "webhook request failed");
              if (resp->getStatusCode() >= 300) return finishFail(eventId, "webhook non-2xx");
              finishOk(eventId);
            });
          },
          [this, eventId](const orm::DrogonDbException& e){
            finishFail(eventId, std::string("db update payment: ")+e.base().what());
          },
          paymentId, providerPaymentId, providerRef
        );
      },
      [this, eventId](const orm::DrogonDbException& e){
        finishFail(eventId, std::string("db read payment: ")+e.base().what());
      },
      paymentId
    );
  }

  // ---- logistics.create ----
  void handleLogisticsCreate(const std::string& eventId, const std::string& payloadText) {
    Json::Value payload;
    Json::CharReaderBuilder rb; std::string errs;
    std::istringstream iss(payloadText);
    if (!Json::parseFromStream(rb, iss, &payload, &errs)) return finishFail(eventId, "bad json payload");

    std::string shipmentId = payload.get("shipment_id","").asString();
    if (shipmentId.empty()) return finishFail(eventId, "missing shipment_id");

    auto db = app().getDbClient();
    auto adapter = makeLogisticsAdapterMock();

    db->execSqlAsync(
      "SELECT id::text, status, meta::text FROM shipments WHERE id=$1::uuid FOR UPDATE",
      [this, eventId, shipmentId, adapter](const orm::Result& r){
        if (r.empty()) return finishFail(eventId, "shipment not found");
        std::string st = r[0]["status"].as<std::string>();
        if (st=="created" || st=="in_transit" || st=="delivered") return finishOk(eventId);

        Json::Value req;
        req["shipment_id"]=shipmentId;

        auto res = adapter->createShipment(req);
        if (!res.ok) return finishFail(eventId, res.error.empty()?"createShipment failed":res.error);

        auto db2 = app().getDbClient();
        db2->execSqlAsync(
          "UPDATE shipments SET status='created', provider=$2, provider_shipment_id=$3, meta=meta||$4::jsonb, updated_at=now() "
          "WHERE id=$1::uuid",
          [this, eventId](const orm::Result&){ finishOk(eventId); },
          [this, eventId](const orm::DrogonDbException& e){ finishFail(eventId, e.base().what()); },
          shipmentId, "logistics_mock", res.provider_shipment_id, res.meta.toStyledString()
        );
      },
      [this, eventId](const orm::DrogonDbException& e){ finishFail(eventId, e.base().what()); },
      shipmentId
    );
  }

  // ---- esf.issue ----
  void handleEsfIssue(const std::string& eventId, const std::string& payloadText) {
    Json::Value payload;
    Json::CharReaderBuilder rb; std::string errs;
    std::istringstream iss(payloadText);
    if (!Json::parseFromStream(rb, iss, &payload, &errs)) return finishFail(eventId, "bad json payload");

    std::string esfId = payload.get("esf_id","").asString();
    if (esfId.empty()) return finishFail(eventId, "missing esf_id");

    auto db = app().getDbClient();
    auto adapter = makeEsfAdapterMock();

    db->execSqlAsync(
      "SELECT id::text, status, payload::text FROM esf_documents WHERE id=$1::uuid FOR UPDATE",
      [this, eventId, esfId, adapter](const orm::Result& r){
        if (r.empty()) return finishFail(eventId, "esf not found");
        std::string st = r[0]["status"].as<std::string>();
        if (st=="issued") return finishOk(eventId);

        // берем payload из таблицы
        Json::Value esfPayload;
        Json::CharReaderBuilder rb2; std::string errs2;
        std::istringstream iss2(r[0]["payload"].as<std::string>());
        if (!Json::parseFromStream(rb2, iss2, &esfPayload, &errs2)) {
          esfPayload = Json::objectValue;
        }

        auto res = adapter->issue(esfPayload);
        if (!res.ok) return finishFail(eventId, res.error.empty()?"issue failed":res.error);

        auto db2 = app().getDbClient();
        db2->execSqlAsync(
          "UPDATE esf_documents SET status='issued', provider=$2, provider_doc_id=$3, meta=meta||$4::jsonb, updated_at=now() "
          "WHERE id=$1::uuid",
          [this, eventId](const orm::Result&){ finishOk(eventId); },
          [this, eventId](const orm::DrogonDbException& e){ finishFail(eventId, e.base().what()); },
          esfId, "esf_mock", res.provider_doc_id, res.meta.toStyledString()
        );
      },
      [this, eventId](const orm::DrogonDbException& e){ finishFail(eventId, e.base().what()); },
      esfId
    );
  }
};

// exposed helper
void startOutboxWorker() {
  static OutboxWorker w;
  w.start();
}
