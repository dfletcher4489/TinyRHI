
cmake_minimum_required(VERSION 3.25)

set(CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION_MAJOR 10)

set (PROJECT_NAME "SMBReader")

set (APP_INCLUDES 
"${CMAKE_CURRENT_SOURCE_DIR}/include/" 
"${CMAKE_CURRENT_SOURCE_DIR}/smb/include/"
"${CMAKE_CURRENT_SOURCE_DIR}/shaders/include/"
)

file(GLOB APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/smb/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")
file(GLOB APP_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/smb/include/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/include/*.iglsl")
file(GLOB GLOBAL_SHADERS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/layouts/*.sgr" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert" 
                         "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.comp" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag" 
                         "${CMAKE_CURRENT_SOURCE_DIR}/shaders/include/*.iglsl")

file(MAKE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/shaders/compiled)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/assets)

file(GLOB GLOBAL_PIPELINE_LAYOUTS "${CMAKE_CURRENT_SOURCE_DIR}/pipelineLayout/*.pld")

file(GLOB GLOBAL_ATTACHMENT_LAYOUTS "${CMAKE_CURRENT_SOURCE_DIR}/attachmentdescriptions/*.adf")

add_executable(${PROJECT_NAME} ${APP_SOURCES} ${APP_HEADERS} ${GLOBAL_SHADERS} ${GLOBAL_PIPELINE_LAYOUTS} ${GLOBAL_ATTACHMENT_LAYOUTS})
add_dependencies(${PROJECT_NAME} MeshPacker)

target_include_directories (${PROJECT_NAME} PRIVATE ${APP_INCLUDES})
target_link_libraries(${PROJECT_NAME} PRIVATE Core)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}
        PREFIX "Header Files"
        FILES ${APP_HEADERS}
    )

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}
        PREFIX "Source Files"
        FILES ${APP_SOURCES}
    )

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}
        PREFIX "Pipeline Layouts"
        FILES ${GLOBAL_PIPELINE_LAYOUTS}
    )

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}
        PREFIX "Attachment Descriptions"
        FILES ${GLOBAL_ATTACHMENT_LAYOUTS}
    )

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/shaders
        PREFIX "Shaders"
        FILES ${GLOBAL_SHADERS}
    )

if (WIN32)

    set_property(TARGET ${PROJECT_NAME} PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

    set_property(TARGET ${PROJECT_NAME} PROPERTY VS_DEBUGGER_COMMAND_ARGUMENTS "-d \"${CMAKE_SOURCE_DIR}/steefnew.smb\"")

    set_source_files_properties(${GLOBAL_SHADERS} PROPERTIES VS_TOOL_OVERRIDE "EmbeddedResource")

    set_property(SOURCE ${GLOBAL_SHADERS} PROPERTY VS_SETTINGS "ExcludedFromBuild=false")

    set_source_files_properties(${GLOBAL_PIPELINE_LAYOUTS} PROPERTIES VS_TOOL_OVERRIDE "EmbeddedResource")

    set_property(SOURCE ${GLOBAL_PIPELINE_LAYOUTS} PROPERTY VS_SETTINGS "ExcludedFromBuild=false")

    set_source_files_properties(${GLOBAL_ATTACHMENT_LAYOUTS} PROPERTIES VS_TOOL_OVERRIDE "EmbeddedResource")

    set_property(SOURCE ${GLOBAL_ATTACHMENT_LAYOUTS} PROPERTY VS_SETTINGS "ExcludedFromBuild=false")

    add_custom_command(
        TARGET ${PROJECT_NAME}    
        PRE_BUILD
        COMMAND cmd /c "shadercompile.bat"
        VERBATIM
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        DEPENDS ${GLOBAL_SHADERS}
        COMMENT "Running shader compile"
    )

    add_custom_command(
        TARGET ${PROJECT_NAME}    
        PRE_BUILD
        COMMAND cmd /c "assetpacker.bat" "${CMAKE_SOURCE_DIR}/tooloutput/MeshPacker/MeshPacker.exe"
        VERBATIM
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        DEPENDS MeshPacker
        COMMENT "Running asset packer"
    )

endif()




add_custom_command(
TARGET ${PROJECT_NAME}    
POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compiled/" "${CMAKE_CURRENT_BINARY_DIR}"
COMMENT "Copied compile shaders"
)

add_custom_command(
TARGET ${PROJECT_NAME}    
POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/shaders/layouts/" "${CMAKE_CURRENT_BINARY_DIR}"
COMMENT "Copied shader layouts"
)

add_custom_command(
TARGET ${PROJECT_NAME}    
POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/pipelinelayout/" "${CMAKE_CURRENT_BINARY_DIR}"
COMMENT "Copied pipeline layouts"
)

add_custom_command(
TARGET ${PROJECT_NAME}    
POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/attachmentdescriptions/" "${CMAKE_CURRENT_BINARY_DIR}"
COMMENT "Copied Attachment Descriptions"
)

add_custom_command(
TARGET ${PROJECT_NAME}    
POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/" "${CMAKE_CURRENT_BINARY_DIR}"
COMMENT "Copied Assets"
)