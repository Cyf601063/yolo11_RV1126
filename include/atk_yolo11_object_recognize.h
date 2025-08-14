#ifndef _ATK_YOLO11_OBJECT_RECOGNIZE_H_
#define _ATK_YOLO11_OBJECT_RECOGNIZE_H_

#include <assert.h>          // 断言宏
#include <fcntl.h>           // 文件控制选项
#include <getopt.h>          // 命令行参数解析
#include <signal.h>          // 信号处理
#include <stdbool.h>         // 布尔类型定义
#include <stdio.h>           // 标准输入输出
#include <stdlib.h>          // 标准库函数
#include <string.h>          // 字符串操作
#include <time.h>            // 时间函数
#include <unistd.h>          // UNIX标准定义
#include <math.h>            // 数学函数
#include <pthread.h>         // POSIX线程
#include <malloc.h>          // 内存分配
#include <dlfcn.h>           // 动态链接库操作

// Windows兼容性定义
#define _BASETSD_H

#include "im2d.h"            // RK图像2D处理库
#include "rga.h"             // RK图形加速器
#include "drm_func.h"        // DRM显示功能
#include "rga_func.h"        // RGA功能函数
#include "rknn_api.h"        // RKNN神经网络推理API
#include "rkmedia_api.h"     // RK媒体处理API
#include "rkmedia_venc.h"    // RK视频编码器
#include "postprocess.h"     // YOLO11后处理
#include "sample_common.h"   // 通用示例函数
#include "opencv2/opencv.hpp"  // OpenCV计算机视觉库
#include "librtsp/rtsp_demo.h" // RTSP视频流推送库

using namespace cv;

/**
 * @brief RTSP推流服务句柄
 */
rtsp_demo_handle g_rtsplive = NULL;

/**
 * @brief RTSP会话句柄
 */
static rtsp_session_handle g_rtsp_session;

/**
 * @brief 程序退出标志
 */
static bool quit = false; 

/**
 * @brief 显示屏宽度
 */
extern int disp_width;

/**
 * @brief 显示屏高度  
 */
extern int disp_height;

/**
 * @brief 视频流宽度
 */
extern RK_U32 video_width;

/**
 * @brief 视频流高度
 */
extern RK_U32 video_height;

/**
 * @brief 加载RKNN模型文件
 * @param filename RKNN模型文件路径
 * @param model_size 返回模型文件大小的指针
 * @return unsigned char* 成功返回模型数据指针，失败返回NULL
 */
static unsigned char *load_model(const char *filename, int *model_size);

/**
 * @brief RKMedia + RKNN推理主线程函数
 * @param args 线程参数指针
 * @return void* 线程返回值
 */
void *rkmedia_rknn_thread(void *args);

/**
 * @brief 视频编码和RTSP推流线程函数  
 * @param args 线程参数指针
 * @return void* 线程返回值
 */
void *venc_rtsp_thread(void *args);

#endif