#include "IntegrationsController.h"
#include <drogon/drogon.h>
#include <openssl/hmac.h>
#include <sstream>
#include <iomanip>

using namespace drogon;

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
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

static std::string envOr(const char* k, const std::string& defv){
  const char* v = std::getenv(k);
  return v? std::string(v) : defv;
}

void IntegrationsController::bankWebhook(const HttpRequestPtr& req,
                                        std::function<void(const HttpResponsePtr&)>&& cb) {
  // 1) verify signature
  // Bank sends:
  //  - header: X-Growmart-Signature: <hex(hmac_sha256(secret, raw_body))>
  //  - JSON: { "event":"payment.captured", "payment_id":"uuid", "provider_payment_id":"...", "provider_ref":"...", "amount":123.45, "currency":"KZT" }
  std::string secret = envOr("BANK_WEBHOOK_SECRET", "dev_secret_change_me");

  auto sig = req->getHeader("X-Growmart-Signature");
  if (sig.empty()) return cb(jsonErr("missing signature", 401));

  std::string raw(req->getBody()); // raw body
  auto calc = hmacSha256Hex(secret, std::string(raw));

  // constant-ish compare
  if (sig.size()!=calc.size()) return cb(jsonErr("bad signature", 401));
  unsigned char diff=0;
  for (size_t i=0;i<sig.size();i++) diff |= (unsigned char)(sig[i]^calc[i]);
  if (diff!=0) return cb(jsonErr("bad signature", 401));

  // 2) parse json
  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string event = (*body).get("event","").asString();
  std::string paymentId = (*body).get("payment_id","").asString();
  std::string providerPaymentId = (*body).get("provider_payment_id","").asString();
  std::string providerRef = (*body).get("provider_ref","").asString();
  double amount = (*body).get("amount", 0).asDouble();
  std::string currency = (*body).get("currency","KZT").asString();

  if (event != "payment.captured") return cb(jsonErr("unsupported event", 400));
  if (paymentId.empty()) return cb(jsonErr("payment_id required", 400));

  auto db = app().getDbClient();
  auto tr = db->newTransaction();

  // 3) lock payment + contract
  tr->execSqlAsync(
    "SELECT p.id::text AS payment_id, p.status AS pay_status, p.amount::float8 AS pay_amount, p.currency AS pay_currency, "
    "       p.contract_id::text AS contract_id, "
    "       c.status AS contract_status, c.qty::float8 AS qty, c.product_id::text AS product_id "
    "FROM payments p JOIN contracts c ON c.id=p.contract_id "
    "WHERE p.id=$1::uuid FOR UPDATE",
    [=](const orm::Result& r) mutable {
      if (r.empty()) return cb(jsonErr("payment not found", 404));

      std::string payStatus = r[0]["pay_status"].as<std::string>();
      std::string contractId = r[0]["contract_id"].as<std::string>();
      std::string contractStatus = r[0]["contract_status"].as<std::string>();
      std::string productId = r[0]["product_id"].as<std::string>();
      double qty = r[0]["qty"].as<double>();

      double payAmount = r[0]["pay_amount"].as<double>();
      std::string payCurrency = r[0]["pay_currency"].as<std::string>();

      // amount/currency must match (anti-tamper)
      if (amount > 0 && std::abs(amount - payAmount) > 0.0001) return cb(jsonErr("amount mismatch", 400));
      if (!currency.empty() && currency != payCurrency) return cb(jsonErr("currency mismatch", 400));

      // idempotency: already completed
      if (payStatus == "captured" && contractStatus == "completed") {
        Json::Value out; out["ok"]=true; out["note"]="already completed";
        return cb(HttpResponse::newHttpJsonResponse(out));
      }

      // 4) mark payment captured (idempotent)
      tr->execSqlAsync(
        "UPDATE payments SET status='captured', captured_at=now(), provider='bank_webhook', "
        "provider_payment_id=COALESCE(NULLIF($2,''), provider_payment_id), "
        "provider_ref=COALESCE(NULLIF($3,''), provider_ref) "
        "WHERE id=$1::uuid AND status IN ('pending','authorized','captured')",
        [=](const orm::Result&) mutable {

          // 5) lock product and apply completion (variant A): stock -= qty, reserved -= qty
          tr->execSqlAsync(
            "SELECT stock::float8 AS stock, reserved::float8 AS reserved FROM products WHERE id=$1::uuid FOR UPDATE",
            [=](const orm::Result& pr) mutable {
              if (pr.empty()) return cb(jsonErr("product not found", 404));
              double stock = pr[0]["stock"].as<double>();
              double reserved = pr[0]["reserved"].as<double>();

              if (reserved < qty) return cb(jsonErr("reserved less than qty (data mismatch)", 400));
              if (stock < qty) return cb(jsonErr("stock less than qty (data mismatch)", 400));

              tr->execSqlAsync(
                "UPDATE products SET stock=stock-$2, reserved=reserved-$2 WHERE id=$1::uuid",
                [=](const orm::Result&) mutable {

                  // 6) complete contract (idempotent)
                  tr->execSqlAsync(
                    "UPDATE contracts SET status='completed', completed_at=now() "
                    "WHERE id=$1::uuid AND status IN ('active','completed')",
                    [=](const orm::Result&) mutable {

                      // 7) outbox event
                      tr->execSqlAsync(
                        "INSERT INTO outbox_events(topic,payload) VALUES "
                        "('payment.captured', jsonb_build_object('payment_id',$1,'contract_id',$2))",
                        [=](const orm::Result&) {
                          Json::Value out; out["ok"]=true; out["payment_id"]=paymentId; out["contract_id"]=contractId;
                          cb(HttpResponse::newHttpJsonResponse(out));
                        },
                        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                        paymentId, contractId
                      );
                    },
                    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                    contractId
                  );
                },
                [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                productId, qty
              );
            },
            [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
            productId
          );
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
        paymentId, providerPaymentId, providerRef
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    paymentId
  );
}
