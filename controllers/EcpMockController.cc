#include "EcpMockController.h"
#include <json/json.h>
#include <openssl/evp.h>
#include <ctime>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = drogon::HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((drogon::HttpStatusCode)c);
  return r;
}

// base64 decode (URL-safe не нужен, т.к. фронт шлёт обычный btoa)
static bool b64decode(const std::string& in, std::string& out){
  if (in.empty()) return false;

  // EVP_DecodeBlock требует длину кратную 4, btoa делает это ок
  std::string tmp = in;
  // допустим пропуски/переводы строк
  tmp.erase(std::remove(tmp.begin(), tmp.end(), '\n'), tmp.end());
  tmp.erase(std::remove(tmp.begin(), tmp.end(), '\r'), tmp.end());
  tmp.erase(std::remove(tmp.begin(), tmp.end(), ' '), tmp.end());

  std::string buf;
  buf.resize((tmp.size() * 3) / 4 + 4);

  int len = EVP_DecodeBlock(
    reinterpret_cast<unsigned char*>(&buf[0]),
    reinterpret_cast<const unsigned char*>(tmp.data()),
    (int)tmp.size()
  );
  if (len < 0) return false;

  // EVP_DecodeBlock может добавить нули из-за '=' padding — подчистим
  while (len > 0 && buf[len-1] == '\0') len--;
  buf.resize((size_t)len);
  out = std::move(buf);
  return true;
}

void EcpMockController::verify(const drogon::HttpRequestPtr& req,
                               std::function<void(const drogon::HttpResponsePtr&)>&& cb) {
  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string sigB64 = (*body).get("signature_base64","").asString();
  if (sigB64.empty()) return cb(jsonErr("signature_base64 required", 400));

  Json::Value out;
  out["provider"] = "ecp_mock";
  out["valid"] = false;

  // 1) base64 decode
  std::string decoded;
  if (!b64decode(sigB64, decoded)) {
    out["reason"] = "signature_base64 decode failed";
    return cb(drogon::HttpResponse::newHttpJsonResponse(out));
  }

  // 2) parsed JSON
  Json::Value sig;
  Json::CharReaderBuilder rb;
  std::string errs;
  std::istringstream iss(decoded);
  if (!Json::parseFromStream(rb, iss, &sig, &errs)) {
    out["reason"] = "decoded signature is not json";
    return cb(drogon::HttpResponse::newHttpJsonResponse(out));
  }

  // 3) minimal fields
  if (!sig.isMember("ts") || !sig["ts"].isNumeric()) {
    out["reason"] = "missing ts";
    return cb(drogon::HttpResponse::newHttpJsonResponse(out));
  }
  if (!sig.isMember("payload")) {
    out["reason"] = "missing payload";
    return cb(drogon::HttpResponse::newHttpJsonResponse(out));
  }

  // 4) timestamp window check (например ±10 минут)
  const long long ts = sig["ts"].asLargestInt();
  const long long now = (long long)std::time(nullptr) * 1000LL;
  const long long drift = llabs(now - ts);
  if (drift > 10LL * 60LL * 1000LL) { // 10 min
    out["reason"] = "ts out of window";
    return cb(drogon::HttpResponse::newHttpJsonResponse(out));
  }

  // OPTIONAL: можешь сверять contract_id, если payload содержит его
  // if (sig["payload"].isObject() && sig["payload"].isMember("contract_id")) { ... }

  out["valid"] = true;
  out["reason"] = "ok";

  // subject/iin_bin берём из payload (если есть) иначе дефолт
  if ((*body).isMember("payload") && (*body)["payload"].isObject()) {
    out["subject"] = (*body)["payload"].get("signer_subject", "CN=Mock User").asString();
    out["iin_bin"]  = (*body)["payload"].get("signer_iin_bin", "990101300044").asString();
  } else {
    out["subject"] = "CN=Mock User";
    out["iin_bin"] = "990101300044";
  }

  cb(drogon::HttpResponse::newHttpJsonResponse(out));
}
