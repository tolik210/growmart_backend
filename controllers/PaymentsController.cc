#include "PaymentsController.h"
#include "../utils/rbac.h"
#include <json/json.h>
#include <drogon/drogon.h>

using namespace drogon;

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}

static std::string getHeaderOrEmpty(const HttpRequestPtr& req, const std::string& k){
  auto v = req->getHeader(k);
  return v.empty() ? "" : v;
}

void PaymentsController::initPayment(const HttpRequestPtr& req,
                                     std::function<void(const HttpResponsePtr&)>&& cb) {
  // auth
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isBuyer(role)) return cb(jsonErr("only buyer",403));

  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }

  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string contractId = (*body).get("contract_id","").asString();
  std::string method = (*body).get("method","card").asString();
  if (contractId.empty()) return cb(jsonErr("contract_id required", 400));

  // idempotency key (client should send)
  std::string idem = getHeaderOrEmpty(req, "Idempotency-Key");
  if (idem.size() > 200) idem = idem.substr(0,200);

  auto db = app().getDbClient();

  // 1) idempotency hit?
  if (!idem.empty()) {
    db->execSqlAsync(
      "SELECT id::text, contract_id::text, amount::float8 AS amount, currency, status, created_at::text "
      "FROM payments WHERE created_by=$1::uuid AND idempotency_key=$2 LIMIT 1",
      [=](const orm::Result& r){
        if (!r.empty()) {
          Json::Value out;
          out["payment_id"]=r[0]["id"].as<std::string>();
          out["contract_id"]=r[0]["contract_id"].as<std::string>();
          out["amount"]=r[0]["amount"].as<double>();
          out["currency"]=r[0]["currency"].as<std::string>();
          out["status"]=r[0]["status"].as<std::string>();
          out["idempotency"]=true;
          cb(HttpResponse::newHttpJsonResponse(out));
          return;
        }

        // else fallthrough: create new
        auto tr = db->newTransaction();
        tr->execSqlAsync(
          "SELECT buyer_id::text, status, COALESCE(total_amount,0)::float8 AS total_amount, COALESCE(currency,'KZT') AS currency "
          "FROM contracts WHERE id=$1::uuid FOR UPDATE",
          [=](const orm::Result& c) mutable {
            if (c.empty()) return cb(jsonErr("contract not found", 404));
            std::string buyer = c[0]["buyer_id"].as<std::string>();
            std::string st = c[0]["status"].as<std::string>();
            double amount = c[0]["total_amount"].as<double>();
            std::string currency = c[0]["currency"].as<std::string>();

            if (buyer != uid) return cb(jsonErr("not your contract", 403));
            if (st != "active") return cb(jsonErr("contract not active", 400));
            if (amount <= 0) return cb(jsonErr("contract total_amount not set", 400));

            tr->execSqlAsync(
              "INSERT INTO payments(contract_id,amount,currency,method,created_by,status,idempotency_key,provider) "
              "VALUES($1::uuid,$2,$3,$4,$5::uuid,'pending',$6,'bank_mock') RETURNING id::text",
              [=](const orm::Result& rr) mutable {
                std::string paymentId = rr[0]["id"].as<std::string>();

                tr->execSqlAsync(
                  "INSERT INTO outbox_events(topic,payload) VALUES "
                  "('payment.init', jsonb_build_object('payment_id',$1,'contract_id',$2))",
                  [=](const orm::Result&) {
                    Json::Value out;
                    out["payment_id"]=paymentId;
                    out["contract_id"]=contractId;
                    out["amount"]=amount;
                    out["currency"]=currency;
                    out["status"]="pending";
                    out["idempotency"]=false;
                    cb(HttpResponse::newHttpJsonResponse(out));
                  },
                  [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                  paymentId, contractId
                );
              },
              [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
              contractId, amount, currency, method, uid, idem
            );
          },
          [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
          contractId
        );
      },
      [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
      uid, idem
    );
    return;
  }

  // 2) no idempotency key -> create (allowed but not ideal)
  auto tr = db->newTransaction();
  tr->execSqlAsync(
    "SELECT buyer_id::text, status, COALESCE(total_amount,0)::float8 AS total_amount, COALESCE(currency,'KZT') AS currency "
    "FROM contracts WHERE id=$1::uuid FOR UPDATE",
    [=](const orm::Result& c) mutable {
      if (c.empty()) return cb(jsonErr("contract not found", 404));
      std::string buyer = c[0]["buyer_id"].as<std::string>();
      std::string st = c[0]["status"].as<std::string>();
      double amount = c[0]["total_amount"].as<double>();
      std::string currency = c[0]["currency"].as<std::string>();

      if (buyer != uid) return cb(jsonErr("not your contract", 403));
      if (st != "active") return cb(jsonErr("contract not active", 400));
      if (amount <= 0) return cb(jsonErr("contract total_amount not set", 400));

      tr->execSqlAsync(
        "INSERT INTO payments(contract_id,amount,currency,method,created_by,status,provider) "
        "VALUES($1::uuid,$2,$3,$4,$5::uuid,'pending','bank_mock') RETURNING id::text",
        [=](const orm::Result& rr) mutable {
          std::string paymentId = rr[0]["id"].as<std::string>();

          tr->execSqlAsync(
            "INSERT INTO outbox_events(topic,payload) VALUES "
            "('payment.init', jsonb_build_object('payment_id',$1,'contract_id',$2))",
            [=](const orm::Result&) {
              Json::Value out;
              out["payment_id"]=paymentId;
              out["contract_id"]=contractId;
              out["amount"]=amount;
              out["currency"]=currency;
              out["status"]="pending";
              cb(HttpResponse::newHttpJsonResponse(out));
            },
            [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
            paymentId, contractId
          );
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
        contractId, amount, currency, method, uid
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    contractId
  );
}

void PaymentsController::getPayment(const HttpRequestPtr& req,
                                    std::function<void(const HttpResponsePtr&)>&& cb,
                                    std::string paymentId) {
  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!(isBuyer(role) || isSeller(role) || role=="admin" || isBankPartner(role))) return cb(jsonErr("forbidden",403));

  auto db = app().getDbClient();
  db->execSqlAsync(
    "SELECT p.id::text, p.contract_id::text, p.amount::float8 AS amount, p.currency, p.status, p.method, p.provider, "
    "p.provider_payment_id, p.provider_ref, p.created_at::text, "
    "c.buyer_id::text, c.seller_id::text "
    "FROM payments p JOIN contracts c ON c.id=p.contract_id "
    "WHERE p.id=$1::uuid "
    "AND ($2='admin' OR c.buyer_id=$3::uuid OR c.seller_id=$3::uuid)",
    [=](const orm::Result& r){
      if (r.empty()) return cb(jsonErr("not found", 404));
      Json::Value out;
      out["id"]=r[0]["id"].as<std::string>();
      out["contract_id"]=r[0]["contract_id"].as<std::string>();
      out["amount"]=r[0]["amount"].as<double>();
      out["currency"]=r[0]["currency"].as<std::string>();
      out["status"]=r[0]["status"].as<std::string>();
      out["method"]=r[0]["method"].as<std::string>();
      out["provider"]=r[0]["provider"].as<std::string>();
      out["provider_payment_id"]=r[0]["provider_payment_id"].isNull()?"":r[0]["provider_payment_id"].as<std::string>();
      out["provider_ref"]=r[0]["provider_ref"].isNull()?"":r[0]["provider_ref"].as<std::string>();
      out["created_at"]=r[0]["created_at"].as<std::string>();
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    paymentId, role, uid
  );
}

void PaymentsController::listPayments(const HttpRequestPtr& req,
                                      std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!(isBuyer(role) || isSeller(role) || role=="admin" || isBankPartner(role))) return cb(jsonErr("forbidden",403));

  auto contractId = req->getParameter("contract_id");
  if (contractId.empty()) return cb(jsonErr("contract_id query required", 400));

  auto db = app().getDbClient();
  db->execSqlAsync(
    "SELECT p.id::text, p.contract_id::text, p.amount::float8 AS amount, p.currency, p.status, p.method, p.provider, "
    "p.provider_payment_id, p.provider_ref, p.created_at::text "
    "FROM payments p JOIN contracts c ON c.id=p.contract_id "
    "WHERE p.contract_id=$1::uuid "
    "AND ($2='admin' OR c.buyer_id=$3::uuid OR c.seller_id=$3::uuid) "
    "ORDER BY p.created_at DESC LIMIT 50",
    [=](const orm::Result& r){
      Json::Value out; out["items"]=Json::arrayValue;
      for (auto& row: r) {
        Json::Value p;
        p["id"]=row["id"].as<std::string>();
        p["contract_id"]=row["contract_id"].as<std::string>();
        p["amount"]=row["amount"].as<double>();
        p["currency"]=row["currency"].as<std::string>();
        p["status"]=row["status"].as<std::string>();
        p["method"]=row["method"].as<std::string>();
        p["provider"]=row["provider"].as<std::string>();
        p["provider_payment_id"]=row["provider_payment_id"].isNull()?"":row["provider_payment_id"].as<std::string>();
        p["provider_ref"]=row["provider_ref"].isNull()?"":row["provider_ref"].as<std::string>();
        p["created_at"]=row["created_at"].as<std::string>();
        out["items"].append(p);
      }
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    contractId, role, uid
  );
}

// capturePayment endpoint should NOT be used in production public API when webhook is enabled.
// Keep it as "not implemented" to avoid accidental usage.
void PaymentsController::capturePayment(const HttpRequestPtr&,
                                        std::function<void(const HttpResponsePtr&)>&& cb,
                                        std::string) {
  cb(jsonErr("capture is handled by bank webhook", 409));
}
