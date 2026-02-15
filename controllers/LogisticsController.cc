#include "LogisticsController.h"
#include "../utils/rbac.h"
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}

static bool isPartnerLogistics(const std::string& role){
  return role=="logistic_partner" || role=="admin";
}

void LogisticsController::createShipment(const HttpRequestPtr& req,
                                        std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isPartnerLogistics(role)) return cb(jsonErr("only logistics partner/admin",403));

  auto body=req->getJsonObject();
  if(!body) return cb(jsonErr("bad json",400));

  std::string contractId = (*body).get("contract_id","").asString();
  std::string fromAddr   = (*body).get("from_address","").asString();
  std::string toAddr     = (*body).get("to_address","").asString();
  double weightKg        = (*body).get("weight_kg",0).asDouble();

  if(contractId.empty()) return cb(jsonErr("contract_id required",400));
  if(fromAddr.empty() || toAddr.empty()) return cb(jsonErr("from/to required",400));
  if(weightKg<=0) return cb(jsonErr("weight_kg required",400));

  auto db = app().getDbClient();
  auto tr = db->newTransaction();

  // контракт должен существовать
  tr->execSqlAsync(
    "SELECT id::text FROM contracts WHERE id=$1::uuid",
    [=](const orm::Result& r) mutable {
      if(r.empty()) return cb(jsonErr("contract not found",404));

      tr->execSqlAsync(
        "INSERT INTO shipments(contract_id,created_by,provider,status,from_address,to_address,weight_kg,meta) "
        "VALUES($1::uuid,$2::uuid,'logistics_mock','new',$3,$4,$5,'{}'::jsonb) "
        "RETURNING id::text",
        [=](const orm::Result& rr) mutable {
          std::string shipmentId = rr[0]["id"].as<std::string>();

          // outbox event
          tr->execSqlAsync(
            "INSERT INTO outbox_events(topic,payload) VALUES "
            "('logistics.shipment.create', jsonb_build_object('shipment_id',$1))",
            [=](const orm::Result&) mutable {
              Json::Value out;
              out["ok"]=true;
              out["shipment_id"]=shipmentId;
              out["status"]="new";
              cb(HttpResponse::newHttpJsonResponse(out));
            },
            [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(),500)); },
            shipmentId
          );
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(),500)); },
        contractId, uid, fromAddr, toAddr, weightKg
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(),500)); },
    contractId
  );
}

void LogisticsController::listShipments(const HttpRequestPtr& req,
                                       std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }

  auto contractId = req->getParameter("contract_id"); // optional
  auto db = app().getDbClient();

  std::string sql =
    "SELECT id::text, contract_id::text, provider, provider_shipment_id, status, "
    "from_address, to_address, weight_kg::float8, meta::text, created_at::text, updated_at::text "
    "FROM shipments ";

  if(!contractId.empty()) {
    sql += "WHERE contract_id=$1::uuid ";
  }
  sql += "ORDER BY created_at DESC LIMIT 100";

  auto ok = [=](const orm::Result& r){
    Json::Value out; out["items"]=Json::arrayValue;
    for(auto& row: r){
      Json::Value s;
      s["id"]=row["id"].as<std::string>();
      s["contract_id"]=row["contract_id"].as<std::string>();
      s["provider"]=row["provider"].as<std::string>();
      s["provider_shipment_id"]=row["provider_shipment_id"].isNull()?"":row["provider_shipment_id"].as<std::string>();
      s["status"]=row["status"].as<std::string>();
      s["from_address"]=row["from_address"].isNull()?"":row["from_address"].as<std::string>();
      s["to_address"]=row["to_address"].isNull()?"":row["to_address"].as<std::string>();
      s["weight_kg"]=row["weight_kg"].as<double>();
      s["meta"]=row["meta"].isNull()? Json::Value(Json::objectValue) : Json::Value(row["meta"].as<std::string>());
      s["created_at"]=row["created_at"].as<std::string>();
      s["updated_at"]=row["updated_at"].as<std::string>();
      out["items"].append(s);
    }
    cb(HttpResponse::newHttpJsonResponse(out));
  };
  auto err = [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(),500)); };

  // доступ: партнер видит все, остальные только свои/участники контракта (упростим)
  if(role=="logistic_partner" || role=="admin"){
    if(contractId.empty()) db->execSqlAsync(sql, ok, err);
    else db->execSqlAsync(sql, ok, err, contractId);
    return;
  }
  // иначе запретим
  cb(jsonErr("forbidden",403));
}
