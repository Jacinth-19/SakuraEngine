# CMake toolchain for building the engine with the Android NDK without Gradle.
#
#   cmake -B build/android-arm64 -S . \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-android.cmake \
#         -DSAKURA_ANDROID_ABI=arm64-v8a
#   cmake --build build/android-arm64
#
# Gradle does not use this file: AGP passes the NDK's own android.toolchain.cmake, which is why the
# project does not require it. This exists so the engine can be built on a machine with only the NDK.
set(CMAKE_SYSTEM_NAME Android)
set(CMAKE_SYSTEM_VERSION 26 CACHE STRING "Android API level (26 = Android 8.0)")
set(SAKURA_ANDROID_ABI "arm64-v8a" CACHE STRING "Android ABI: arm64-v8a, armeabi-v7a, x86_64, x86")
set(CMAKE_ANDROID_ARCH_ABI ${SAKURA_ANDROID_ABI})
if(DEFINED ENV{ANDROID_NDK_HOME})
    set(CMAKE_ANDROID_NDK $ENV{ANDROID_NDK_HOME} CACHE PATH "Android NDK root")
endif()
set(CMAKE_ANDROID_STL c++_static)
set(CMAKE_ANDROID_EXCEPTIONS ON)
set(CMAKE_ANDROID_RTTI ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
