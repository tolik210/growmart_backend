#include "EsfController.h"
#include <drogon/drogon.h>
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}

static bool isSellerLike(const std::string& role){
  // в MVP: продавец/фермер выпускает ЭСФ
  return role=="farmer" || role=="admin";
}

static bool isParticipant(const std::string& uid, const std::string& buyer, const std::string& seller){
  return uid==buyer || uid==seller;
}

void EsfController::createDraft(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId){
  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isSellerLike(role)) return cb(jsonErr("only seller/farmer can create ESF",403));

  Json::Value payload = Json::objectValue;
  if (auto body = req->getJsonObject()) {
    payload = (*body).get("payload", Json::objectValue);
  }

  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT buyer_id::text, seller_id::text FROM contracts WHERE id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if(r.empty()) return cb(jsonErr("contract not found",404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      if(!isParticipant(uid,buyer,seller)) return cb(jsonErr("forbidden",403));
      if(uid!=seller && role!="admin") return cb(jsonErr("only contract seller can create ESF",403));

      Json::StreamWriterBuilder wb;
      std::string payloadText = Json::writeString(wb, payload);

      db->execSqlAsync(
        "INSERT INTO esf_documents(contract_id,status,payload,created_by) "
        "VALUES($1::uuid,'draft',$2::jsonb,$3::uuid) RETURNING id::text",
        [cb](const drogon::orm::Result& rr){
          Json::Value out;
          out["esf_id"]=rr[0]["id"].as<std::string>();
          out["status"]="draft";
          cb(HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(e.base().what(),500));
        },
        contractId, payloadText, uid
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(e.base().what(),500));
    },
    contractId
  );
}

void EsfController::sendEsf(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, std::string contractId, std::string esfId){
  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isSellerLike(role)) return cb(jsonErr("only seller/farmer can send ESF",403));

  auto db = drogon::app().getDbClient();
  auto tr = db->newTransaction();

  tr->execSqlAsync(
    "SELECT e.status, c.buyer_id::text, c.seller_id::text, c.status AS contract_status "
    "FROM esf_documents e JOIN contracts c ON c.id=e.contract_id "
    "WHERE e.id=$1::uuid AND e.contract_id=$2::uuid FOR UPDATE",
    [=](const drogon::orm::Result& r) mutable {
      if(r.empty()) return cb(jsonErr("esf not found",404));
      std::string st=r[0]["status"].as<std::string>();
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      std::string cst=r[0]["contract_status"].as<std::string>();

      if(!isParticipant(uid,buyer,seller)) return cb(jsonErr("forbidden",403));
      if(uid!=seller && role!="admin") return cb(jsonErr("only contract seller can send ESF",403));
      if(st!="draft" && st!="sent") return cb(jsonErr("wrong esf status",400));

      // по правилам: ESF можно выпускать после delivered
      if(cst!="delivered" && role!="admin") return cb(jsonErr("contract must be delivered before ESF",400));

      // 1) mark ESF sent
      tr->execSqlAsync(
        "UPDATE esf_documents SET status='sent', updated_at=now() WHERE id=$1::uuid",
        [=](const drogon::orm::Result&) mutable {

          // 2) outbox -> issue
          tr->execSqlAsync(
            "INSERT INTO outbox_events(topic,payload) VALUES('esf.issue', jsonb_build_object('esf_id',$1))",
            [=](const drogon::orm::Result&) mutable {

              // 3) contract: delivered -> completed
              tr->execSqlAsync(
                "UPDATE contracts SET status='completed', completed_at=now() "
                "WHERE id=$1::uuid AND status='delivered'",
                [=](const drogon::orm::Result&) mutable {
                  Json::Value out; out["ok"]=true; out["status"]="sent"; out["esf_id"]=esfId; out["contract_status"]="completed";
                  cb(HttpResponse::newHttpJsonResponse(out));
                },
                [cb](const drogon::orm::DrogonDbException& e){
                  cb(jsonErr(e.base().what(),500));
                },
                contractId
              );
            },
            [cb](const drogon::orm::DrogonDbException& e){
              cb(jsonErr(e.base().what(),500));
            },
            esfId
          );
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(e.base().what(),500));
        },
        esfId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(e.base().what(),500));
    },
    esfId, contractId
  );
}
