cmake_minimum_required(VERSION 4.1)
project(lab3)

set(CMAKE_CXX_STANDARD 17)

set(LAB3_BOOST_ROOT "C:/boost_1_87_0")
set(LAB3_BOOST_LIB_DIR "${LAB3_BOOST_ROOT}/stage/lib")

function(lab3_configure_target name)
    target_include_directories(${name} PRIVATE "${LAB3_BOOST_ROOT}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_directories(${name} PRIVATE "${LAB3_BOOST_LIB_DIR}")
    target_link_libraries(${name} PRIVATE
            libboost_system-mgw13-mt-x64-1_87.a
    )
    if (WIN32)
        target_link_libraries(${name} PRIVATE ws2_32 mswsock)
    endif ()
    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND WIN32)
        target_link_options(${name} PRIVATE
                -static-libgcc
                -static-libstdc++
                -Wl,-Bstatic
                -lwinpthread
                -Wl,-Bdynamic)
    endif ()
    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${name} PRIVATE
                -finput-charset=UTF-8
                -fexec-charset=UTF-8)
    elseif (MSVC)
        target_compile_options(${name} PRIVATE /utf-8)
    endif ()
endfunction()

add_executable(lab3_server main_server.cpp server.cpp)
lab3_configure_target(lab3_server)

add_executable(lab3_client main_client.cpp client.cpp)
lab3_configure_target(lab3_client)

add_executable(lab3_task4_server main_task4_server.cpp server_task4.cpp)
lab3_configure_target(lab3_task4_server)
# Проверка асинхронности task4: в server_task4.cpp включает sleep(3s) и лог std::this_thread::get_id().
# После демонстрации удалите следующую строку или замените на LAB3_TASK4_ASYNC_VERIFY=0.
target_compile_definitions(lab3_task4_server PRIVATE LAB3_TASK4_ASYNC_VERIFY=1)
