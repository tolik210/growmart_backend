#include "NotificationsController.h"
#include <json/json.h>

static HttpResponsePtr jsonErr(const std::string& m, int c){
  Json::Value j; j["error"]=m;
  auto r = HttpResponse::newHttpJsonResponse(j);
  r->setStatusCode((HttpStatusCode)c);
  return r;
}

void NotificationsController::listNotifications(const HttpRequestPtr& req,
                                                std::function<void(const HttpResponsePtr&)>&& cb) {
  auto uid = req->attributes()->get<std::string>("uid");
  auto unread = req->getParameter("unread"); // "1" -> only unread

  std::string sql =
    "SELECT id::text, type, title, COALESCE(body,'') AS body, "
    "COALESCE(payload::text,'{}') AS payload, is_read, created_at::text "
    "FROM notifications WHERE user_id=$1::uuid ";

  if (unread == "1") sql += "AND is_read=false ";
  sql += "ORDER BY created_at DESC LIMIT 100";

  auto db = app().getDbClient();
  db->execSqlAsync(
    sql,
    [cb](const orm::Result& r){
      Json::Value out; out["items"]=Json::arrayValue;
      for (auto& row: r){
        Json::Value n;
        n["id"]=row["id"].as<std::string>();
        n["type"]=row["type"].as<std::string>();
        n["title"]=row["title"].as<std::string>();
        n["body"]=row["body"].as<std::string>();
        n["payload"]=row["payload"].as<std::string>(); // JSON string (удобно на фронте парсить)
        n["is_read"]=row["is_read"].as<bool>();
        n["created_at"]=row["created_at"].as<std::string>();
        out["items"].append(n);
      }
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    uid
  );
}

void NotificationsController::markRead(const HttpRequestPtr& req,
                                       std::function<void(const HttpResponsePtr&)>&& cb,
                                       std::string id) {
  auto uid = req->attributes()->get<std::string>("uid");
  auto db = app().getDbClient();

  db->execSqlAsync(
    "UPDATE notifications SET is_read=true WHERE id=$1::uuid AND user_id=$2::uuid",
    [cb](const orm::Result& r){
      Json::Value out; out["ok"]=(r.affectedRows()==1);
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    id, uid
  );
}

void NotificationsController::markAllRead(const HttpRequestPtr& req,
                                          std::function<void(const HttpResponsePtr&)>&& cb) {
  auto uid = req->attributes()->get<std::string>("uid");
  auto db = app().getDbClient();

  db->execSqlAsync(
    "UPDATE notifications SET is_read=true WHERE user_id=$1::uuid AND is_read=false",
    [cb](const orm::Result& r){
      Json::Value out; out["ok"]=true; out["updated"]=(Json::Int64)r.affectedRows();
      cb(HttpResponse::newHttpJsonResponse(out));
    },
    [cb](const orm::DrogonDbException& e){ cb(jsonErr(e.base().what(), 500)); },
    uid
  );
}
