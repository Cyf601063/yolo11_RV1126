#include <stdio.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <opencv2/opencv.hpp>
#include "include/yolo11.h"
#include "rga_func.h"
#include "im2d.h"
/**
 * @brief 读取整个文件内容到内存
 * @param path 文件路径
 * @param out_data 返回数据指针
 * @return 文件大小，失败返回-1
 */
int read_data_from_file(const char *path, char **out_data)
{
    FILE *fp = fopen(path, "rb");
    if(fp == NULL) {
        printf("fopen %s fail!\n", path);
        return -1;
    }
    fseek(fp, 0, SEEK_END);
    int file_size = ftell(fp);
    char *data = (char *)malloc(file_size+1);
    data[file_size] = 0;
    fseek(fp, 0, SEEK_SET);
    if(file_size != fread(data, 1, file_size, fp)) {
        printf("fread %s fail!\n", path);
        free(data);
        fclose(fp);
        return -1;
    }
    if(fp) {
        fclose(fp);
    }
    *out_data = data;
    return file_size;
}

/**
 * @brief 计算图像缓冲区所需的字节数
 * @param image 图像缓冲区描述结构体指针
 * @return 图像数据大小（字节），失败返回-1
 */
int get_image_size(image_buffer_t* image)
{
    if (!image) {
        return -1;
    }
    int size = 0;
    switch (image->format) {
        case IMAGE_FORMAT_GRAY8:
            size = image->width * image->height;
            break;
        case IMAGE_FORMAT_RGB888:
            size = image->width * image->height * 3;
            break;
        case IMAGE_FORMAT_RGBA8888:
            size = image->width * image->height * 4;
            break;
        case IMAGE_FORMAT_YUV420SP_NV12:
        case IMAGE_FORMAT_YUV420SP_NV21:
            size = image->width * image->height * 3 / 2;
            break;
        default:
            size = image->width * image->height * 3; // 默认按RGB888处理
            break;
    }
    return size;
}

/**
 * @brief 打印张量信息
 * @param attr 张量属性结构体指针
 */
void printRKNNTensor(rknn_tensor_attr *attr)
{
    printf("index=%d name=%s n_dims=%d dims=[%d %d %d %d] n_elems=%d size=%d fmt=%d type=%d qnt_type=%d fl=%d zp=%d scale=%f\n",
           attr->index, attr->name, attr->n_dims, attr->dims[3], attr->dims[2],
           attr->dims[1], attr->dims[0], attr->n_elems, attr->size, 0, attr->type,
           attr->qnt_type, attr->fl, attr->zp, attr->scale);
}

/**
 * @brief letterbox图像处理
 * @param src 源图像缓冲区
 * @param dst 目标图像缓冲区
 * @param meta 预处理元信息
 * @return 0表示成功，-1表示失败
 */
int letterbox(rga_buffer_t src, rga_buffer_t dst, letterbox_t* meta)
{
    IM_STATUS ret;
    im_rect src_rect, dst_rect;
    memset(&src_rect, 0, sizeof(im_rect));
    memset(&dst_rect, 0, sizeof(im_rect));

    // 1. 计算缩放比例和padding
    float r_w = (float)dst.width / src.width;
    float r_h = (float)dst.height / src.height;
    float r = r_w < r_h ? r_w : r_h; // 选择较小的缩放比例以保持宽高比

    int new_w = (int)round(src.width * r);
    int new_h = (int)round(src.height * r);
    
    meta->scale = r;
    meta->x_pad = (dst.width - new_w) / 2;
    meta->y_pad = (dst.height - new_h) / 2;

     // 2. 使用RGA硬件加速填充 
    ret = imfill(dst, dst_rect, 0x727272); 
    if (ret != IM_STATUS_SUCCESS) {
        printf("ERROR:imfill failed: %s\n", imStrError(ret));
        return -1;
    }

    // 3. 计算源图像和目标图像上的矩形区域
    src_rect.x = 0;
    src_rect.y = 0;
    src_rect.width = src.width;
    src_rect.height = src.height;

    dst_rect.x = meta->x_pad;
    dst_rect.y = meta->y_pad;
    dst_rect.width = new_w;
    dst_rect.height = new_h;

    // 4. 使用RGA将源图像缩放并放置到目标图像的指定位置
    ret = improcess(src, dst, dst, src_rect, dst_rect, dst_rect, 0);
    if (ret != IM_STATUS_SUCCESS) {
        printf("ERROR:improcess failed: %s\n", imStrError(ret));
        return -1;
    }

    return 0;
}

/**
 * @brief 分配模型输入缓冲区
 * @param width 图像宽度
 * @param height 图像高度
 * @param channel 图像通道数
 * @return 分配的缓冲区指针，失败返回NULL
 */
unsigned char* allocate_model_input_buffer(int width, int height, int channel) {
    int size = width * height * channel;
    unsigned char* buffer = (unsigned char*)malloc(size);
    return buffer;
}

/**
 * @brief 释放模型输入缓冲区
 * @param buffer 缓冲区指针的地址
 * @return 无
 */
void release_model_input_buffer(unsigned char** buffer) {
    if (buffer && *buffer) {
        free(*buffer);
        *buffer = NULL;
    }
}

/**
 * @brief 初始化OpenCV矩阵
 * @param mat OpenCV矩阵引用
 * @param width 图像宽度
 * @param height 图像高度
 */
void init_cv_mat(cv::Mat& mat, int width, int height) {
    mat = cv::Mat(height, width, CV_8UC3);
}

/**
 * @brief 更新推理FPS
 * @param recent_times 存储最近推理时间的数组
 * @param index 当前时间索引
 * @param new_time 新的推理时间
 * @param fps_out 输出的FPS值
 */
void update_inference_fps(double* recent_times, int* index, double new_time, float* fps_out) {
    recent_times[*index] = new_time;
    *index = (*index + 1) % 16;
    if ((*index) % 16 == 0) {
        double avg = 0.0;
        for (int i = 0; i < 16; i++) avg += recent_times[i];
        avg /= 16.0;
        if (avg > 0) *fps_out = 1000.0f / avg;
    }
}

// 全局变量：存储最后一次推理的纯模型时间（毫秒）
static double g_last_pure_inference_time_ms = 0.0;

/**
 * @brief 获取最后一次纯推理时间（毫秒）
 * @return 上一次rknn_run的耗时（ms）
 */
extern "C" double get_last_inference_time_ms() {
    return g_last_pure_inference_time_ms;
}

/**
 * @brief 获取张量格式字符串
 * @param fmt 张量格式
 * @return 格式字符串
 */
static const char* get_format_string(rknn_tensor_format fmt)
{
    switch(fmt) {
        case RKNN_TENSOR_NHWC:
            return "NHWC";
        case RKNN_TENSOR_NCHW:
            return "NCHW";
        default:
            return "UNKNOWN";
    }
}

/**
 * @brief 获取张量类型字符串
 * @param type 张量类型
 * @return 类型字符串
 */
static const char* get_type_string(rknn_tensor_type type)
{
    switch(type) {
        case RKNN_TENSOR_FLOAT32:
            return "FLOAT32";
        case RKNN_TENSOR_FLOAT16:
            return "FLOAT16";
        case RKNN_TENSOR_INT8:
            return "INT8";
        case RKNN_TENSOR_UINT8:
            return "UINT8";
        case RKNN_TENSOR_INT16:
            return "INT16";
        default:
            return "UNKNOWN";
    }
}

/**
 * @brief 获取张量量化类型字符串
 * @param qnt_type 张量量化类型
 * @return 量化类型字符串
 */
static const char* get_qnt_type_string(rknn_tensor_qnt_type qnt_type)
{
    switch(qnt_type) {
        case RKNN_TENSOR_QNT_NONE:
            return "NONE";
        case RKNN_TENSOR_QNT_DFP:
            return "DFP";
        case RKNN_TENSOR_QNT_AFFINE_ASYMMETRIC:
            return "AFFINE";
        default:
            return "UNKNOWN";
    }
}

/**
 * @brief 打印张量属性
 * @param attr 张量属性结构体指针
 */
static void dump_tensor_attr(rknn_tensor_attr *attr)
{
    printf("  index=%d, name=%s, n_dims=%d, dims=[%d, %d, %d, %d], n_elems=%d, size=%d, fmt=%s, type=%s, qnt_type=%s, "
           "zp=%d, scale=%f\n",
           attr->index, attr->name, attr->n_dims, attr->dims[3], attr->dims[2], attr->dims[1], attr->dims[0],
           attr->n_elems, attr->size, get_format_string(attr->fmt), get_type_string(attr->type),
           get_qnt_type_string(attr->qnt_type), attr->zp, attr->scale);
}

/**
 * @brief 初始化YOLO11模型，加载模型并获取输入输出信息
 * @param model_path 模型文件路径
 * @param app_ctx 上下文结构体指针
 * @return 0成功，-1失败
 */
int init_yolo11_model(const char *model_path, rknn_app_context_t *app_ctx)
{
    int ret;
    int model_len = 0;
    char *model;
    rknn_context ctx = 0;

    // Load RKNN Model
    model_len = read_data_from_file(model_path, &model);
    if (model == NULL)
    {
        printf("load_model fail!\n");
        return -1;
    }

    ret = rknn_init(&ctx, model, model_len, 0);
    free(model);
    if (ret < 0)
    {
        printf("rknn_init fail! ret=%d\n", ret);
        return -1;
    }

    // 获取模型输入输出数量
    rknn_input_output_num io_num;
    ret = rknn_query(ctx, RKNN_QUERY_IN_OUT_NUM, &io_num, sizeof(io_num));
    if (ret != RKNN_SUCC)
    {
        printf("rknn_query fail! ret=%d\n", ret);
        return -1;
    }

    // 获取模型输入信息
    rknn_tensor_attr input_attrs[io_num.n_input];
    memset(input_attrs, 0, sizeof(input_attrs));
    for (int i = 0; i < io_num.n_input; i++)
    {
        input_attrs[i].index = i;
        ret = rknn_query(ctx, RKNN_QUERY_INPUT_ATTR, &(input_attrs[i]), sizeof(rknn_tensor_attr));
        if (ret != RKNN_SUCC)
        {
            printf("rknn_query fail! ret=%d\n", ret);
            return -1;
        }
    // 打印输入张量信息
    printRKNNTensor(&(input_attrs[i]));
    }

    // 获取模型输出信息
    rknn_tensor_attr output_attrs[io_num.n_output];
    memset(output_attrs, 0, sizeof(output_attrs));
    for (int i = 0; i < io_num.n_output; i++)
    {
        output_attrs[i].index = i;
        ret = rknn_query(ctx, RKNN_QUERY_OUTPUT_ATTR, &(output_attrs[i]), sizeof(rknn_tensor_attr));
        if (ret != RKNN_SUCC)
        {
            printf("rknn_query fail! ret=%d\n", ret);
            return -1;
        }
    // 打印输出张量信息
    printRKNNTensor(&(output_attrs[i]));
    }

    app_ctx->rknn_ctx = ctx;

    if (output_attrs[0].qnt_type == RKNN_TENSOR_QNT_AFFINE_ASYMMETRIC && output_attrs[0].type == RKNN_TENSOR_UINT8)
    {
        app_ctx->is_quant = true;
    }
    else
    {
        app_ctx->is_quant = false;
    }

    app_ctx->io_num = io_num;
    app_ctx->input_attrs = (rknn_tensor_attr *)malloc(io_num.n_input * sizeof(rknn_tensor_attr));
    memcpy(app_ctx->input_attrs, input_attrs, io_num.n_input * sizeof(rknn_tensor_attr));
    app_ctx->output_attrs = (rknn_tensor_attr *)malloc(io_num.n_output * sizeof(rknn_tensor_attr));
    memcpy(app_ctx->output_attrs, output_attrs, io_num.n_output * sizeof(rknn_tensor_attr));

    if (input_attrs[0].fmt == RKNN_TENSOR_NCHW)
    {
        app_ctx->model_channel = input_attrs[0].dims[2];
        app_ctx->model_height = input_attrs[0].dims[1];
        app_ctx->model_width = input_attrs[0].dims[0];
    }
    else
    {
        app_ctx->model_height = input_attrs[0].dims[2];
        app_ctx->model_width = input_attrs[0].dims[1];
        app_ctx->model_channel = input_attrs[0].dims[0];
    }

    return 0;
}

/**
 * @brief 释放YOLO11模型相关资源
 * @param app_ctx 上下文结构体指针
 */
int release_yolo11_model(rknn_app_context_t *app_ctx)
{
    if (app_ctx->input_attrs != NULL)
    {
        free(app_ctx->input_attrs);
        app_ctx->input_attrs = NULL;
    }
    if (app_ctx->output_attrs != NULL)
    {
        free(app_ctx->output_attrs);
        app_ctx->output_attrs = NULL;
    }
    if (app_ctx->rknn_ctx != 0)
    {
        rknn_destroy(app_ctx->rknn_ctx);
        app_ctx->rknn_ctx = 0;
    }
    return 0;
}

/**
 * @brief YOLO11模型推理主流程
 * @param app_ctx 上下文结构体指针
 * @param img 输入图像
 * @param od_results 检测结果输出
 * @param pre_allocated_buffer 预分配的模型输入缓冲区
 * @return 0成功，-1失败
 */
int inference_yolo11_model(rknn_app_context_t *app_ctx, image_buffer_t *img, object_detect_result_list *od_results, unsigned char* pre_allocated_buffer)
{
    int ret;
    image_buffer_t dst_img;
    letterbox_t letter_box;
    rknn_input inputs[app_ctx->io_num.n_input];
// ===================== YOLO11模型推理主流程区 =====================
    rknn_output outputs[app_ctx->io_num.n_output];
    const float nms_threshold = NMS_THRESH;      
    const float box_conf_threshold = BOX_THRESH; 
    int bg_color = 114;

    if ((!app_ctx) || !(img) || (!od_results))
    {
        return -1;
    }

    memset(od_results, 0x00, sizeof(*od_results));
    memset(&letter_box, 0, sizeof(letterbox_t));
    memset(&dst_img, 0, sizeof(image_buffer_t));
    memset(inputs, 0, sizeof(inputs));
    memset(outputs, 0, sizeof(outputs));

    // 预处理
    dst_img.width = app_ctx->model_width;
    dst_img.height = app_ctx->model_height;
    dst_img.format = IMAGE_FORMAT_RGB888;
    dst_img.size = get_image_size(&dst_img);
    
    // 使用预分配的缓冲区，避免malloc/free
    if (pre_allocated_buffer == NULL) {
        printf("ERROR: pre_allocated_buffer is NULL!\n");
        return -1;
    }
    dst_img.virt_addr = pre_allocated_buffer;

    // 创建RGA buffer
    rga_buffer_t src_rga_buf, dst_rga_buf;
    
    // 从image_buffer_t转换为rga_buffer_t
    void* src_virt_addr = img->virt_addr;
    src_rga_buf = wrapbuffer_virtualaddr(src_virt_addr, img->width, img->height, RK_FORMAT_RGB_888);
    
    // 目标buffer使用malloc分配的内存
    dst_rga_buf = wrapbuffer_virtualaddr(dst_img.virt_addr, dst_img.width, dst_img.height, RK_FORMAT_RGB_888);
    
    // 使用统一的letterbox函数
    if (letterbox(src_rga_buf, dst_rga_buf, &letter_box) != 0) {
        printf("letterbox preprocess failed!\n");
        return -1;
    }

    // 设置输入数据
    inputs[0].index = 0;
    inputs[0].type = RKNN_TENSOR_UINT8;
    inputs[0].size = get_image_size(&dst_img);
    inputs[0].fmt = RKNN_TENSOR_NHWC;
    inputs[0].buf = dst_img.virt_addr;

    ret = rknn_inputs_set(app_ctx->rknn_ctx, app_ctx->io_num.n_input, inputs);
    if (ret < 0)
    {
        printf("rknn_input_set fail! ret=%d\n", ret);
        return -1;
    }

    // 测量纯模型推理时间
    struct timespec inference_start, inference_end;
    clock_gettime(CLOCK_MONOTONIC, &inference_start);
    
    ret = rknn_run(app_ctx->rknn_ctx, NULL);
    
    clock_gettime(CLOCK_MONOTONIC, &inference_end);
    g_last_pure_inference_time_ms = (inference_end.tv_sec - inference_start.tv_sec) * 1000.0 + 
                                    (inference_end.tv_nsec - inference_start.tv_nsec) / 1000000.0;
    
    if (ret < 0)
    {
        printf("rknn_run fail! ret=%d\n", ret);
        return -1;
    }

    // 获取输出
    for (int i = 0; i < app_ctx->io_num.n_output; i++)
    {
        outputs[i].want_float = !app_ctx->is_quant;
        outputs[i].index = i;
    }

    ret = rknn_outputs_get(app_ctx->rknn_ctx, app_ctx->io_num.n_output, outputs, NULL);
    if (ret < 0)
    {
        printf("rknn_outputs_get fail! ret=%d\n", ret);
        return -1;
    }

    // 后处理
    post_process(app_ctx, outputs, &letter_box, box_conf_threshold, nms_threshold, od_results);

    // 释放后处理资源
    ret = rknn_outputs_release(app_ctx->rknn_ctx, app_ctx->io_num.n_output, outputs);
    if (ret < 0)
    {
        printf("rknn_outputs_release fail! ret=%d\n", ret);
        return -1;
    }

    // 不再需要free，因为使用预分配的缓冲区
    return 0;
}