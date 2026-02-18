#include "ContractsController.h"
#include <drogon/drogon.h>
#include <json/json.h>

static drogon::HttpResponsePtr jsonErr(const std::string& msg, int code) {
  Json::Value j; j["error"] = msg;
  auto r = drogon::HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((drogon::HttpStatusCode)code);
  return r;
}

static bool isBuyerRole(const std::string& role) {
  return role == "buyer_b2b" || role == "buyer_c2b";
}

static Json::Value rowToContractJson(const drogon::orm::Row& r) {
  Json::Value c;
  c["id"] = r["id"].as<std::string>();
  c["product_id"] = r["product_id"].as<std::string>();
  c["buyer_id"] = r["buyer_id"].as<std::string>();
  c["seller_id"] = r["seller_id"].as<std::string>();
  c["qty"] = r["qty"].as<double>();
  c["status"] = r["status"].as<std::string>();
  c["created_at"] = r["created_at"].as<std::string>();

  c["unit_price"] = r["unit_price"].isNull() ? 0.0 : r["unit_price"].as<double>();
  c["total_amount"] = r["total_amount"].isNull() ? 0.0 : r["total_amount"].as<double>();
  c["currency"] = r["currency"].isNull() ? "KZT" : r["currency"].as<std::string>();

  // если колонки есть — отдадим (если нет, drogon вернёт isNull=true)
  c["signed_by_buyer_at"]  = r["signed_by_buyer_at"].isNull()  ? "" : r["signed_by_buyer_at"].as<std::string>();
  c["signed_by_seller_at"] = r["signed_by_seller_at"].isNull() ? "" : r["signed_by_seller_at"].as<std::string>();

  return c;
}

void ContractsController::myContracts(const HttpRequestPtr& req,
                                      std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string uid, role;
  try { uid = req->attributes()->get<std::string>("uid"); }
  catch (...) { return cb(jsonErr("unauthorized", 401)); }

  try { role = req->attributes()->get<std::string>("role"); }
  catch (...) { role = ""; }

  // admin видит всё (можно ограничить позже)
  bool admin = (role == "admin");

  std::string sql =
    "SELECT c.id::text, c.product_id::text, c.buyer_id::text, c.seller_id::text, "
    "c.qty::float8 AS qty, c.created_at::text, c.status, "
    "c.unit_price::float8 AS unit_price, c.total_amount::float8 AS total_amount, c.currency, "
    "COALESCE(c.signed_by_buyer_at::text,'') AS signed_by_buyer_at, "
    "COALESCE(c.signed_by_seller_at::text,'') AS signed_by_seller_at "
    "FROM contracts c ";

  if (!admin) {
    if (role == "farmer") {
      sql += "WHERE c.seller_id=$1::uuid ";
    } else if (isBuyerRole(role)) {
      sql += "WHERE c.buyer_id=$1::uuid ";
    } else if (role == "regulator" || role.rfind("partner_", 0) == 0) {
      // регулятор/партнёр: пока запретим (или можно дать read-only позже)
      return cb(jsonErr("forbidden", 403));
    } else {
      return cb(jsonErr("role invalid", 403));
    }
  }

  sql += "ORDER BY c.created_at DESC LIMIT 200";

  auto db = drogon::app().getDbClient();
  if (admin) {
    db->execSqlAsync(
      sql,
      [cb](const drogon::orm::Result& r) {
        Json::Value out; out["items"] = Json::arrayValue;
        for (auto& row : r) out["items"].append(rowToContractJson(row));
        cb(drogon::HttpResponse::newHttpJsonResponse(out));
      },
      [cb](const drogon::orm::DrogonDbException& e) {
        cb(jsonErr(std::string("db error: ") + e.base().what(), 500));
      }
    );
  } else {
    db->execSqlAsync(
      sql,
      [cb](const drogon::orm::Result& r) {
        Json::Value out; out["items"] = Json::arrayValue;
        for (auto& row : r) out["items"].append(rowToContractJson(row));
        cb(drogon::HttpResponse::newHttpJsonResponse(out));
      },
      [cb](const drogon::orm::DrogonDbException& e) {
        cb(jsonErr(std::string("db error: ") + e.base().what(), 500));
      },
      uid
    );
  }
}

void ContractsController::getOne(const HttpRequestPtr& req,
                                 std::function<void(const HttpResponsePtr&)>&& cb,
                                 std::string contractId) {
  std::string uid, role;
  try { uid = req->attributes()->get<std::string>("uid"); }
  catch (...) { return cb(jsonErr("unauthorized", 401)); }

  try { role = req->attributes()->get<std::string>("role"); }
  catch (...) { role = ""; }

  bool admin = (role == "admin");

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "SELECT c.id::text, c.product_id::text, c.buyer_id::text, c.seller_id::text, "
    "c.qty::float8 AS qty, c.created_at::text, c.status, "
    "c.unit_price::float8 AS unit_price, c.total_amount::float8 AS total_amount, c.currency, "
    "COALESCE(c.signed_by_buyer_at::text,'') AS signed_by_buyer_at, "
    "COALESCE(c.signed_by_seller_at::text,'') AS signed_by_seller_at "
    "FROM contracts c WHERE c.id=$1::uuid",
    [=](const drogon::orm::Result& r) {
      if (r.empty()) return cb(jsonErr("not found", 404));

      std::string buyer = r[0]["buyer_id"].as<std::string>();
      std::string seller = r[0]["seller_id"].as<std::string>();

      if (!admin) {
        if (role == "farmer" && uid != seller) return cb(jsonErr("forbidden", 403));
        if (isBuyerRole(role) && uid != buyer) return cb(jsonErr("forbidden", 403));
        if (role == "regulator" || role.rfind("partner_", 0) == 0) return cb(jsonErr("forbidden", 403));
      }

      cb(drogon::HttpResponse::newHttpJsonResponse(rowToContractJson(r[0])));
    },
    [cb](const drogon::orm::DrogonDbException& e) {
      cb(jsonErr(std::string("db error: ") + e.base().what(), 500));
    },
    contractId
  );
}
