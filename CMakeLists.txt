cmake_minimum_required(VERSION 3.20)
project(CControler)

set(CMAKE_CXX_STANDARD 17)

if(APPLE)
    message(STATUS "Logika Mac ARM: Konfiguracja ścieżek")
    set(SoapySDR_DIR "/opt/homebrew/Cellar/soapysdr/0.8.1_1/share/cmake/SoapySDR")
    set(Crow_DIR "/opt/homebrew/Cellar/crow/1.3.2/lib/cmake/Crow")
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew")
elseif(WIN32)
    set(CMAKE_PREFIX_PATH "C:/Program Files/PothosSDR")
endif()

find_package(SoapySDR REQUIRED CONFIG)
find_package(Crow REQUIRED CONFIG)
find_package(Threads REQUIRED)

add_executable(CControler
        main.cpp
)

target_link_libraries(CControler
        PRIVATE
        ${SoapySDR_LIBRARIES}
        Crow::Crow
        Threads::Threads
)

# --- REWIZJA NAGŁÓWKÓW ---
target_include_directories(CControler PRIVATE
        ${SoapySDR_INCLUDE_DIRS}
        /opt/homebrew/include
        .
)

message(STATUS "udana konffiguracja ccmake ")