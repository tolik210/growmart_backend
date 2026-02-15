#pragma once
#include <drogon/HttpController.h>

class ProductsController : public drogon::HttpController<ProductsController> {
public:
  METHOD_LIST_BEGIN
    // seller
    ADD_METHOD_TO(ProductsController::createProduct, "/products", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ProductsController::myProducts, "/my/products", drogon::Get, "JwtAuthFilter");
    ADD_METHOD_TO(ProductsController::publish, "/products/{1}/publish", drogon::Post, "JwtAuthFilter");
    ADD_METHOD_TO(ProductsController::unpublish, "/products/{1}/unpublish", drogon::Post, "JwtAuthFilter");

    // buyer (public list but still requires auth in MVP)
    ADD_METHOD_TO(ProductsController::listPublished, "/products", drogon::Get, "JwtAuthFilter");
  METHOD_LIST_END

  void createProduct(const drogon::HttpRequestPtr& req,
                     std::function<void(const drogon::HttpResponsePtr&)>&& cb);

  void myProducts(const drogon::HttpRequestPtr& req,
                  std::function<void(const drogon::HttpResponsePtr&)>&& cb);

  void publish(const drogon::HttpRequestPtr& req,
               std::function<void(const drogon::HttpResponsePtr&)>&& cb,
               std::string productId);

  void unpublish(const drogon::HttpRequestPtr& req,
                 std::function<void(const drogon::HttpResponsePtr&)>&& cb,
                 std::string productId);

  void listPublished(const drogon::HttpRequestPtr& req,
                     std::function<void(const drogon::HttpResponsePtr&)>&& cb);
};
