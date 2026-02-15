#include "jwt_hmac.h"
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <ctime>
#include <sstream>
#include <vector>

namespace jwt_hmac {

static std::string b64url(const std::string& in, bool encode) {
  if (encode) {
    std::string out;
    out.resize(4 * ((in.size() + 2) / 3));
    int len = EVP_EncodeBlock((unsigned char*)&out[0],
                              (const unsigned char*)in.data(),
                              (int)in.size());
    out.resize(len);

    for (auto& c : out) {
      if (c == '+') c = '-';
      else if (c == '/') c = '_';
    }
    while (!out.empty() && out.back() == '=') out.pop_back(); // strip padding
    return out;
  } else {
    std::string tmp = in;
    for (auto& c : tmp) {
      if (c == '-') c = '+';
      else if (c == '_') c = '/';
    }

    // add padding to multiple of 4
    while (tmp.size() % 4) tmp.push_back('=');

    // count padding
    int pad = 0;
    for (int i = (int)tmp.size() - 1; i >= 0 && tmp[(size_t)i] == '='; --i) pad++;

    std::string out;
    out.resize(tmp.size() * 3 / 4);

    int len = EVP_DecodeBlock((unsigned char*)&out[0],
                              (const unsigned char*)tmp.data(),
                              (int)tmp.size());
    if (len < 0) return {};

    // IMPORTANT: EVP_DecodeBlock returns 3*(n/4), but real data is shorter by padding count
    len -= pad;
    if (len < 0) len = 0;

    out.resize((size_t)len);
    return out;
  }
}

std::string base64UrlEncode(const std::string& in) {
  return b64url(in, true);
}

std::string base64UrlDecode(const std::string& in) {
  return b64url(in, false);
}

std::string signHS256(const std::string& data, const std::string& secret) {
  unsigned int len = 0;
  unsigned char out[EVP_MAX_MD_SIZE];
  HMAC(EVP_sha256(),
       secret.data(), (int)secret.size(),
       (const unsigned char*)data.data(), (int)data.size(),
       out, &len);
  return std::string((char*)out, len);
}

std::string encode(const Json::Value& payload,
                   const std::string& secret,
                   int expSeconds) {
  Json::Value header;
  header["alg"] = "HS256";
  header["typ"] = "JWT";

  Json::Value p = payload;
  p["exp"] = (Json::Int64)(std::time(nullptr) + expSeconds);

  Json::StreamWriterBuilder w;
  w["indentation"] = "";

  std::string h = Json::writeString(w, header);
  std::string b = Json::writeString(w, p);

  std::string part1 = base64UrlEncode(h);
  std::string part2 = base64UrlEncode(b);
  std::string data = part1 + "." + part2;

  std::string sig = signHS256(data, secret);
  std::string part3 = base64UrlEncode(sig);

  return data + "." + part3;
}

bool decode(const std::string& token,
            const std::string& secret,
            Json::Value& outPayload,
            std::string& err) {
  auto p1 = token.find('.');
  auto p2 = token.rfind('.');
  if (p1 == std::string::npos || p2 == p1) {
    err = "bad token format";
    return false;
  }

  std::string h = token.substr(0, p1);
  std::string b = token.substr(p1 + 1, p2 - p1 - 1);
  std::string s = token.substr(p2 + 1);

  std::string data = h + "." + b;
  std::string expected = base64UrlEncode(signHS256(data, secret));

  if (expected != s) {
    err = "signature mismatch";
    return false;
  }

  std::string payloadJson = base64UrlDecode(b);
  Json::CharReaderBuilder rb;
  std::string errs;
  std::istringstream ss(payloadJson);
  if (!Json::parseFromStream(rb, ss, &outPayload, &errs)) {
    err = "payload json invalid";
    return false;
  }

  auto now = (Json::Int64)std::time(nullptr);
  if (outPayload.isMember("exp") && outPayload["exp"].asInt64() < now) {
    err = "token expired";
    return false;
  }

  return true;
}

}
