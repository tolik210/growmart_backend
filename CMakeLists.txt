cmake_minimum_required(VERSION 3.16)
project(growmart_backend LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find libraries
find_package(Drogon CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)

# Add executable
add_executable(growmart_backend
  src/main.cc
  controllers/AuthController.cc
  controllers/PaymentsController.cc
  controllers/LogisticsController.cc
  controllers/EsfController.cc
  controllers/ContractsSignController.cc
  controllers/EcpController.cc
  utils/integrations/mock_adapters.cc
  controllers/LogisticsController.cc
  controllers/EsfController.cc
  controllers/EcpController.cc
  utils/integrations/mock_adapters.cc
  services/OutboxWorker.cc
  controllers/UserController.cc
  controllers/ProductsController.cc
  controllers/RfqController.cc
  controllers/NotificationsController.cc
  controllers/RfqController.cc
  controllers/NotificationsController.cc
  controllers/ContractsController.cc
  controllers/IntegrationsController.cc
  services/AuthService.cc
  services/NotifyHub.cc
  filters/JwtAuthFilter.cc
)

# JWT (HS256) helper
set(GROWMART_JWT_SRC utils/jwt_hmac.cc)


# Link libraries
target_link_libraries(growmart_backend
  PRIVATE
  Drogon::Drogon
  OpenSSL::SSL
  OpenSSL::Crypto)

# Include jwt-cpp headers
target_include_directories(growmart_backend
  PRIVATE /usr/local/include
)
target_sources(growmart_backend PRIVATE
  utils/jwt_hmac.cc
  filters/JwtAuthFilter.cc
)
