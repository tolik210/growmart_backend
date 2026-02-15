#include "PartnerController.h"
#include <drogon/drogon.h>
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}

static bool isLogisticsPartner(const std::string& role){
  return role=="logistic_partner" || role=="admin";
}

void PartnerController::listShipments(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb){
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isLogisticsPartner(role)) return cb(jsonErr("forbidden",403));

  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT id::text, contract_id::text, status, provider, provider_shipment_id, meta::text, created_at::text, updated_at::text "
    "FROM shipments ORDER BY created_at DESC LIMIT 200",
    [cb](const drogon::orm::Result& r){
      Json::Value out; out["items"]=Json::arrayValue;
      for(auto& row: r){
        Json::Value s;
        s["id"]=row["id"].as<std::string>();
        s["contract_id"]=row["contract_id"].as<std::string>();
        s["status"]=row["status"].as<std::string>();
        s["provider"]=row["provider"].isNull()?"":row["provider"].as<std::string>();
        s["provider_shipment_id"]=row["provider_shipment_id"].isNull()?"":row["provider_shipment_id"].as<std::string>();
        s["meta"]=row["meta"].isNull()? "{}" : row["meta"].as<std::string>();
        s["created_at"]=row["created_at"].as<std::string>();
        s["updated_at"]=row["updated_at"].as<std::string>();
        out["items"].append(s);
      }
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(e.base().what(),500));
    }
  );
}

void PartnerController::createShipment(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb){
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isLogisticsPartner(role)) return cb(jsonErr("forbidden",403));

  std::string uid; try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }

  auto body = req->getJsonObject();
  if(!body) return cb(jsonErr("bad json",400));

  std::string contractId = (*body).get("contract_id","").asString();
  if(contractId.empty()) return cb(jsonErr("contract_id required",400));

  auto db = drogon::app().getDbClient();
  auto tr = db->newTransaction();

  // 1) создаем shipment draft
  tr->execSqlAsync(
    "INSERT INTO shipments(contract_id,status,created_by) VALUES($1::uuid,'draft',$2::uuid) RETURNING id::text",
    [=](const drogon::orm::Result& r) mutable {
      std::string shipmentId = r[0]["id"].as<std::string>();

      // 2) outbox: logistics.create
      tr->execSqlAsync(
        "INSERT INTO outbox_events(topic,payload) VALUES('logistics.create', jsonb_build_object('shipment_id',$1))",
        [cb, shipmentId](const drogon::orm::Result&){
          Json::Value out;
          out["shipment_id"]=shipmentId;
          out["status"]="draft";
          cb(HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(e.base().what(),500));
        },
        shipmentId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(e.base().what(),500));
    },
    contractId, uid
  );
}

void PartnerController::updateShipmentStatus(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string shipmentId){
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isLogisticsPartner(role)) return cb(jsonErr("forbidden",403));

  auto body = req->getJsonObject();
  if(!body) return cb(jsonErr("bad json",400));
  std::string status = (*body).get("status","").asString();
  if(status.empty()) return cb(jsonErr("status required",400));

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "UPDATE shipments SET status=$2, updated_at=now() WHERE id=$1::uuid",
    [cb](const drogon::orm::Result& r){
      if(r.affectedRows()!=1) return cb(jsonErr("not found",404));
      Json::Value out; out["ok"]=true;
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(e.base().what(),500));
    },
    shipmentId, status
  );
}
