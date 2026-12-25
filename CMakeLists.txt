cmake_minimum_required(VERSION 3.16)
project(mygame C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(mygame main.c world.c render.c)

if(MSVC)
    target_compile_options(mygame PRIVATE /W4 /WX)
else()
    target_compile_options(mygame PRIVATE -Wall -Wextra -Werror)
endif()
