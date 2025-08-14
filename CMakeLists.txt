# @author        Liang Huanyan
# @email         lianghuanyan@alientek.com
# http://www.openedv.com/forum.php

cmake_minimum_required(VERSION 3.8)
project(yolov11_object_recognize)
message(STATUS "cmake version ${CMAKE_VERSION}")

set(TOOLCHAIN_DIR /opt/atk-dlrv1126-toolchain)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_DIR}/usr/bin/arm-linux-gnueabihf-g++)
set(CMAKE_C_COMPILER ${TOOLCHAIN_DIR}/usr/bin/arm-linux-gnueabihf-gcc)
set(SYSROOT ${TOOLCHAIN_DIR}/arm-buildroot-linux-gnueabihf/sysroot/usr/include)
set(CMAKE_SYSROOT ${TOOLCHAIN_DIR}/arm-buildroot-linux-gnueabihf/sysroot)
set(CMAKE_CXX_STANDARD 11)

add_definitions(-g -O -funwind-tables -rdynamic)
add_definitions(-Wno-write-strings -Wno-return-type)

set(OPENCV_LIBS opencv_core opencv_imgcodecs opencv_imgproc opencv_features2d opencv_flann opencv_highgui opencv_freetype)
set(RKNN_LIBS easymedia rga rkaiq rknn_api sample_common_isp)

# 本地头文件和库
include_directories(${CMAKE_CURRENT_SOURCE_DIR})
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include/3rdparty)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include/3rdparty/drm/include/libdrm)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include/3rdparty/rga/include)
link_directories(${CMAKE_CURRENT_SOURCE_DIR}/lib)
link_directories(${CMAKE_CURRENT_SOURCE_DIR}/librtsp)

# 交叉编译sysroot头文件
include_directories(${SYSROOT})
include_directories(${SYSROOT}/rga)
include_directories(${SYSROOT}/easymedia)
include_directories(${SYSROOT}/rkaiq/uAPI)
include_directories(${SYSROOT}/rkaiq/xcore)
include_directories(${SYSROOT}/rkaiq/algos)
include_directories(${SYSROOT}/rkaiq/common)
include_directories(${SYSROOT}/rkaiq/iq_parser)
include_directories(${SYSROOT}/rknn)

# librtsp头文件
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/librtsp)

add_definitions(-DRKAIQ)
add_definitions(-DRKNPU1)


add_executable(atk_yolo11_object_recognize
    atk_yolo11_object_recognize.cpp
    yolo11.cc
    postprocess.cc
    drm_func.c
    rga_func.c
)

target_link_libraries(atk_yolo11_object_recognize
    ${OPENCV_LIBS}
    ${RKNN_LIBS}
    rtsp
    pthread
    dl
    rga
    drm
)
