#include "ShipmentsController.h"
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

void ShipmentsController::createShipment(const HttpRequestPtr& req,
  std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId){

  std::string uid, role;
  try { uid=req->attributes()->get<std::string>("uid"); } catch(...) { return cb(jsonErr("unauthorized",401)); }
  try { role=req->attributes()->get<std::string>("role"); } catch(...) { role=""; }
  if(!isBuyerRole(role)) return cb(jsonErr("only buyer can create shipment",403));

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "SELECT buyer_id::text, status FROM contracts WHERE id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if(r.empty()) return cb(jsonErr("contract not found",404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      if(role!="admin" && uid!=buyer) return cb(jsonErr("forbidden",403));

      std::string st=r[0]["status"].as<std::string>();
      if(st!="active") return cb(jsonErr("contract must be active before shipment",400));

      db->execSqlAsync(
        "INSERT INTO shipments(contract_id,status) VALUES($1::uuid,'created') RETURNING id::text",
        [cb](const drogon::orm::Result& rr){
          Json::Value out; out["shipment_id"]=rr[0]["id"].as<std::string>(); out["status"]="created";
          cb(HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(),500));
        },
        contractId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(),500));
    },
    contractId
  );
}

void ShipmentsController::deliverShipment(const HttpRequestPtr& req,
  std::function<void(const HttpResponsePtr&)>&& cb, std::string shipmentId){

  std::string uid, role;
  try { uid=req->attributes()->get<std::string>("uid"); } catch(...) { return cb(jsonErr("unauthorized",401)); }
  try { role=req->attributes()->get<std::string>("role"); } catch(...) { role=""; }
  if(!isBuyerRole(role)) return cb(jsonErr("only buyer can deliver shipment",403));

  auto db = drogon::app().getDbClient();
  auto tr = db->newTransaction();

  tr->execSqlAsync(
    "SELECT s.status, s.contract_id::text AS contract_id, c.buyer_id::text, c.status AS contract_status "
    "FROM shipments s JOIN contracts c ON c.id=s.contract_id "
    "WHERE s.id=$1::uuid FOR UPDATE",
    [=](const drogon::orm::Result& r) mutable {
      if(r.empty()) return cb(jsonErr("shipment not found",404));

      std::string buyer=r[0]["buyer_id"].as<std::string>();
      if(role!="admin" && uid!=buyer) return cb(jsonErr("forbidden",403));

      std::string sst=r[0]["status"].as<std::string>();
      std::string cid=r[0]["contract_id"].as<std::string>();
      std::string cst=r[0]["contract_status"].as<std::string>();

      if(sst!="created") return cb(jsonErr("shipment wrong status",400));
      if(cst!="active") return cb(jsonErr("contract must be active",400));

      tr->execSqlAsync(
        "UPDATE shipments SET status='delivered', delivered_at=now() WHERE id=$1::uuid",
        [=](const drogon::orm::Result&) mutable {
          tr->execSqlAsync(
            "UPDATE contracts SET status='delivered', delivered_at=now() WHERE id=$1::uuid AND status='active'",
            [=](const drogon::orm::Result&){
              Json::Value out; out["ok"]=true; out["shipment_id"]=shipmentId; out["contract_id"]=cid; out["contract_status"]="delivered";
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
        shipmentId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(),500));
    },
    shipmentId
  );
}
