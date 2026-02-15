#include "EcpController.h"
#include "../utils/rbac.h"
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}

void EcpController::signDocument(const HttpRequestPtr& req,
                                 std::function<void(const HttpResponsePtr&)>&& cb){
  std::string uid;  try{ uid=req->attributes()->get<std::string>("uid"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!(isBuyer(role)||isSeller(role)||role=="admin")) return cb(jsonErr("forbidden",403));

  auto body=req->getJsonObject();
  if(!body) return cb(jsonErr("bad json",400));

  std::string contractId = (*body).get("contract_id","").asString();
  std::string docId      = (*body).get("document_id","").asString();
  if(contractId.empty() || docId.empty()) return cb(jsonErr("contract_id/document_id required",400));

  auto db=app().getDbClient();
  auto tr=db->newTransaction();

  // проверка доступа: user должен быть buyer или seller этого контракта
  tr->execSqlAsync(
    "SELECT buyer_id::text, seller_id::text FROM contracts WHERE id=$1::uuid",
    [=](const orm::Result& r) mutable {
      if(r.empty()) return cb(jsonErr("contract not found",404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      if(uid!=buyer && uid!=seller && role!="admin") return cb(jsonErr("forbidden",403));

      // берем file_url документа
      tr->execSqlAsync(
        "SELECT file_url FROM contract_documents WHERE id=$1::uuid AND contract_id=$2::uuid",
        [=](const orm::Result& rr) mutable {
          if(rr.empty()) return cb(jsonErr("document not found",404));
          std::string fileUrl = rr[0]["file_url"].isNull()? "" : rr[0]["file_url"].as<std::string>();
          if(fileUrl.empty()) return cb(jsonErr("upload file first",400));

          // outbox
          tr->execSqlAsync(
            "INSERT INTO outbox_events(topic,payload) VALUES "
            "('ecp.sign', jsonb_build_object('contract_id',$1,'document_id',$2,'file_url',$3,'signer_id',$4))",
            [=](const orm::Result&){
              Json::Value out;
              out["ok"]=true;
              out["queued"]=true;
              cb(HttpResponse::newHttpJsonResponse(out));
            },
            [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(),500)); },
            contractId, docId, fileUrl, uid
          );
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(),500)); },
        docId, contractId
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(),500)); },
    contractId
  );
}
