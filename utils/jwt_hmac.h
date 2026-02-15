#pragma once
#include <string>
#include <json/json.h>

namespace jwt_hmac {

std::string base64UrlEncode(const std::string& in);
std::string base64UrlDecode(const std::string& in);

std::string signHS256(const std::string& data, const std::string& secret);

std::string encode(const Json::Value& payload,
                   const std::string& secret,
                   int expSeconds);

bool decode(const std::string& token,
            const std::string& secret,
            Json::Value& outPayload,
            std::string& err);

}
