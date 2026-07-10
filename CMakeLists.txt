cmake_minimum_required(VERSION 3.10)
project(tpms_telemetry)

set(CMAKE_CXX_STANDARD 17)

# Bibliotecas externas
set(Boost_DIR /usr/lib/arm-linux-gnueabihf/cmake/Boost-1.74.0)
find_package(Boost REQUIRED COMPONENTS thread)

# MySQL
set(MYSQL_INCLUDE_DIR /usr/arm-linux-gnueabihf/include)
set(MYSQL_LIB mariadbclient)

# SPDLOG
set(SPDLOG_INCLUDE_DIR /usr/arm-linux-gnueabihf/include)
set(SPDLOG_LIB spdlog)

# FMT
set(FMT_INCLUDE_DIR /usr/arm-linux-gnueabihf/include)
set(FMT_LIB fmt)

include_directories(
  ${Boost_INCLUDE_DIRS}
  ${MYSQL_INCLUDE_DIR}
  ${SPDLOG_INCLUDE_DIR}
  ${FMT_INCLUDE_DIR}
)

# Obtenha a lista de arquivos .cpp da pasta src e inclui o System.cpp da raiz
file(GLOB SOURCES src/*.cpp)
set(MAIN_SOURCE System.cpp)

# Adicione o executável
add_executable(tpms_telemetry ${MAIN_SOURCE} ${SOURCES})

target_compile_options(tpms_telemetry PRIVATE -Wno-psabi)

# Vincule bibliotecas externas ao executável
target_link_libraries(tpms_telemetry
  ${MYSQL_LIB}
  ${SPDLOG_LIB}
  ${FMT_LIB}
  Boost::thread
  pthread
)

# Inclui o diretório base para headers
include_directories(${CMAKE_SOURCE_DIR}/src)
