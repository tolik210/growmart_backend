#pragma once
#include <string>
#include <json/json.h>

struct LogisticsCreateResult { bool ok=false; std::string provider_shipment_id; Json::Value meta; std::string error; };
struct EsfIssueResult { bool ok=false; std::string provider_doc_id; Json::Value meta; std::string error; };
struct EcpSignResult { bool ok=false; std::string signature_base64; std::string signed_file_url; Json::Value meta; std::string error; };

class ILogisticsAdapter { public: virtual ~ILogisticsAdapter()=default; virtual LogisticsCreateResult createShipment(const Json::Value& req)=0; virtual Json::Value getShipmentStatus(const std::string& providerShipmentId)=0; };
class IEsfAdapter { public: virtual ~IEsfAdapter()=default; virtual EsfIssueResult issue(const Json::Value& payload)=0; virtual Json::Value getStatus(const std::string& providerDocId)=0; };
class IEcpAdapter { public: virtual ~IEcpAdapter()=default; virtual EcpSignResult signFile(const std::string& filePath,const std::string& signerId,const Json::Value& meta)=0; };

ILogisticsAdapter* makeLogisticsAdapterMock();
IEsfAdapter* makeEsfAdapterMock();
IEcpAdapter* makeEcpAdapterMock();
