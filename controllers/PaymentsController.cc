#include "PaymentsController.h"
#include <drogon/drogon.h>
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}

static bool isBuyerRole(const std::string& role){
  return role=="buyer_b2b" || role=="buyer_c2b" || role=="admin";
}

void PaymentsController::initPayment(const HttpRequestPtr& req,
  std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId){

  std::string uid, role;
  try { uid=req->attributes()->get<std::string>("uid"); } catch(...) { return cb(jsonErr("unauthorized",401)); }
  try { role=req->attributes()->get<std::string>("role"); } catch(...) { role=""; }
  if(!isBuyerRole(role)) return cb(jsonErr("only buyer can init payment",403));

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "SELECT buyer_id::text, seller_id::text, status, total_amount::float8 AS total_amount, COALESCE(currency,'KZT') AS currency "
    "FROM contracts WHERE id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if(r.empty()) return cb(jsonErr("contract not found",404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      if(role!="admin" && uid!=buyer) return cb(jsonErr("forbidden",403));

      std::string st=r[0]["status"].as<std::string>();
      if(st!="signed") return cb(jsonErr("contract must be signed before payment",400));

      double amount = r[0]["total_amount"].isNull()?0.0:r[0]["total_amount"].as<double>();
      std::string currency = r[0]["currency"].as<std::string>();

      db->execSqlAsync(
        "INSERT INTO payments(contract_id,status,amount,currency) VALUES($1::uuid,'init',$2,$3) RETURNING id::text",
        [=](const drogon::orm::Result& rr){
          Json::Value out;
          out["payment_id"]=rr[0]["id"].as<std::string>();
          out["status"]="init";
          out["amount"]=amount;
          out["currency"]=currency;
          cb(HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(),500));
        },
        contractId, amount, currency
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(),500));
    },
    contractId
  );
}

void PaymentsController::capturePayment(const HttpRequestPtr& req,
  std::function<void(const HttpResponsePtr&)>&& cb, std::string paymentId){

  std::string uid, role;
  try { uid=req->attributes()->get<std::string>("uid"); } catch(...) { return cb(jsonErr("unauthorized",401)); }
  try { role=req->attributes()->get<std::string>("role"); } catch(...) { role=""; }
  if(!isBuyerRole(role)) return cb(jsonErr("only buyer can capture payment",403));

  auto db = drogon::app().getDbClient();
  auto tr = db->newTransaction();

  tr->execSqlAsync(
    "SELECT p.status, p.contract_id::text AS contract_id, c.buyer_id::text, c.status AS contract_status "
    "FROM payments p JOIN contracts c ON c.id=p.contract_id "
    "WHERE p.id=$1::uuid FOR UPDATE",
    [=](const drogon::orm::Result& r) mutable {
      if(r.empty()) return cb(jsonErr("payment not found",404));

      std::string buyer=r[0]["buyer_id"].as<std::string>();
      if(role!="admin" && uid!=buyer) return cb(jsonErr("forbidden",403));

      std::string pst=r[0]["status"].as<std::string>();
      std::string cid=r[0]["contract_id"].as<std::string>();
      std::string cst=r[0]["contract_status"].as<std::string>();

      if(pst!="init") return cb(jsonErr("payment wrong status",400));
      if(cst!="signed") return cb(jsonErr("contract must be signed",400));

      tr->execSqlAsync(
        "UPDATE payments SET status='captured', captured_at=now() WHERE id=$1::uuid",
        [=](const drogon::orm::Result&) mutable {
          tr->execSqlAsync(
            "UPDATE contracts SET status='active', paid_at=now() WHERE id=$1::uuid AND status='signed'",
            [=](const drogon::orm::Result&){
              Json::Value out; out["ok"]=true; out["payment_id"]=paymentId; out["contract_id"]=cid; out["contract_status"]="active";
              cb(HttpResponse::newHttpJsonResponse(out));
            },
            [cb](const drogon::orm::DrogonDbException& e){
              cb(jsonErr(std::string("db error: ")+e.base().what(),500));
            },
            cid
          );
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(),500));
        },
        paymentId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(),500));
    },
    paymentId
  );
}
