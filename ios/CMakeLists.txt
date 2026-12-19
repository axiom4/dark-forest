# Dark Forest for iPhone and iPad: an Xcode project from CMake. Needs deps/SDL (see the README).
#   cmake -S ios -B build/ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64
#   cmake --build build/ios --config Debug -- CODE_SIGNING_ALLOWED=NO
# For a device: -DCMAKE_OSX_SYSROOT=iphoneos and your team in Xcode (Signing & Capabilities).
cmake_minimum_required(VERSION 3.22)
project(darkforest C)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(${ROOT}/deps/SDL SDL EXCLUDE_FROM_ALL)
file(GLOB SRC CONFIGURE_DEPENDS ${ROOT}/src/*.c)
list(FILTER SRC EXCLUDE REGEX "/(xr|android)\\.c$")
# the assets/ folder goes into the bundle as it is; the GL shaders are inside the code, the GPU ones are in assets/shaders
file(GLOB_RECURSE ASSETS RELATIVE ${ROOT} ${ROOT}/assets/*)
foreach(a ${ASSETS})
  get_filename_component(dir ${a} DIRECTORY)
  set_source_files_properties(${ROOT}/${a} PROPERTIES MACOSX_PACKAGE_LOCATION ${dir})
endforeach()
list(TRANSFORM ASSETS PREPEND ${ROOT}/)
# the app icon: a catalog that Xcode compiles into the bundle (made by tools/make_icon.py)
set(ICONS ${CMAKE_CURRENT_SOURCE_DIR}/Assets.xcassets)
set_source_files_properties(${ICONS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(darkforest MACOSX_BUNDLE ${SRC} ${ASSETS} ${ICONS})
target_include_directories(darkforest PRIVATE ${ROOT}/include)
target_compile_options(darkforest PRIVATE -O2 -Wall -Wextra -Wno-missing-field-initializers)
target_link_libraries(darkforest PRIVATE SDL3::SDL3 z m)
set_target_properties(darkforest PROPERTIES
  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in
  MACOSX_BUNDLE_GUI_IDENTIFIER org.darkforest.mobile
  MACOSX_BUNDLE_BUNDLE_NAME "Dark Forest"
  MACOSX_BUNDLE_BUNDLE_VERSION 1
  MACOSX_BUNDLE_SHORT_VERSION_STRING 1.0
  XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
  XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
  XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET 15.0
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER org.darkforest.mobile)
