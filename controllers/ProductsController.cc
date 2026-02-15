#include "ProductsController.h"
#include <drogon/drogon.h>

static drogon::HttpResponsePtr jsonErr(const std::string& msg, int code) {
  Json::Value j; j["error"]=msg;
  auto r = drogon::HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((drogon::HttpStatusCode)code);
  return r;
}

static bool isSellerOrAdmin(const std::string& role) {
  return role=="seller" || role=="admin" || role=="akimat";
}

void ProductsController::createProduct(const drogon::HttpRequestPtr& req,
                                       std::function<void(const drogon::HttpResponsePtr&)>&& cb) {
  auto role = req->attributes()->get<std::string>("role");
  if (!isSellerOrAdmin(role)) return cb(jsonErr("forbidden", 403));

  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string ownerId = req->attributes()->get<std::string>("uid");

  // Минимально обязательные поля (можешь усилить потом)
  std::string crop_name = (*body).get("crop_name","").asString();
  std::string unit = (*body).get("unit","kg").asString();

  if (crop_name.empty()) return cb(jsonErr("crop_name required", 400));
  if (unit.empty()) unit = "kg";

  // Остальные поля optional
  std::string title = (*body).get("title","").asString();
  std::string region = (*body).get("region","").asString();
  std::string city = (*body).get("city","").asString();
  std::string district = (*body).get("district","").asString();
  std::string cadastral = (*body).get("cadastral_number","").asString();
  std::string land_use_type = (*body).get("land_use_type","").asString();
  std::string crop_family = (*body).get("crop_family","").asString();
  std::string crop_variety = (*body).get("crop_variety","").asString();
  std::string fraction = (*body).get("fraction","").asString();
  std::string description = (*body).get("description","").asString();

  // numeric
  double price = (*body).get("price", 0).asDouble();
  double stock = (*body).get("stock", 0).asDouble();
  double field_area_ha = (*body).get("field_area_ha", 0).asDouble();
  double total_area_ha = (*body).get("total_area_ha", 0).asDouble();

  if (price < 0 || stock < 0) return cb(jsonErr("price/stock invalid", 400));

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "INSERT INTO products("
    "owner_id,title,crop_name,unit,price,stock,reserved,status,"
    "region,city,district,cadastral_number,land_use_type,field_area_ha,total_area_ha,"
    "crop_family,crop_variety,fraction,description"
    ") VALUES("
    "$1::uuid,$2,$3,$4,$5,$6,0,'draft',"
    "$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17"
    ") RETURNING id::text",
    [cb](const drogon::orm::Result& r){
      Json::Value out;
      out["product_id"] = r[0]["id"].as<std::string>();
      cb(drogon::HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    ownerId,
    title,
    crop_name,
    unit,
    price,
    stock,
    region, city, district, cadastral, land_use_type,
    field_area_ha, total_area_ha,
    crop_family, crop_variety, fraction, description
  );
}

void ProductsController::myProducts(const drogon::HttpRequestPtr& req,
                                    std::function<void(const drogon::HttpResponsePtr&)>&& cb) {
  auto role = req->attributes()->get<std::string>("role");
  if (!isSellerOrAdmin(role)) return cb(jsonErr("forbidden", 403));

  std::string ownerId = req->attributes()->get<std::string>("uid");

  auto db = drogon::app().getDbClient();
  db->execSqlAsync(
    "SELECT id::text, title, crop_name, unit, price::float8 AS price, "
    "stock::float8 AS stock, reserved::float8 AS reserved, "
    "(stock - reserved)::float8 AS available, status, "
    "region, city, district "
    "FROM products WHERE owner_id=$1::uuid "
    "ORDER BY created_at DESC LIMIT 200",
    [cb](const drogon::orm::Result& r){
      Json::Value out;
      out["products"] = Json::Value(Json::arrayValue);
      for (auto& row : r) {
        Json::Value p;
        p["id"] = row["id"].as<std::string>();
        p["title"] = row["title"].isNull()? "" : row["title"].as<std::string>();
        p["crop_name"] = row["crop_name"].as<std::string>();
        p["unit"] = row["unit"].as<std::string>();
        p["price"] = row["price"].isNull()? Json::Value(Json::nullValue) : Json::Value(row["price"].as<double>());
        p["stock"] = row["stock"].as<double>();
        p["reserved"] = row["reserved"].as<double>();
        p["available"] = row["available"].as<double>();
        p["status"] = row["status"].as<std::string>();
        p["region"] = row["region"].isNull()? "" : row["region"].as<std::string>();
        p["city"] = row["city"].isNull()? "" : row["city"].as<std::string>();
        p["district"] = row["district"].isNull()? "" : row["district"].as<std::string>();
        out["products"].append(p);
      }
      cb(drogon::HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    ownerId
  );
}

void ProductsController::publish(const drogon::HttpRequestPtr& req,
                                 std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                 std::string productId) {
  auto role = req->attributes()->get<std::string>("role");
  if (!isSellerOrAdmin(role)) return cb(jsonErr("forbidden", 403));

  std::string ownerId = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "UPDATE products SET status='published' "
    "WHERE id=$1::uuid AND owner_id=$2::uuid AND status!='archived'",
    [cb](const drogon::orm::Result& r){
      Json::Value out; out["ok"]=true;
      cb(drogon::HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    productId, ownerId
  );
}

void ProductsController::unpublish(const drogon::HttpRequestPtr& req,
                                   std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                                   std::string productId) {
  auto role = req->attributes()->get<std::string>("role");
  if (!isSellerOrAdmin(role)) return cb(jsonErr("forbidden", 403));

  std::string ownerId = req->attributes()->get<std::string>("uid");
  auto db = drogon::app().getDbClient();

  db->execSqlAsync(
    "UPDATE products SET status='draft' "
    "WHERE id=$1::uuid AND owner_id=$2::uuid AND status='published'",
    [cb](const drogon::orm::Result&){
      Json::Value out; out["ok"]=true;
      cb(drogon::HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const drogon::orm::DrogonDbException& e){
      cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
    },
    productId, ownerId
  );
}

void ProductsController::listPublished(const drogon::HttpRequestPtr& req,
                                       std::function<void(const drogon::HttpResponsePtr&)>&& cb) {
  // Покупатель видит published (можно разрешить всем ролям)
  auto db = drogon::app().getDbClient();

  // фильтры (optional): crop_name, region
  auto crop = req->getParameter("crop_name");
  auto region = req->getParameter("region");

  // простая логика фильтров
  std::string sql =
    "SELECT id::text, title, crop_name, unit, price::float8 AS price, "
    "(stock - reserved)::float8 AS available, "
    "region, city, district, owner_id::text AS seller_id "
    "FROM products WHERE status='published' ";

  std::vector<std::string> params;
  int idx = 1;

  if (!crop.empty()) { sql += "AND crop_name ILIKE $" + std::to_string(idx++) + " "; params.push_back("%"+crop+"%"); }
  if (!region.empty()) { sql += "AND region ILIKE $" + std::to_string(idx++) + " "; params.push_back("%"+region+"%"); }

  sql += "ORDER BY created_at DESC LIMIT 200";

  // execSqlAsync требует параметры как variadic — сделаем ветки по количеству параметров
  auto okHandler = [cb](const drogon::orm::Result& r){
    Json::Value out;
    out["products"] = Json::Value(Json::arrayValue);
    for (auto& row : r) {
      Json::Value p;
      p["id"] = row["id"].as<std::string>();
      p["title"] = row["title"].isNull()? "" : row["title"].as<std::string>();
      p["crop_name"] = row["crop_name"].as<std::string>();
      p["unit"] = row["unit"].as<std::string>();
      p["price"] = row["price"].isNull()? Json::Value(Json::nullValue) : Json::Value(row["price"].as<double>());
      p["available"] = row["available"].as<double>();
      p["region"] = row["region"].isNull()? "" : row["region"].as<std::string>();
      p["city"] = row["city"].isNull()? "" : row["city"].as<std::string>();
      p["district"] = row["district"].isNull()? "" : row["district"].as<std::string>();
      p["seller_id"] = row["seller_id"].as<std::string>();
      out["products"].append(p);
    }
    cb(drogon::HttpResponse::newHttpJsonResponse(out));
  };

  auto errHandler = [cb](const drogon::orm::DrogonDbException& e){
    cb(jsonErr(std::string("db error: ")+e.base().what(), 500));
  };

  if (params.size() == 0) db->execSqlAsync(sql, okHandler, errHandler);
  else if (params.size() == 1) db->execSqlAsync(sql, okHandler, errHandler, params[0]);
  else db->execSqlAsync(sql, okHandler, errHandler, params[0], params[1]);
}
