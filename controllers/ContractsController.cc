#include "ContractsController.h"
#include <drogon/drogon.h>
#include <drogon/MultiPart.h>
#include <filesystem>
#include <algorithm>

static drogon::HttpResponsePtr jsonErr(const std::string& msg, int code) {
  Json::Value j; j["error"]=msg;
  auto r = drogon::HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((drogon::HttpStatusCode)code);
  return r;
}

static bool isBuyerRole(const std::string& role){ return role=="buyer_b2b" || role=="buyer_c2b" || role=="admin"; }
static bool isSellerRole(const std::string& role){ return role=="farmer" || role=="admin"; }

static std::string storageBase() {
  const char* s = std::getenv("FILE_STORAGE_ROOT");
  return s ? std::string(s) : std::string("/var/www/growmart/storage/contracts");
}

static bool isParticipant(const std::string& uid, const std::string& buyer, const std::string& seller) {
  return uid==buyer || uid==seller;
}

static std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return (char)std::tolower(c); });
  return s;
}

// ✅ “правильный” MIME по расширению
static std::string mimeFromFilename(const std::string& filename) {
  auto pos = filename.find_last_of('.');
  std::string ext = (pos==std::string::npos) ? "" : toLower(filename.substr(pos+1));

  if (ext=="pdf")  return "application/pdf";
  if (ext=="txt")  return "text/plain; charset=utf-8";
  if (ext=="csv")  return "text/csv; charset=utf-8";
  if (ext=="json") return "application/json";
  if (ext=="xml")  return "application/xml";

  if (ext=="jpg" || ext=="jpeg") return "image/jpeg";
  if (ext=="png")  return "image/png";
  if (ext=="webp") return "image/webp";

  if (ext=="zip") return "application/zip";

  if (ext=="doc")  return "application/msword";
  if (ext=="docx") return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
  if (ext=="xls")  return "application/vnd.ms-excel";
  if (ext=="xlsx") return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";

  return "application/octet-stream";
}

// ---------------- Contracts ----------------

void ContractsController::createContract(const drogon::HttpRequestPtr& req,
                                        std::function<void(const drogon::HttpResponsePtr&)>&& cb) {
  auto role = req->attributes()->get<std::string>("role");
  if (!isBuyerRole(role)) return cb(jsonErr("only buyer can create contract", 403));

  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string buyerId = req->attributes()->get<std::string>("uid");
  std::string productId = (*body).get("product_id","").asString();
  double qty = (*body).get("qty", 0).asDouble();
  std::string buyer_iin_bin = (*body).get("buyer_iin_bin","").asString();
  (void)buyer_iin_bin;

  if (productId.empty() || qty <= 0) return cb(jsonErr("product_id/qty required", 400));

  auto db = drogon::app().getDbClient();
  auto tr = db->newTransaction();

  tr->execSqlAsync(
    "SELECT owner_id::text AS seller_id, (stock - reserved)::float8 AS available "
    "FROM products WHERE id=$1::uuid AND status='published' FOR UPDATE",
    [=](const drogon::orm::Result& r) mutable {
      if (r.empty()) return cb(jsonErr("product not found", 404));
      std::string sellerId = r[0]["seller_id"].as<std::string>();
      double available = r[0]["available"].as<double>();
      if (available < qty) return cb(jsonErr("not enough stock", 400));

      tr->execSqlAsync(
        "UPDATE products SET reserved = reserved + $2 WHERE id=$1::uuid",
        [=](const drogon::orm::Result&) mutable {
          tr->execSqlAsync(
            "INSERT INTO contracts(product_id,buyer_id,seller_id,qty,status) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,'draft') RETURNING id::text",
            [cb](const drogon::orm::Result& rr){
              Json::Value out;
              out["contract_id"] = rr[0]["id"].as<std::string>();
              cb(drogon::HttpResponse::newHttpJsonResponse(out));
            },
            [cb](const drogon::orm::DrogonDbException& e){
              cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
            },
            productId, buyerId, sellerId, qty
          );
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        productId, qty
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    productId
  );
}


void ContractsController::listContracts(const drogon::HttpRequestPtr& req,
                                       std::function<void(const drogon::HttpResponsePtr&)>&& cb) {
  std::string uid = req->attributes()->get<std::string>("uid");
  std::string roleParam = req->getParameter("role");   // buyer|seller
  std::string status = req->getParameter("status");    // draft|sent|active|completed|...

  // role по умолчанию buyer (чтобы не светить продавцам чужие сделки)
  if (roleParam != "seller") roleParam = "buyer";

  std::string sql =
    "SELECT "
    "  c.id::text, c.product_id::text, c.buyer_id::text, c.seller_id::text, "
    "  c.status, c.qty::float8 AS qty, c.created_at::text, "
    "  (SELECT count(*)::bigint FROM contract_documents d WHERE d.contract_id=c.id) AS docs_count "
    "FROM contracts c "
    "WHERE 1=1 ";

  int idx = 1;
  if (roleParam == "seller") {
    sql += "AND c.seller_id=$" + std::to_string(idx++) + "::uuid ";
  } else {
    sql += "AND c.buyer_id=$" + std::to_string(idx++) + "::uuid ";
  }

  if (!status.empty()) {
    sql += "AND c.status=$" + std::to_string(idx++) + " ";
  }

  sql += "ORDER BY c.created_at DESC LIMIT 200";

  auto db = drogon::app().getDbClient();

  auto ok = [cb](const drogon::orm::Result& r){
    Json::Value out; out["items"]=Json::Value(Json::arrayValue);
    for (auto& row: r) {
      Json::Value c;
      c["id"]=row["id"].as<std::string>();
      c["product_id"]=row["product_id"].as<std::string>();
      c["buyer_id"]=row["buyer_id"].as<std::string>();
      c["seller_id"]=row["seller_id"].as<std::string>();
      c["qty"]=row["qty"].as<double>();
      c["status"]=row["status"].as<std::string>();
      c["created_at"]=row["created_at"].as<std::string>();

      // docs_count -> Int64 без ambiguous
      long long cnt = row["docs_count"].as<long long>();
      c["docs_count"] = Json::Value((Json::Int64)cnt);

      out["items"].append(c);
    }
    cb(drogon::HttpResponse::newHttpJsonResponse(out));
  };

  auto err = [cb](const drogon::orm::DrogonDbException& e){
    cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
  };

  if (idx == 2) {
    // только uid
    db->execSqlAsync(sql, ok, err, uid);
  } else {
    // uid + status
    db->execSqlAsync(sql, ok, err, uid, status);
  }
}


void ContractsController::sendContract(const drogon::HttpRequestPtr& req,
                                      std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                      std::string id) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "UPDATE contracts SET status='sent' "
    "WHERE id=$1::uuid AND seller_id=$2::uuid AND status='draft'",
    [cb](const drogon::orm::Result& r){
      if (r.affectedRows()!=1) return cb(jsonErr("cannot send (not seller or wrong status)", 400));
      Json::Value out; out["ok"]=true;
      cb(drogon::HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    id, uid
  );
}

void ContractsController::signContract(const drogon::HttpRequestPtr& req,
                                      std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                      std::string id) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT buyer_id::text, seller_id::text, status FROM contracts WHERE id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("not found", 404));
      std::string buyer = r[0]["buyer_id"].as<std::string>();
      std::string seller = r[0]["seller_id"].as<std::string>();
      std::string st = r[0]["status"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));

      if (uid == buyer) {
        if (st != "sent") return cb(jsonErr("contract not in sent", 400));
        db->execSqlAsync(
          "UPDATE contracts SET status='active' WHERE id=$1::uuid",
          [cb](const drogon::orm::Result&){
            Json::Value out; out["ok"]=true; out["status"]="active";
            cb(drogon::HttpResponse::newHttpJsonResponse(out));
          },
          [cb](const drogon::orm::DrogonDbException& e){
            cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
          },
          id
        );
      } else {
        Json::Value out; out["ok"]=true; out["note"]="seller sign recorded (MVP)";
        cb(drogon::HttpResponse::newHttpJsonResponse(out));
      }
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    id
  );
}

void ContractsController::getContract(const drogon::HttpRequestPtr& req,
                                     std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                     std::string id) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT c.id::text, c.product_id::text, c.buyer_id::text, c.seller_id::text, "
    "c.qty::float8 AS qty, c.status, c.created_at::text, "
    "p.title, p.crop_name, p.unit, p.price::float8 AS price "
    "FROM contracts c JOIN products p ON p.id=c.product_id "
    "WHERE c.id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("not found", 404));

      std::string buyer = r[0]["buyer_id"].as<std::string>();
      std::string seller = r[0]["seller_id"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));

      Json::Value out;
      out["contract"]=Json::Value(Json::objectValue);
      out["contract"]["id"]=r[0]["id"].as<std::string>();
      out["contract"]["product_id"]=r[0]["product_id"].as<std::string>();
      out["contract"]["buyer_id"]=buyer;
      out["contract"]["seller_id"]=seller;
      out["contract"]["qty"]=r[0]["qty"].as<double>();
      out["contract"]["status"]=r[0]["status"].as<std::string>();
      out["contract"]["created_at"]=r[0]["created_at"].as<std::string>();

      out["contract"]["unit_price"]=r[0]["unit_price"].as<double>();
      out["contract"]["total_amount"]=r[0]["total_amount"].as<double>();
      out["contract"]["currency"]=r[0]["currency"].as<std::string>();

      out["contract"]["unit_price"]=r[0]["unit_price"].as<double>();
      out["contract"]["total_amount"]=r[0]["total_amount"].as<double>();
      out["contract"]["currency"]=r[0]["currency"].as<std::string>();

      out["product"]=Json::Value(Json::objectValue);
      out["product"]["title"]=r[0]["title"].isNull()?"":r[0]["title"].as<std::string>();
      out["product"]["crop_name"]=r[0]["crop_name"].as<std::string>();
      out["product"]["unit"]=r[0]["unit"].as<std::string>();
      out["product"]["price"]=r[0]["price"].isNull()? Json::Value(Json::nullValue) : Json::Value(r[0]["price"].as<double>());

      db->execSqlAsync(
        "SELECT id::text, doc_type, status, created_by::text, file_name, file_url, "
        "file_size, mime_type, uploaded_at::text, signed_by_buyer_at::text, signed_by_seller_at::text, created_at::text "
        "FROM contract_documents WHERE contract_id=$1::uuid ORDER BY created_at DESC",
        [cb, out](const drogon::orm::Result& rr) mutable {
          out["documents"]=Json::Value(Json::arrayValue);
          for (auto& row: rr) {
            Json::Value d;
            d["id"]=row["id"].as<std::string>();
            d["doc_type"]=row["doc_type"].as<std::string>();
            d["status"]=row["status"].as<std::string>();
            d["created_by"]=row["created_by"].as<std::string>();
            d["file_name"]=row["file_name"].isNull()?"":row["file_name"].as<std::string>();
            d["file_url"]=row["file_url"].isNull()?"":row["file_url"].as<std::string>();
            d["file_size"]=row["file_size"].isNull()? 0 : (Json::Int64)row["file_size"].as<long long>();
            d["mime_type"]=row["mime_type"].isNull()?"":row["mime_type"].as<std::string>();
            d["uploaded_at"]=row["uploaded_at"].isNull()?"":row["uploaded_at"].as<std::string>();
            d["signed_by_buyer_at"]=row["signed_by_buyer_at"].isNull()?"":row["signed_by_buyer_at"].as<std::string>();
            d["signed_by_seller_at"]=row["signed_by_seller_at"].isNull()?"":row["signed_by_seller_at"].as<std::string>();
            d["created_at"]=row["created_at"].as<std::string>();
            out["documents"].append(d);
          }
          cb(drogon::HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        id
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    id
  );
}

// ---------------- Documents ----------------

void ContractsController::createDoc(const drogon::HttpRequestPtr& req,
                                   std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                   std::string contractId) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string docType = (*body).get("doc_type","").asString();
  if (docType!="invoice" && docType!="act" && docType!="closing")
    return cb(jsonErr("doc_type invalid", 400));

  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT buyer_id::text, seller_id::text FROM contracts WHERE id=$1::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("contract not found", 404));
      std::string buyer = r[0]["buyer_id"].as<std::string>();
      std::string seller = r[0]["seller_id"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));

      db->execSqlAsync(
        "INSERT INTO contract_documents(contract_id,doc_type,status,created_by) "
        "VALUES($1::uuid,$2,'draft',$3::uuid) RETURNING id::text",
        [cb](const drogon::orm::Result& rr){
          Json::Value out; out["doc_id"]=rr[0]["id"].as<std::string>();
          cb(drogon::HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        contractId, docType, uid
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    contractId
  );
}

void ContractsController::uploadDoc(const drogon::HttpRequestPtr& req,
                                   std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                   std::string contractId,
                                   std::string docId) {
  std::string uid = req->attributes()->get<std::string>("uid");

  drogon::MultiPartParser parser;
  if (parser.parse(req) != 0) {
    return cb(jsonErr("multipart parse error", 400));
  }
  auto files = parser.getFiles();
  if (files.empty()) return cb(jsonErr("file required", 400));

  const auto& file = files[0];
  if (file.fileLength() > 20 * 1024 * 1024) return cb(jsonErr("file too large", 400));

  auto db = drogon::app().getDbClient();
  auto tr = db->newTransaction();

  tr->execSqlAsync(
    "SELECT c.buyer_id::text, c.seller_id::text, d.status "
    "FROM contract_documents d JOIN contracts c ON c.id=d.contract_id "
    "WHERE d.id=$1::uuid AND d.contract_id=$2::uuid FOR UPDATE",
    [=](const drogon::orm::Result& r) mutable {
      if (r.empty()) return cb(jsonErr("doc not found", 404));
      std::string buyer = r[0]["buyer_id"].as<std::string>();
      std::string seller = r[0]["seller_id"].as<std::string>();
      std::string st = r[0]["status"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));
      if (st != "draft") return cb(jsonErr("document not editable", 400));

      std::string dir = storageBase() + "/" + contractId + "/" + docId + "/";
      std::filesystem::create_directories(dir);

      std::string safeName = file.getFileName();
      std::string path = dir + safeName;

      if (file.saveAs(path) != 0) {
        return cb(jsonErr("cannot save file", 500));
      }

      // ✅ правильный MIME (по расширению)
      std::string mime = mimeFromFilename(safeName);

      tr->execSqlAsync(
        "UPDATE contract_documents SET file_url=$2, file_name=$3, file_size=$4, mime_type=$5, uploaded_at=now() "
        "WHERE id=$1::uuid",
        [cb, path](const drogon::orm::Result&){
          Json::Value out; out["ok"]=true; out["file_url"]=path;
          cb(drogon::HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        docId, path, safeName, (Json::Int64)file.fileLength(), mime
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    docId, contractId
  );
}

void ContractsController::sendDoc(const drogon::HttpRequestPtr& req,
                                 std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                 std::string contractId,
                                 std::string docId) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT c.buyer_id::text, c.seller_id::text, d.status, d.file_url "
    "FROM contract_documents d JOIN contracts c ON c.id=d.contract_id "
    "WHERE d.id=$1::uuid AND d.contract_id=$2::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("doc not found", 404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      std::string st=r[0]["status"].as<std::string>();
      std::string fileUrl=r[0]["file_url"].isNull()? "" : r[0]["file_url"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));
      if (st!="draft") return cb(jsonErr("wrong status", 400));
      if (fileUrl.empty()) return cb(jsonErr("upload file first", 400));

      db->execSqlAsync(
        "UPDATE contract_documents SET status='sent' WHERE id=$1::uuid",
        [cb](const drogon::orm::Result&){
          Json::Value out; out["ok"]=true; out["status"]="sent";
          cb(drogon::HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        docId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    docId, contractId
  );
}

void ContractsController::signDoc(const drogon::HttpRequestPtr& req,
                                 std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                 std::string contractId,
                                 std::string docId) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT c.buyer_id::text, c.seller_id::text, d.status "
    "FROM contract_documents d JOIN contracts c ON c.id=d.contract_id "
    "WHERE d.id=$1::uuid AND d.contract_id=$2::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("doc not found", 404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      std::string st=r[0]["status"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));
      if (st!="sent") return cb(jsonErr("doc must be sent", 400));

      std::string col = (uid==buyer) ? "signed_by_buyer_at" : "signed_by_seller_at";

      db->execSqlAsync(
        ("UPDATE contract_documents SET "+col+"=now() WHERE id=$1::uuid").c_str(),
        [=](const drogon::orm::Result&) mutable {
          db->execSqlAsync(
            "UPDATE contract_documents SET status='signed' "
            "WHERE id=$1::uuid AND signed_by_buyer_at IS NOT NULL AND signed_by_seller_at IS NOT NULL",
            [cb](const drogon::orm::Result&){
              Json::Value out; out["ok"]=true;
              cb(drogon::HttpResponse::newHttpJsonResponse(out));
            },
            [cb](const drogon::orm::DrogonDbException& e){
              cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
            },
            docId
          );
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        docId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    docId, contractId
  );
}

void ContractsController::rejectDoc(const drogon::HttpRequestPtr& req,
                                   std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                   std::string contractId,
                                   std::string docId) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT c.buyer_id::text, c.seller_id::text FROM contract_documents d "
    "JOIN contracts c ON c.id=d.contract_id WHERE d.id=$1::uuid AND d.contract_id=$2::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("doc not found", 404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));

      db->execSqlAsync(
        "UPDATE contract_documents SET status='rejected' WHERE id=$1::uuid",
        [cb](const drogon::orm::Result&){
          Json::Value out; out["ok"]=true; out["status"]="rejected";
          cb(drogon::HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const drogon::orm::DrogonDbException& e){
          cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
        },
        docId
      );
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    docId, contractId
  );
}

void ContractsController::downloadDoc(const drogon::HttpRequestPtr& req,
                                     std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                     std::string contractId,
                                     std::string docId) {
  std::string uid = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "SELECT c.buyer_id::text, c.seller_id::text, d.file_url, d.file_name "
    "FROM contract_documents d JOIN contracts c ON c.id=d.contract_id "
    "WHERE d.id=$1::uuid AND d.contract_id=$2::uuid",
    [=](const drogon::orm::Result& r){
      if (r.empty()) return cb(jsonErr("doc not found", 404));
      std::string buyer=r[0]["buyer_id"].as<std::string>();
      std::string seller=r[0]["seller_id"].as<std::string>();
      std::string path=r[0]["file_url"].isNull()? "" : r[0]["file_url"].as<std::string>();
      std::string name=r[0]["file_name"].isNull()? "file" : r[0]["file_name"].as<std::string>();
      if (!isParticipant(uid, buyer, seller)) return cb(jsonErr("forbidden", 403));
      if (path.empty()) return cb(jsonErr("no file", 404));

      auto resp = drogon::HttpResponse::newFileResponse(path);
      resp->addHeader("Content-Disposition", "attachment; filename=\"" + name + "\"");
      cb(resp);
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    docId, contractId
  );
}
