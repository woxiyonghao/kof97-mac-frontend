cmake_minimum_required(VERSION 3.10)
project(KOF97_Emulator)

set(CMAKE_CXX_STANDARD 17)

# Find SDL2
find_package(SDL2 REQUIRED)

# Generate a macOS .app bundle
add_executable(KOF97 MACOSX_BUNDLE main.cpp)

# Include directories
target_include_directories(KOF97 PRIVATE ${SDL2_INCLUDE_DIRS})

# Link libraries
target_link_libraries(KOF97 PRIVATE ${SDL2_LIBRARIES} dl)

# Copy ROMs and Core into the .app bundle's Resources folder
add_custom_command(TARGET KOF97 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/KOF97.app/Contents/Resources
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/fbneo_libretro.dylib
        ${CMAKE_CURRENT_SOURCE_DIR}/kof97.zip
        ${CMAKE_CURRENT_SOURCE_DIR}/neogeo.zip
        ${CMAKE_CURRENT_BINARY_DIR}/KOF97.app/Contents/Resources/
    
    # Run macdeploy script to bundle dynamic libraries
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/macdeploy.sh ${CMAKE_CURRENT_BINARY_DIR}/KOF97.app
)
