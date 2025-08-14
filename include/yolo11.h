#ifndef _YOLO11_H_
#define _YOLO11_H_

#include <stdint.h>           // 基础整型类型定义
#include <im2d.h>             // RGA硬件加速图像处理接口
#include <opencv2/opencv.hpp> // OpenCV图像处理库
#include "rknn_api.h"         // RKNN推理相关API
#include "common.h"           // 通用结构体与工具函数
#include "image_utils.h"      // 图像处理工具函数
#include "rga_func.h"         // RGA相关功能封装
#include "postprocess.h"      // YOLO后处理相关接口

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化YOLO11模型
 * @param model_path 模型文件路径
 */
void yolo11_init(const char* model_path);

/**
 * @brief YOLO11模型推理
 * @param input_image 输入图像数据
 * @param width 图像宽度
 * @param height 图像高度
 */
void yolo11_inference(const unsigned char* input_image, int width, int height);

/**
 * @brief 释放YOLO11模型资源
 */
void yolo11_release();


/**
 * @brief letterbox预处理（RGA硬件加速版）
 * @param src 源图像RGA缓冲区
 * @param dst 目标图像RGA缓冲区
 * @param meta 缩放/填充信息结构体
 * @return 0成功，-1失败
 */
int letterbox(rga_buffer_t src, rga_buffer_t dst, letterbox_t* meta);

/**
 * @brief 打印RKNN张量属性信息（调试用）
 * @param attr 张量属性结构体指针
 */
void printRKNNTensor(rknn_tensor_attr *attr);

/**
 * @brief RKNN应用上下文结构体（前置声明）
 */
typedef struct rknn_app_context_t rknn_app_context_t;

/**
 * @brief RKNN应用上下文结构体定义
 */
struct rknn_app_context_t {
    rknn_context rknn_ctx;                /**< RKNN句柄 */
    rknn_input_output_num io_num;         /**< 输入输出数量 */
    rknn_tensor_attr* input_attrs;        /**< 输入张量属性 */
    rknn_tensor_attr* output_attrs;       /**< 输出张量属性 */
#if defined(ZERO_COPY)
    rknn_tensor_mem* input_mems[1];       /**< 零拷贝输入内存 */
    rknn_tensor_mem* output_mems[9];      /**< 零拷贝输出内存 */
    rknn_tensor_attr* input_native_attrs; /**< 原生输入属性 */
    rknn_tensor_attr* output_native_attrs;/**< 原生输出属性 */
#endif
    int model_channel;                    /**< 模型通道数 */
    int model_width;                      /**< 模型宽度 */
    int model_height;                     /**< 模型高度 */
    bool is_quant;                        /**< 是否量化模型 */
};

/**
 * @brief 初始化YOLO11模型
 * @param model_path 模型文件路径
 * @param app_ctx RKNN应用上下文
 * @return 0成功，-1失败
 */
int init_yolo11_model(const char* model_path, rknn_app_context_t* app_ctx);

/**
 * @brief 释放YOLO11模型资源
 * @param app_ctx RKNN应用上下文
 * @return 0成功
 */
int release_yolo11_model(rknn_app_context_t* app_ctx);

/**
 * @brief YOLO11模型推理主流程
 * @param app_ctx RKNN应用上下文
 * @param img 输入图像
 * @param od_results 检测结果输出
 * @param pre_allocated_buffer 预分配输入缓冲区
 * @return 0成功，-1失败
 */
int inference_yolo11_model(rknn_app_context_t* app_ctx, image_buffer_t* img, object_detect_result_list* od_results, unsigned char* pre_allocated_buffer);

/**
 * @brief 获取最后一次纯推理时间（毫秒）
 * @return 上一次rknn_run的耗时（ms）
 */
double get_last_inference_time_ms(void);

/**
 * @brief 分配模型输入缓冲区
 * @param width 宽度
 * @param height 高度
 * @param channel 通道数
 * @return 缓冲区指针
 */
unsigned char* allocate_model_input_buffer(int width, int height, int channel);

/**
 * @brief 释放模型输入缓冲区
 * @param buffer 缓冲区指针的指针
 */
void release_model_input_buffer(unsigned char** buffer);

/**
 * @brief 初始化OpenCV Mat对象
 * @param mat Mat对象
 * @param width 宽度
 * @param height 高度
 */
void init_cv_mat(cv::Mat& mat, int width, int height);

/**
 * @brief 更新推理帧率统计
 * @param recent_times 最近推理时间数组
 * @param index 当前索引
 * @param new_time 新推理时间
 * @param fps_out 输出帧率
 */
void update_inference_fps(double* recent_times, int* index, double new_time, float* fps_out);

/**
 * @brief 打印检测结果
 * @param result 检测结果列表
 */
void print_detect_result(const object_detect_result_list* result);

/**
 * @brief 在Mat上绘制检测结果
 * @param mat OpenCV Mat对象
 * @param result 检测结果列表
 * @param video_width 视频宽度
 * @param video_height 视频高度
 */
void draw_detect_result(cv::Mat& mat, const object_detect_result_list* result, int video_width, int video_height);

#ifdef __cplusplus
}
#endif

#endif // _YOLO11_H_