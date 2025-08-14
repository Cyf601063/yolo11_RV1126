
#ifndef _POSTPROCESS_H_
#define _POSTPROCESS_H_

#include <stdint.h>      // 基础整型定义
#include <vector>        // C++标准库容器
#include "rknn_api.h"   // RKNN推理相关API
#include "common.h"     // 通用结构体与工具函数
#include "image_utils.h"// 图像处理相关工具

#define OBJ_NAME_MAX_SIZE 64      // 类别名称最大长度
#define OBJ_NUMB_MAX_SIZE 128     // 检测结果最大数量
#define OBJ_CLASS_NUM 80          // COCO类别数量
#define NMS_THRESH 0.45           // NMS阈值
#define BOX_THRESH 0.4            // 检测置信度阈值

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief YOLO11检测框结构体
 */
typedef struct {
    float x;        /**< 检测框中心点x坐标 */
    float y;        /**< 检测框中心点y坐标 */
    float w;        /**< 检测框宽度 */
    float h;        /**< 检测框高度 */
    float prob;     /**< 置信度 */
    int   class_id; /**< 类别ID */
} yolo_box_t;

/**
 * @brief YOLO11后处理函数
 * @param predictions 模型输出预测结果
 * @param num 预测框数量
 * @param boxes 检测框输出数组
 * @param max_boxes 最大检测框数量
 * @param conf_threshold 置信度阈值
 * @param nms_threshold NMS阈值
 * @return 实际检测框数量
 */
int yolo_postprocess(const float* predictions, int num, yolo_box_t* boxes, int max_boxes, float conf_threshold, float nms_threshold);

#ifdef __cplusplus
}
#endif


/**
 * @brief 单个目标检测结果结构体
 */
typedef struct {
    image_rect_t box;   /**< 检测框坐标 */
    float prop;         /**< 置信度 */
    int cls_id;         /**< 类别ID */
} object_detect_result;

/**
 * @brief 目标检测结果列表结构体
 */
typedef struct {
    int id;                                 /**< 检测帧ID */
    int count;                              /**< 检测目标数量 */
    object_detect_result results[OBJ_NUMB_MAX_SIZE]; /**< 检测结果数组 */
} object_detect_result_list;

/**
 * @brief RKNN应用上下文结构体（前置声明）
 */
typedef struct rknn_app_context_t rknn_app_context_t;

/**
 * @brief 初始化后处理
 * @return 0成功，-1失败
 */
int init_post_process();

/**
 * @brief 释放后处理相关资源
 */
void deinit_post_process();

/**
 * @brief COCO类别ID转名称
 * @param cls_id 类别ID
 * @return 类别名称字符串
 */
char *coco_cls_to_name(int cls_id);

/**
 * @brief YOLO11主后处理接口
 * @param app_ctx RKNN应用上下文
 * @param outputs 模型输出
 * @param letter_box 缩放/填充信息
 * @param conf_threshold 置信度阈值
 * @param nms_threshold NMS阈值
 * @param od_results 检测结果输出
 * @return 0成功，-1失败
 */
int post_process(rknn_app_context_t *app_ctx, void *outputs, letterbox_t *letter_box, float conf_threshold, float nms_threshold, object_detect_result_list *od_results);

/**
 * @brief 释放后处理资源
 */
void deinitPostProcess();

#endif // _POSTPROCESS_H_
