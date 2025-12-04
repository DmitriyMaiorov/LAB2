cmake_minimum_required(VERSION 3.10)
project(ClientApp LANGUAGES CXX)

add_executable(client client.cpp)
target_compile_features(client PRIVATE cxx_std_17)
