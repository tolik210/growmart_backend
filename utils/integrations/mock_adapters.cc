#include "adapters.h"
#include <drogon/utils/Utilities.h>

class LogisticsMockAdapter : public ILogisticsAdapter {
public:
  LogisticsCreateResult createShipment(const Json::Value&) override {
    LogisticsCreateResult r; r.ok=true;
    r.provider_shipment_id="lm_" + drogon::utils::getUuid();
    r.meta["eta_days"]=2;
    return r;
  }
  Json::Value getShipmentStatus(const std::string& id) override {
    Json::Value j; j["provider_shipment_id"]=id; j["status"]="in_transit"; return j;
  }
};

class EsfMockAdapter : public IEsfAdapter {
public:
  EsfIssueResult issue(const Json::Value&) override {
    EsfIssueResult r; r.ok=true;
    r.provider_doc_id="esf_" + drogon::utils::getUuid();
    r.meta["issued_at"]="now";
    return r;
  }
  Json::Value getStatus(const std::string& id) override {
    Json::Value j; j["provider_doc_id"]=id; j["status"]="issued"; return j;
  }
};

class EcpMockAdapter : public IEcpAdapter {
public:
  EcpSignResult signFile(const std::string& filePath,const std::string& signerId,const Json::Value&) override {
    EcpSignResult r; r.ok=true;
    r.signature_base64="bW9ja19zaWduYXR1cmU=";
    r.signed_file_url=filePath;
    r.meta["signer"]=signerId;
    return r;
  }
};

ILogisticsAdapter* makeLogisticsAdapterMock(){ static LogisticsMockAdapter a; return &a; }
IEsfAdapter* makeEsfAdapterMock(){ static EsfMockAdapter a; return &a; }
IEcpAdapter* makeEcpAdapterMock(){ static EcpMockAdapter a; return &a; }
