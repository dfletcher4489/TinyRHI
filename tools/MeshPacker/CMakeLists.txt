cmake_minimum_required(VERSION 3.25)

set(CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION_MAJOR 10)

set (PROJECT_NAME "MeshPacker")

file(GLOB APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")
file(MAKE_DIRECTORY ${CMAKE_SOURCE_DIR}/tooloutput/${PROJECT_NAME})


add_executable(${PROJECT_NAME} ${APP_SOURCES})

target_link_libraries(${PROJECT_NAME} PRIVATE Core)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}
        PREFIX "Source Files"
        FILES ${APP_SOURCES}
    )

add_custom_command(
TARGET ${PROJECT_NAME}    
POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${PROJECT_NAME}> "${CMAKE_SOURCE_DIR}/tooloutput/${PROJECT_NAME}/" 
COMMENT "Copied MeshPacker tool output"
)
