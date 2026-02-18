#include "ContractsSignController.h"
#include <drogon/drogon.h>
#include <drogon/HttpClient.h>
#include <json/json.h>
#include <openssl/sha.h>
#include <sstream>
#include <iomanip>

static drogon::HttpResponsePtr jsonErr(const std::string& msg, int code) {
  Json::Value j; j["error"]=msg;
  auto r = drogon::HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((drogon::HttpStatusCode)code);
  return r;
}

static bool isParticipant(const std::string& uid, const std::string& buyer, const std::string& seller) {
  return uid==buyer || uid==seller;
}

static std::string sha256Hex(const std::string& s){
  unsigned char hash[SHA256_DIGEST_LENGTH];
  SHA256((const unsigned char*)s.data(), s.size(), hash);
  std::ostringstream oss;
  for (int i=0;i<SHA256_DIGEST_LENGTH;i++)
    oss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
  return oss.str();
}

// стабильный канонический payload
static std::string makePayload(const drogon::orm::Row& r){
  std::ostringstream o;
  o << "contract_id=" << r["id"].as<std::string>() << "\n";
  o << "buyer_id=" << r["buyer_id"].as<std::string>() << "\n";
  o << "seller_id=" << r["seller_id"].as<std::string>() << "\n";
  o << "product_id=" << r["product_id"].as<std::string>() << "\n";
  o << "qty=" << r["qty"].as<double>() << "\n";
  o << "unit_price=" << (r["unit_price"].isNull()?0.0:r["unit_price"].as<double>()) << "\n";
  o << "total_amount=" << (r["total_amount"].isNull()?0.0:r["total_amount"].as<double>()) << "\n";
  o << "currency=" << (r["currency"].isNull()?"KZT":r["currency"].as<std::string>()) << "\n";
  o << "created_at=" << r["created_at"].as<std::string>() << "\n";
  return o.str();
}

// --- EDS verify adapter (calls local integration service) ---
static void callEdsVerifyAsync(const std::string& payload,
                               const std::string& cmsB64,
                               std::function<void(bool ok, Json::Value resp)> done) {
  auto client = drogon::HttpClient::newHttpClient("http://127.0.0.1:8091");

  Json::Value j;
  j["payload"] = payload;
  j["cms_base64"] = cmsB64;
  j["checkOcsp"] = true;
  j["checkCrl"] = true;

  auto req = drogon::HttpRequest::newHttpJsonRequest(j);
  req->setMethod(drogon::Post);
  req->setPath("/verify");

  client->sendRequest(req, [done](drogon::ReqResult r, const drogon::HttpResponsePtr& resp){
    if (r != drogon::ReqResult::Ok || !resp) {
      Json::Value x; x["valid"]=false; x["reason"]="eds-verify unreachable";
      return done(false, x);
    }
    auto json = resp->getJsonObject();
    if (!json) {
      Json::Value x; x["valid"]=false; x["reason"]="eds-verify bad json";
      return done(false, x);
    }
    done(true, *json);
  });
}

void ContractsSignController::getSigningPayload(const HttpRequestPtr& req,
                                               std::function<void(const HttpResponsePtr&)>&& cb,
                                               std::string contractId) {
  std::string uid;
  try {
    uid = req->attributes()->get<std::string>("uid");
  } catch (...) {
    return cb(jsonErr("unauthorized", 401));
  }

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "SELECT c.id::text, c.product_id::text, c.buyer_id::text, c.seller_id::text, "
    "c.qty::float8 AS qty, c.created_at::text, c.status, "
    "c.unit_price::float8 AS unit_price, c.total_amount::float8 AS total_amount, c.currency "
    "FROM contracts c WHERE c.id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("not found", 404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));

      std::string payload = makePayload(r[0]);
      Json::Value out;
      out["payload"]=payload;
      out["payload_sha256"]=sha256Hex(payload);
      cb(drogon::HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    contractId
  );
}

void ContractsSignController::postSignature(const HttpRequestPtr& req,
                                            std::function<void(const HttpResponsePtr&)>&& cb,
                                            std::string contractId) {
  std::string uid;
  try {
    uid = req->attributes()->get<std::string>("uid");
  } catch (...) {
    return cb(jsonErr("unauthorized", 401));
  }

  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string sigB64  = (*body).get("signature_base64","").asString();
  std::string certB64 = (*body).get("cert_base64","").asString();   // optional
  if (sigB64.empty()) return cb(jsonErr("signature_base64 required", 400));

  auto db = drogon::app().getDbClient();

  // читаем контракт (участник/роль)
  db->execSqlAsync(
    "SELECT c.id::text, c.product_id::text, c.buyer_id::text, c.seller_id::text, "
    "c.qty::float8 AS qty, c.created_at::text, c.status, "
    "c.unit_price::float8 AS unit_price, c.total_amount::float8 AS total_amount, c.currency "
    "FROM contracts c WHERE c.id=$1::uuid",
    [=](const drogon::orm::Result& r) mutable {
      if (r.empty()) return cb(jsonErr("not found", 404));

      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));

      std::string signerRole = (uid==buyer) ? "buyer" : "seller";
      std::string payload = makePayload(r[0]);

      // 1) VERIFY строго: если невалидно/недоступно — НЕ сохраняем
      callEdsVerifyAsync(payload, sigB64, [=](bool ok, Json::Value vresp) mutable {
        if (!ok) {
          return cb(jsonErr(vresp.get("reason","verify error").asString(), 502));
        }
        if (!vresp.get("valid", false).asBool()) {
          return cb(jsonErr(vresp.get("reason","signature invalid").asString(), 400));
        }

        // 2) достаём iin/bin/subject
        std::string iin = vresp.get("iin","").asString();
        std::string bin = vresp.get("bin","").asString();
        std::string dn  = vresp.get("dn","").asString();
        std::string cn  = vresp.get("commonName","").asString();
        std::string org = vresp.get("organization","").asString();

        std::string subject = !dn.empty() ? dn : (!cn.empty() ? cn : org);
        std::string iinBin = !iin.empty() ? iin : bin;

        // ВАЖНО: подпись + проставление signed_at + перевод status делаем транзакционно
        auto tr = drogon::app().getDbClient()->newTransaction();

        // 3) сохраняем verified=true
        tr->execSqlAsync(
          "INSERT INTO contract_signatures(contract_id, signer_user_id, signer_role, algo, signature_base64, cert_base64, subject, iin_bin, verified) "
          "VALUES($1::uuid,$2::uuid,$3,'CMS',$4, NULLIF($5,''), NULLIF($6,''), NULLIF($7,''), true) "
          "ON CONFLICT(contract_id, signer_user_id, signer_role) "
          "DO UPDATE SET signature_base64=EXCLUDED.signature_base64, cert_base64=EXCLUDED.cert_base64, "
          "subject=EXCLUDED.subject, iin_bin=EXCLUDED.iin_bin, verified=true "
          "RETURNING id::text",
          [=](const drogon::orm::Result& rr) mutable {

            // 4) ставим timestamp подписания в contracts
            std::string col = (signerRole=="buyer") ? "signed_by_buyer_at" : "signed_by_seller_at";
            tr->execSqlAsync(
              ("UPDATE contracts SET "+col+"=now() WHERE id=$1::uuid").c_str(),
              [=](const drogon::orm::Result&) mutable {

                // 5) переводим status в signed ТОЛЬКО если есть обе подписи
                // (и только из draft; если уже active/delivered — не трогаем)
                tr->execSqlAsync(
                  "UPDATE contracts "
                  "SET status='signed' "
                  "WHERE id=$1::uuid "
                  "  AND status='draft' "
                  "  AND signed_by_buyer_at IS NOT NULL "
                  "  AND signed_by_seller_at IS NOT NULL "
                  "RETURNING status",
                  [=](const drogon::orm::Result& rs) mutable {
                    std::string newStatus = rs.empty() ? "" : rs[0]["status"].as<std::string>();

                    Json::Value out;
                    out["ok"]=true;
                    out["signature_id"]=rr[0]["id"].as<std::string>();
                    out["signer_role"]=signerRole;
                    out["verified"]=true;
                    out["iin_bin"]=iinBin;
                    out["subject"]=subject;
                    if (!newStatus.empty()) out["contract_status"]=newStatus; // signed
                    cb(drogon::HttpResponse::newHttpJsonResponse(out));
                  },
                  [cb](const drogon::orm::DrogonDbException& e){
                    cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
                  },
                  contractId
                );
              },
              [cb](const drogon::orm::DrogonDbException& e){
                cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
              },
              contractId
            );
          },
          [cb](const drogon::orm::DrogonDbException& e){
            cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
          },
          contractId, uid, signerRole, sigB64, certB64, subject, iinBin
        );
      });
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    contractId
  );
}

void ContractsSignController::listSignatures(const HttpRequestPtr& req,
                                             std::function<void(const HttpResponsePtr&)>&& cb,
                                             std::string contractId) {
  std::string uid;
  try {
    uid = req->attributes()->get<std::string>("uid");
  } catch (...) {
    return cb(jsonErr("unauthorized", 401));
  }

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "SELECT buyer_id::text, seller_id::text FROM contracts WHERE id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("not found", 404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));

      db->execSqlAsync(
        "SELECT id::text, signer_user_id::text, signer_role, verified, created_at::text, subject, iin_bin "
        "FROM contract_signatures WHERE contract_id=$1::uuid ORDER BY created_at ASC",
        [cb](const drogon::orm::Result& rr){
          Json::Value out; out["items"]=Json::arrayValue;
          for (auto& row: rr){
            Json::Value x;
            x["id"]=row["id"].as<std::string>();
            x["signer_user_id"]=row["signer_user_id"].as<std::string>();
            x["signer_role"]=row["signer_role"].as<std::string>();
            x["verified"]=row["verified"].as<bool>();
            x["created_at"]=row["created_at"].as<std::string>();
            x["subject"]=row["subject"].isNull()?"":row["subject"].as<std::string>();
            x["iin_bin"]=row["iin_bin"].isNull()?"":row["iin_bin"].as<std::string>();
            out["items"].append(x);
          }
          cb(drogon::HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        contractId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    contractId
  );
}
