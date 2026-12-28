cmake_minimum_required(VERSION 3.16)

project(WeatherSensor_Qt VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets SerialPort)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets SerialPort)

find_library(SQLITE3_LIBRARY
    NAMES sqlite3
    PATHS "${CMAKE_CURRENT_SOURCE_DIR}/lib"
    NO_DEFAULT_PATH
)

find_library(SQLITECPP_LIBRARY
    NAMES SQLiteCpp
    PATHS "${CMAKE_CURRENT_SOURCE_DIR}/lib"
    NO_DEFAULT_PATH
)

if(NOT SQLITE3_LIBRARY)
    message(FATAL_ERROR "sqlite3 library not found in ${CMAKE_CURRENT_SOURCE_DIR}/lib")
endif()

if(NOT SQLITECPP_LIBRARY)
    message(FATAL_ERROR "SQLiteCpp library not found in ${CMAKE_CURRENT_SOURCE_DIR}/lib")
endif()

set(PROJECT_SOURCES
        main.cpp
        appConfig.cpp
        appConfig.h
        mainwindow.cpp
        mainwindow.h
        repo.h
        repo.cpp
        weatherData.h
        weatherSensor.h
        weatherSensor.cpp
)

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(WeatherSensor_Qt
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )
else()
    if(ANDROID)
        add_library(WeatherSensor_Qt SHARED
            ${PROJECT_SOURCES}
        )
    else()
        add_executable(WeatherSensor_Qt
            ${PROJECT_SOURCES}
        )
    endif()
endif()

target_include_directories(WeatherSensor_Qt PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(WeatherSensor_Qt PRIVATE
  Qt${QT_VERSION_MAJOR}::Widgets
  Qt${QT_VERSION_MAJOR}::SerialPort
  ${SQLITECPP_LIBRARY}
  ${SQLITE3_LIBRARY}
)

add_custom_command(TARGET WeatherSensor_Qt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config.json"
        "$<TARGET_FILE_DIR:WeatherSensor_Qt>/config.json"
)

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.WeatherSensor_Qt)
endif()
set_target_properties(WeatherSensor_Qt PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS WeatherSensor_Qt
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(FILES config.json DESTINATION ${CMAKE_INSTALL_BINDIR})

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(WeatherSensor_Qt)
endif()

option(WEATHER_SENSOR_TESTS "Build sensor replay tests" OFF)
if(WEATHER_SENSOR_TESTS)
    enable_testing()
    add_executable(sensor_test sensor_test.cpp weatherSensor.cpp repo.cpp appConfig.cpp)
    target_include_directories(sensor_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(sensor_test PRIVATE Qt${QT_VERSION_MAJOR}::SerialPort
                          ${SQLITECPP_LIBRARY} ${SQLITE3_LIBRARY})
    add_test(NAME sensor_replay COMMAND sensor_test)
endif()
