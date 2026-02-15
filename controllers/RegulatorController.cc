#include "RegulatorController.h"
#include "../utils/rbac.h"
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}
static bool isRegulator(const std::string& role){
  return role=="regulator" || role=="admin";
}

void RegulatorController::dashboard(const HttpRequestPtr& req,
                                    std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isRegulator(role)) return cb(jsonErr("forbidden",403));
  auto role = req->attributes()->get<std::string>("role");
  if (!isRegulator(role)) return cb(jsonErr("forbidden", 403));

  auto db = app().getDbClient();
  db->execSqlAsync(
    "SELECT "
    " (SELECT count(*) FROM users) AS users_cnt, "
    " (SELECT count(*) FROM products) AS products_cnt, "
    " (SELECT count(*) FROM contracts) AS contracts_cnt, "
    " (SELECT count(*) FROM payments) AS payments_cnt, "
    " (SELECT count(*) FROM contracts WHERE status='completed') AS completed_cnt",
    [cb](const orm::Result& r){
      Json::Value out;
      out["users"]= (Json::Int64)r[0]["users_cnt"].as<long long>();
      out["products"]= (Json::Int64)r[0]["products_cnt"].as<long long>();
      out["contracts"]= (Json::Int64)r[0]["contracts_cnt"].as<long long>();
      out["payments"]= (Json::Int64)r[0]["payments_cnt"].as<long long>();
      out["completed_contracts"]= (Json::Int64)r[0]["completed_cnt"].as<long long>();
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); }
  );
}

void RegulatorController::contractsReport(const HttpRequestPtr& req,
                                          std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isRegulator(role)) return cb(jsonErr("forbidden",403));
  auto role = req->attributes()->get<std::string>("role");
  if (!isRegulator(role)) return cb(jsonErr("forbidden", 403));

  int limit = 200;
  try { if(!req->getParameter("limit").empty()) limit = std::stoi(req->getParameter("limit")); } catch(...) {}
  if (limit<1) limit=1; if(limit>500) limit=500;

  auto status = req->getParameter("status"); // optional

  auto db = app().getDbClient();
  if (!status.empty()){
    db->execSqlAsync(
      "SELECT c.id::text, c.status, c.qty::float8 AS qty, "
      "COALESCE(c.unit_price,0)::float8 AS unit_price, COALESCE(c.total_amount,0)::float8 AS total_amount, "
      "COALESCE(c.currency,'KZT') AS currency, "
      "c.product_id::text, c.buyer_id::text, c.seller_id::text, c.created_at::text "
      "FROM contracts c WHERE c.status=$1 ORDER BY c.created_at DESC LIMIT $2",
      [cb](const orm::Result& r){
        Json::Value out; out["items"]=Json::arrayValue;
        for (auto& row: r){
          Json::Value x;
          x["id"]=row["id"].as<std::string>();
          x["status"]=row["status"].as<std::string>();
          x["qty"]=row["qty"].as<double>();
          x["unit_price"]=row["unit_price"].as<double>();
          x["total_amount"]=row["total_amount"].as<double>();
          x["currency"]=row["currency"].as<std::string>();
          x["product_id"]=row["product_id"].as<std::string>();
          x["buyer_id"]=row["buyer_id"].as<std::string>();
          x["seller_id"]=row["seller_id"].as<std::string>();
          x["created_at"]=row["created_at"].as<std::string>();
          out["items"].append(x);
        }
        cb(HttpResponse::newHttpJsonResponse(out));
      },
      [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
      status, limit
    );
  } else {
    db->execSqlAsync(
      "SELECT c.id::text, c.status, c.qty::float8 AS qty, "
      "COALESCE(c.unit_price,0)::float8 AS unit_price, COALESCE(c.total_amount,0)::float8 AS total_amount, "
      "COALESCE(c.currency,'KZT') AS currency, "
      "c.product_id::text, c.buyer_id::text, c.seller_id::text, c.created_at::text "
      "FROM contracts c ORDER BY c.created_at DESC LIMIT $1",
      [cb](const orm::Result& r){
        Json::Value out; out["items"]=Json::arrayValue;
        for (auto& row: r){
          Json::Value x;
          x["id"]=row["id"].as<std::string>();
          x["status"]=row["status"].as<std::string>();
          x["qty"]=row["qty"].as<double>();
          x["unit_price"]=row["unit_price"].as<double>();
          x["total_amount"]=row["total_amount"].as<double>();
          x["currency"]=row["currency"].as<std::string>();
          x["product_id"]=row["product_id"].as<std::string>();
          x["buyer_id"]=row["buyer_id"].as<std::string>();
          x["seller_id"]=row["seller_id"].as<std::string>();
          x["created_at"]=row["created_at"].as<std::string>();
          out["items"].append(x);
        }
        cb(HttpResponse::newHttpJsonResponse(out));
      },
      [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
      limit
    );
  }
}

void RegulatorController::paymentsReport(const HttpRequestPtr& req,
                                         std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isRegulator(role)) return cb(jsonErr("forbidden",403));
  auto role = req->attributes()->get<std::string>("role");
  if (!isRegulator(role)) return cb(jsonErr("forbidden", 403));

  int limit = 200;
  try { if(!req->getParameter("limit").empty()) limit = std::stoi(req->getParameter("limit")); } catch(...) {}
  if (limit<1) limit=1; if(limit>500) limit=500;

  auto db = app().getDbClient();
  db->execSqlAsync(
    "SELECT p.id::text, p.contract_id::text, p.amount::float8 AS amount, p.currency, p.status, "
    "p.method, COALESCE(p.provider,'') AS provider, COALESCE(p.provider_ref,'') AS provider_ref, "
    "p.created_at::text "
    "FROM payments p ORDER BY p.created_at DESC LIMIT $1",
    [cb](const orm::Result& r){
      Json::Value out; out["items"]=Json::arrayValue;
      for (auto& row: r){
        Json::Value x;
        x["id"]=row["id"].as<std::string>();
        x["contract_id"]=row["contract_id"].as<std::string>();
        x["amount"]=row["amount"].as<double>();
        x["currency"]=row["currency"].as<std::string>();
        x["status"]=row["status"].as<std::string>();
        x["method"]=row["method"].as<std::string>();
        x["provider"]=row["provider"].as<std::string>();
        x["provider_ref"]=row["provider_ref"].as<std::string>();
        x["created_at"]=row["created_at"].as<std::string>();
        out["items"].append(x);
      }
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    limit
  );
}

void RegulatorController::stockReport(const HttpRequestPtr& req,
                                      std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isRegulator(role)) return cb(jsonErr("forbidden",403));
  auto role = req->attributes()->get<std::string>("role");
  if (!isRegulator(role)) return cb(jsonErr("forbidden", 403));

  int limit = 200;
  try { if(!req->getParameter("limit").empty()) limit = std::stoi(req->getParameter("limit")); } catch(...) {}
  if (limit<1) limit=1; if(limit>500) limit=500;

  auto db = app().getDbClient();
  db->execSqlAsync(
    "SELECT id::text, owner_id::text, title, crop_name, unit, "
    "stock::float8 AS stock, reserved::float8 AS reserved, "
    "(stock-reserved)::float8 AS available, status, created_at::text "
    "FROM products ORDER BY created_at DESC LIMIT $1",
    [cb](const orm::Result& r){
      Json::Value out; out["items"]=Json::arrayValue;
      for (auto& row: r){
        Json::Value x;
        x["id"]=row["id"].as<std::string>();
        x["owner_id"]=row["owner_id"].as<std::string>();
        x["title"]=row["title"].isNull()?"":row["title"].as<std::string>();
        x["crop_name"]=row["crop_name"].as<std::string>();
        x["unit"]=row["unit"].as<std::string>();
        x["stock"]=row["stock"].as<double>();
        x["reserved"]=row["reserved"].as<double>();
        x["available"]=row["available"].as<double>();
        x["status"]=row["status"].as<std::string>();
        x["created_at"]=row["created_at"].as<std::string>();
        out["items"].append(x);
      }
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    limit
  );
}
