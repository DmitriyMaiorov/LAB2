cmake_minimum_required(VERSION 3.10)
project(ServerApp LANGUAGES CXX)

add_executable(server server.cpp)
target_compile_features(server PRIVATE cxx_std_17)
