#include "RfqController.h"
#include "../utils/rbac.h"
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}
void RfqController::createRfq(const HttpRequestPtr& req,
                              std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isBuyer(role)) return cb(jsonErr("only buyer",403));
  if (!isBuyer(role)) return cb(jsonErr("only buyer can create rfq", 403));

  auto uid = req->attributes()->get<std::string>("uid");
  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  std::string crop = (*body).get("crop_name","").asString();
  double qty = (*body).get("qty", 0).asDouble();
  std::string unit = (*body).get("unit","kg").asString();
  std::string region = (*body).get("region","").asString();
  std::string deadline = (*body).get("delivery_deadline","").asString(); // YYYY-MM-DD
  double priceTarget = (*body).get("price_target", 0).asDouble();

  if (crop.empty() || qty <= 0) return cb(jsonErr("crop_name/qty required", 400));

  auto db = app().getDbClient();
  auto tr = db->newTransaction();

  tr->execSqlAsync(
    "INSERT INTO buyer_requests(buyer_id,crop_name,qty,unit,region,delivery_deadline,price_target) "
    "VALUES($1::uuid,$2,$3,$4,$5, NULLIF($6,'')::date, NULLIF($7,0)) RETURNING id::text",
    [=](const orm::Result& r) mutable {
      std::string rfqId = r[0]["id"].as<std::string>();

      // notify all sellers (MVP)
      tr->execSqlAsync(
        "INSERT INTO notifications(user_id,type,title,body,payload) "
        "SELECT u.id, 'rfq_new', 'Новый запрос покупателя', "
        "       'Появился новый запрос на товар', "
        "       jsonb_build_object('rfq_id',$1,'crop_name',$2,'qty',$3,'unit',$4) "
        "FROM users u WHERE u.role='seller'",
        [cb, rfqId](const orm::Result&) {
          Json::Value out; out["rfq_id"]=rfqId; out["ok"]=true;
          cb(HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
        rfqId, crop, qty, unit
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    uid, crop, qty, unit, region, deadline, priceTarget
  );
}

void RfqController::listRfq(const HttpRequestPtr& req,
                            std::function<void(const HttpResponsePtr&)>&& cb) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!(isBuyer(role)||isSeller(role))) return cb(jsonErr("forbidden",403));
  auto uid  = req->attributes()->get<std::string>("uid");

  std::string status = req->getParameter("status");
  if (status.empty()) status = "open";

  auto db = app().getDbClient();

  if (isSeller(role)) {
    db->execSqlAsync(
      "SELECT id::text, buyer_id::text, crop_name, qty::float8 AS qty, unit, region, "
      "COALESCE(delivery_deadline::text,'') AS delivery_deadline, "
      "COALESCE(price_target::float8,0) AS price_target, status, created_at::text "
      "FROM buyer_requests WHERE status=$1 ORDER BY created_at DESC LIMIT 200",
      [cb](const orm::Result& r){
        Json::Value out; out["items"]=Json::arrayValue;
        for (auto& row: r){
          Json::Value x;
          x["id"]=row["id"].as<std::string>();
          x["buyer_id"]=row["buyer_id"].as<std::string>();
          x["crop_name"]=row["crop_name"].as<std::string>();
          x["qty"]=row["qty"].as<double>();
          x["unit"]=row["unit"].as<std::string>();
          x["region"]=row["region"].isNull()?"":row["region"].as<std::string>();
          x["delivery_deadline"]=row["delivery_deadline"].as<std::string>();
          x["price_target"]=row["price_target"].as<double>();
          x["status"]=row["status"].as<std::string>();
          x["created_at"]=row["created_at"].as<std::string>();
          out["items"].append(x);
        }
        cb(HttpResponse::newHttpJsonResponse(out));
      },
      [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
      status
    );
    return;
  }

  if (!isBuyer(role)) return cb(jsonErr("forbidden", 403));

  db->execSqlAsync(
    "SELECT id::text, crop_name, qty::float8 AS qty, unit, region, "
    "COALESCE(delivery_deadline::text,'') AS delivery_deadline, "
    "COALESCE(price_target::float8,0) AS price_target, status, created_at::text "
    "FROM buyer_requests WHERE buyer_id=$1::uuid ORDER BY created_at DESC LIMIT 200",
    [cb](const orm::Result& r){
      Json::Value out; out["items"]=Json::arrayValue;
      for (auto& row: r){
        Json::Value x;
        x["id"]=row["id"].as<std::string>();
        x["crop_name"]=row["crop_name"].as<std::string>();
        x["qty"]=row["qty"].as<double>();
        x["unit"]=row["unit"].as<std::string>();
        x["region"]=row["region"].isNull()?"":row["region"].as<std::string>();
        x["delivery_deadline"]=row["delivery_deadline"].as<std::string>();
        x["price_target"]=row["price_target"].as<double>();
        x["status"]=row["status"].as<std::string>();
        x["created_at"]=row["created_at"].as<std::string>();
        out["items"].append(x);
      }
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    uid
  );
}

void RfqController::getRfq(const HttpRequestPtr& req,
                            std::function<void(const HttpResponsePtr&)>&& cb,
                            std::string rfqId) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!(isBuyer(role)||isSeller(role))) return cb(jsonErr("forbidden",403));
  auto uid  = req->attributes()->get<std::string>("uid");
  auto db = app().getDbClient();

  db->execSqlAsync(
    "SELECT id::text, buyer_id::text, crop_name, qty::float8 AS qty, unit, region, "
    "COALESCE(delivery_deadline::text,'') AS delivery_deadline, "
    "COALESCE(price_target::float8,0) AS price_target, status, created_at::text "
    "FROM buyer_requests WHERE id=$1::uuid",
    [=](const orm::Result& r) mutable {
      if (r.empty()) return cb(jsonErr("rfq not found", 404));
      std::string buyer = r[0]["buyer_id"].as<std::string>();
      if (!(isSeller(role) || (isBuyer(role) && uid==buyer))) return cb(jsonErr("forbidden", 403));

      Json::Value out;
      out["rfq"]=Json::Value(Json::objectValue);
      out["rfq"]["id"]=r[0]["id"].as<std::string>();
      out["rfq"]["buyer_id"]=buyer;
      out["rfq"]["crop_name"]=r[0]["crop_name"].as<std::string>();
      out["rfq"]["qty"]=r[0]["qty"].as<double>();
      out["rfq"]["unit"]=r[0]["unit"].as<std::string>();
      out["rfq"]["region"]=r[0]["region"].isNull()?"":r[0]["region"].as<std::string>();
      out["rfq"]["delivery_deadline"]=r[0]["delivery_deadline"].as<std::string>();
      out["rfq"]["price_target"]=r[0]["price_target"].as<double>();
      out["rfq"]["status"]=r[0]["status"].as<std::string>();
      out["rfq"]["created_at"]=r[0]["created_at"].as<std::string>();

      db->execSqlAsync(
        "SELECT o.id::text, o.request_id::text, o.seller_id::text, "
        "COALESCE(o.product_id::text,'') AS product_id, "
        "o.price::float8 AS price, COALESCE(o.comment,'') AS comment, o.status, o.created_at::text "
        "FROM buyer_request_offers o WHERE o.request_id=$1::uuid ORDER BY o.created_at DESC",
        [cb, out](const orm::Result& rr) mutable {
          out["offers"]=Json::arrayValue;
          for (auto& row: rr){
            Json::Value o;
            o["id"]=row["id"].as<std::string>();
            o["request_id"]=row["request_id"].as<std::string>();
            o["seller_id"]=row["seller_id"].as<std::string>();
            o["product_id"]=row["product_id"].as<std::string>();
            o["price"]=row["price"].as<double>();
            o["comment"]=row["comment"].as<std::string>();
            o["status"]=row["status"].as<std::string>();
            o["created_at"]=row["created_at"].as<std::string>();
            out["offers"].append(o);
          }
          cb(HttpResponse::newHttpJsonResponse(out));
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
        rfqId
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    rfqId
  );
}

void RfqController::createOffer(const HttpRequestPtr& req,
                                std::function<void(const HttpResponsePtr&)>&& cb,
                                std::string rfqId) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isSeller(role)) return cb(jsonErr("only seller",403));
  if (!isSeller(role)) return cb(jsonErr("only seller can offer", 403));

  auto sellerId = req->attributes()->get<std::string>("uid");
  auto body = req->getJsonObject();
  if (!body) return cb(jsonErr("bad json", 400));

  double price = (*body).get("price", 0).asDouble();
  std::string comment = (*body).get("comment","").asString();
  std::string productId = (*body).get("product_id","").asString(); // REQUIRED
  if (price <= 0) return cb(jsonErr("price required", 400));
  if (productId.empty()) return cb(jsonErr("product_id required", 400));

  auto db = app().getDbClient();
  auto tr = db->newTransaction();

  tr->execSqlAsync(
    "SELECT buyer_id::text, crop_name, qty::float8 AS qty, unit, status "
    "FROM buyer_requests WHERE id=$1::uuid",
    [=](const orm::Result& r) mutable {
      if (r.empty()) return cb(jsonErr("rfq not found", 404));
      std::string buyerId = r[0]["buyer_id"].as<std::string>();
      std::string st = r[0]["status"].as<std::string>();
      std::string crop = r[0]["crop_name"].as<std::string>();
      double qty = r[0]["qty"].as<double>();
      std::string unit = r[0]["unit"].as<std::string>();
      if (st != "open") return cb(jsonErr("rfq not open", 400));

      // validate seller owns product
      tr->execSqlAsync(
        "SELECT id::text FROM products WHERE id=$1::uuid AND seller_id=$2::uuid",
        [=](const orm::Result& pr) mutable {
          if (pr.empty()) return cb(jsonErr("product not found or not yours", 403));

          tr->execSqlAsync(
            "INSERT INTO buyer_request_offers(request_id,seller_id,product_id,price,comment) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING id::text",
            [=](const orm::Result& rr) mutable {
              std::string offerId = rr[0]["id"].as<std::string>();

              tr->execSqlAsync(
                "INSERT INTO notifications(user_id,type,title,body,payload) VALUES "
                "($1::uuid,'offer_new','Новый отклик продавца','По вашему запросу есть предложение',"
                " jsonb_build_object('rfq_id',$2,'offer_id',$3,'price',$4,'product_id',$5,'crop_name',$6,'qty',$7,'unit',$8))",
                [cb, offerId](const orm::Result&){
                  Json::Value out; out["offer_id"]=offerId; out["ok"]=true;
                  cb(HttpResponse::newHttpJsonResponse(out));
                },
                [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                buyerId, rfqId, offerId, price, productId, crop, qty, unit
              );
            },
            [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
            rfqId, sellerId, productId, price, comment
          );
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
        productId, sellerId
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    rfqId
  );
}

void RfqController::acceptOffer(const HttpRequestPtr& req,
                                std::function<void(const HttpResponsePtr&)>&& cb,
                                std::string rfqId,
                                std::string offerId) {
  std::string role; try{ role=req->attributes()->get<std::string>("role"); }catch(...){ return cb(jsonErr("unauthorized",401)); }
  if(!isBuyer(role)) return cb(jsonErr("only buyer",403));
  if (!isBuyer(role)) return cb(jsonErr("only buyer can accept offer", 403));

  auto buyerId = req->attributes()->get<std::string>("uid");
  auto db = app().getDbClient();
  auto tr = db->newTransaction();

  // lock rfq + check owner/open
  tr->execSqlAsync(
    "SELECT buyer_id::text, qty::float8 AS qty, status "
    "FROM buyer_requests WHERE id=$1::uuid FOR UPDATE",
    [=](const orm::Result& r) mutable {
      if (r.empty()) return cb(jsonErr("rfq not found", 404));
      std::string rfqBuyer = r[0]["buyer_id"].as<std::string>();
      double qty = r[0]["qty"].as<double>();
      std::string st = r[0]["status"].as<std::string>();

      if (rfqBuyer != buyerId) return cb(jsonErr("not your rfq", 403));
      if (st != "open") return cb(jsonErr("rfq not open", 400));

      // lock chosen offer
      tr->execSqlAsync(
        "SELECT seller_id::text, COALESCE(product_id::text,'') AS product_id, price::float8 AS price, status "
        "FROM buyer_request_offers WHERE id=$1::uuid AND request_id=$2::uuid FOR UPDATE",
        [=](const orm::Result& o) mutable {
          if (o.empty()) return cb(jsonErr("offer not found", 404));
          std::string sellerId = o[0]["seller_id"].as<std::string>();
          std::string productId = o[0]["product_id"].as<std::string>();
          std::string ost = o[0]["status"].as<std::string>();
          if (productId.empty()) return cb(jsonErr("offer missing product_id", 400));
          if (ost != "sent") return cb(jsonErr("offer not in sent status", 400));

          // lock product & check enough stock
          tr->execSqlAsync(
            "SELECT stock::float8 AS stock, reserved::float8 AS reserved "
            "FROM products WHERE id=$1::uuid FOR UPDATE",
            [=](const orm::Result& pr) mutable {
              if (pr.empty()) return cb(jsonErr("product not found", 404));
              double stock = pr[0]["stock"].as<double>();
              double reserved = pr[0]["reserved"].as<double>();
              double available = stock - reserved;
              if (available < qty) return cb(jsonErr("not enough available stock", 400));

              // 1) accept selected offer
              tr->execSqlAsync(
                "UPDATE buyer_request_offers SET status='accepted' WHERE id=$1::uuid",
                [=](const orm::Result&) mutable {

                  // 2) reject others
                  tr->execSqlAsync(
                    "UPDATE buyer_request_offers SET status='rejected' "
                    "WHERE request_id=$1::uuid AND id<>$2::uuid",
                    [=](const orm::Result&) mutable {

                      // 3) close rfq
                      tr->execSqlAsync(
                        "UPDATE buyer_requests SET status='closed' WHERE id=$1::uuid",
                        [=](const orm::Result&) mutable {

                          // 4) reserve qty (variant A)
                          tr->execSqlAsync(
                            "UPDATE products SET reserved = reserved + $2 WHERE id=$1::uuid",
                            [=](const orm::Result&) mutable {

                              // 5) create contract as active so buyer can pay immediately
                              tr->execSqlAsync(
                                "INSERT INTO contracts(product_id, qty, buyer_id, seller_id, status) "
                                "VALUES($1::uuid,$2,$3::uuid,$4::uuid,'active') RETURNING id::text",
                                [=](const orm::Result& cr) mutable {
                                  std::string contractId = cr[0]["id"].as<std::string>();

                                  // notify seller
                                  tr->execSqlAsync(
                                    "INSERT INTO notifications(user_id,type,title,body,payload) VALUES "
                                    "($1::uuid,'system','Оффер принят','Покупатель принял ваше предложение',"
                                    " jsonb_build_object('rfq_id',$2,'offer_id',$3,'contract_id',$4))",
                                    [cb, contractId](const orm::Result&){
                                      Json::Value out;
                                      out["ok"]=true;
                                      out["contract_id"]=contractId;
                                      cb(HttpResponse::newHttpJsonResponse(out));
                                    },
                                    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                                    sellerId, rfqId, offerId, contractId
                                  );
                                },
                                [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                                productId, qty, buyerId, sellerId
                              );
                            },
                            [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                            productId, qty
                          );
                        },
                        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                        rfqId
                      );
                    },
                    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                    rfqId, offerId
                  );
                },
                [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
                offerId
              );
            },
            [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
            productId
          );
        },
        [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
        offerId, rfqId
      );
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    rfqId
  );
}
