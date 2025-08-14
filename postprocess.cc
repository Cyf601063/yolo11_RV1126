#include "include/yolo11.h"
#include <math.h>
#include <set>
#include <vector>
#include <opencv2/opencv.hpp>

#define LABEL_NAME_TXT_PATH "./coco_80_labels_list.txt"
static char *labels[OBJ_CLASS_NUM];

/**
 * @brief 将val限制在[min, max]区间
 * @param val 输入值
 * @param min 最小值
 * @param max 最大值
 * @return int 限幅后的结果
 */
inline static int clip(float val, int min, int max) { return val <= min ? min : (val >= max ? max : (int)val); }

/**
 * @brief 读取文件一行内容，动态分配内存
 * @param fp 文件指针
 * @param buffer 行缓冲区指针（输出）
 * @param len 行长度（输出）
 * @return char* 行内容指针，需手动释放
 */
static char *readLine(FILE *fp, char *buffer, int *len)
{
    int ch;
    int i = 0;
    size_t buff_len = 0;

    buffer = (char *)malloc(buff_len + 1);
    if (!buffer)
        return NULL; // 内存不足

    while ((ch = fgetc(fp)) != '\n' && ch != EOF)
    {
        buff_len++;
        void *tmp = realloc(buffer, buff_len + 1);
        if (tmp == NULL)
        {
            free(buffer);
            return NULL; // 内存不足
        }
        buffer = (char *)tmp;

        buffer[i] = (char)ch;
        i++;
    }
    buffer[i] = '\0';

    *len = buff_len;

    // 检查文件结尾
    if (ch == EOF && (i == 0 || ferror(fp)))
    {
        free(buffer);
        return NULL;
    }
    return buffer;
}

/**
 * @brief 读取文件所有行到字符串数组
 * @param fileName 文件路径
 * @param lines 字符串数组（输出）
 * @param max_line 最大行数
 * @return int 实际读取行数
 */
static int readLines(const char *fileName, char *lines[], int max_line)
{
    FILE *file = fopen(fileName, "r");
    char *s;
    int i = 0;
    int n = 0;

    if (file == NULL)
    {
        printf("打开 %s 失败!\n", fileName);
        return -1;
    }

    while ((s = readLine(file, s, &n)) != NULL)
    {
        lines[i++] = s;
        if (i >= max_line)
            break;
    }
    fclose(file);
    return i;
}

/**
 * @brief 加载COCO类别名称到labels数组
 * @param locationFilename 类别名称文件路径
 * @param label 字符串数组（输出）
 * @return int 状态码
 */
static int loadLabelName(const char *locationFilename, char *label[])
{
    printf("加载标签 %s\n", locationFilename);
    readLines(locationFilename, label, OBJ_CLASS_NUM);
    return 0;
}

/**
 * @brief 计算两个检测框的IoU重叠率
 * @param xmin0/ymin0/xmax0/ymax0 第一个框坐标
 * @param xmin1/ymin1/xmax1/ymax1 第二个框坐标
 * @return float IoU重叠率
 */
static float CalculateOverlap(float xmin0, float ymin0, float xmax0, float ymax0, float xmin1, float ymin1, float xmax1,
                              float ymax1)
{
    float w = fmax(0.f, fmin(xmax0, xmax1) - fmax(xmin0, xmin1) + 1.0);
    float h = fmax(0.f, fmin(ymax0, ymax1) - fmax(ymin0, ymin1) + 1.0);
    float i = w * h;
    float u = (xmax0 - xmin0 + 1.0) * (ymax0 - ymin0 + 1.0) + (xmax1 - xmin1 + 1.0) * (ymax1 - ymin1 + 1.0) - i;
    return u <= 0.f ? 0.f : (i / u);
}

/**
 * @brief 对同类别检测框进行NMS抑制
 * @param validCount 有效框数量
 * @param outputLocations 检测框坐标
 * @param classIds 类别ID数组
 * @param order 排序索引数组（输入输出）
 * @param filterId 当前处理类别ID
 * @param threshold NMS阈值
 * @return int 状态码
 */
static int nms(int validCount, std::vector<float> &outputLocations, std::vector<int> classIds, std::vector<int> &order,
               int filterId, float threshold)
{
    for (int i = 0; i < validCount; ++i)
    {
        int n = order[i];
        if (n == -1 || classIds[n] != filterId)
        {
            continue;
        }
        for (int j = i + 1; j < validCount; ++j)
        {
            int m = order[j];
            if (m == -1 || classIds[m] != filterId)
            {
                continue;
            }
            float xmin0 = outputLocations[n * 4 + 0];
            float ymin0 = outputLocations[n * 4 + 1];
            float xmax0 = outputLocations[n * 4 + 0] + outputLocations[n * 4 + 2];
            float ymax0 = outputLocations[n * 4 + 1] + outputLocations[n * 4 + 3];

            float xmin1 = outputLocations[m * 4 + 0];
            float ymin1 = outputLocations[m * 4 + 1];
            float xmax1 = outputLocations[m * 4 + 0] + outputLocations[m * 4 + 2];
            float ymax1 = outputLocations[m * 4 + 1] + outputLocations[m * 4 + 3];

            float iou = CalculateOverlap(xmin0, ymin0, xmax0, ymax0, xmin1, ymin1, xmax1, ymax1);

            if (iou > threshold)
            {
                order[j] = -1;
            }
        }
    }
    return 0;
}

/**
 * @brief 对检测置信度进行降序快速排序，更新索引数组
 * @param input 置信度数组
 * @param left 左边界
 * @param right 右边界
 * @param indices 索引数组（输入输出）
 * @return int 分割点索引
 */
static int quick_sort_indice_inverse(std::vector<float> &input, int left, int right, std::vector<int> &indices)
{
    float key;
    int key_index;
    int low = left;
    int high = right;
    if (left < right)
    {
        key_index = indices[left];
        key = input[left];
        while (low < high)
        {
            while (low < high && input[high] <= key)
            {
                high--;
            }
            input[low] = input[high];
            indices[low] = indices[high];
            while (low < high && input[low] >= key)
            {
                low++;
            }
            input[high] = input[low];
            indices[high] = indices[low];
        }
        input[low] = key;
        indices[low] = key_index;
        quick_sort_indice_inverse(input, left, low - 1, indices);
        quick_sort_indice_inverse(input, low + 1, right, indices);
    }
    return low;
}

/**
 * @brief Sigmoid激活函数
 * @param x 输入值
 * @return float 输出值
 */
static float sigmoid(float x) { return 1.0 / (1.0 + expf(-x)); }

/**
 * @brief Sigmoid反函数
 * @param y 输入值
 * @return float 输出值
 */
static float unsigmoid(float y) { return -1.0 * logf((1.0 / y) - 1.0); }

/**
 * @brief 将val限制在[min,max]区间并返回int32
 * @param val 输入值
 * @param min 最小值
 * @param max 最大值
 * @return int32_t 限幅结果
 */


/**
 * @brief 浮点转int8量化
 * @param f32 浮点值
 * @param zp 零点
 * @param scale 缩放因子
 * @return int8_t 量化结果
 */
static int8_t qnt_f32_to_affine(float f32, int32_t zp, float scale)
{
    float dst_val = (f32 / scale) + zp;
    int8_t res = (int8_t)clip(dst_val, -128, 127);
    return res;
}

/**
 * @brief 浮点转uint8量化
 * @param f32 浮点值
 * @param zp 零点
 * @param scale 缩放因子
 * @return uint8_t 量化结果
 */
static uint8_t qnt_f32_to_affine_u8(float f32, int32_t zp, float scale)
{
    float dst_val = (f32 / scale) + zp;
    uint8_t res = (uint8_t)clip(dst_val, 0, 255);
    return res;
}

/**
 * @brief int8量化反量化为浮点
 * @param qnt 量化值
 * @param zp 零点
 * @param scale 缩放因子
 * @return float 浮点结果
 */
static float deqnt_affine_to_f32(int8_t qnt, int32_t zp, float scale) { return ((float)qnt - (float)zp) * scale; }

/**
 * @brief uint8量化反量化为浮点
 * @param qnt 量化值
 * @param zp 零点
 * @param scale 缩放因子
 * @return float 浮点结果
 */
static float deqnt_affine_u8_to_f32(uint8_t qnt, int32_t zp, float scale) { return ((float)qnt - (float)zp) * scale; }

/**
 * @brief DFL分布式回归，解码边界框
 * @param tensor DFL原始数据
 * @param dfl_len DFL长度
 * @param box 输出边界框数组
 */
static void compute_dfl(float* tensor, int dfl_len, float* box){
    for (int b=0; b<4; b++){
        float exp_t[dfl_len];
        float exp_sum=0;
        float acc_sum=0;
        for (int i=0; i< dfl_len; i++){
            exp_t[i] = exp(tensor[i+b*dfl_len]);
            exp_sum += exp_t[i];
        }
        
        for (int i=0; i< dfl_len; i++){
            acc_sum += exp_t[i]/exp_sum *i;
        }
        box[b] = acc_sum;
    }
}

/**
 * @brief 处理量化u8模型输出，解析检测框、置信度、类别
 * @param box_tensor 边界框张量
 * @param box_zp 边界框零点
 * @param box_scale 边界框缩放
 * @param score_tensor 置信度张量
 * @param score_zp 置信度零点
 * @param score_scale 置信度缩放
 * @param score_sum_tensor 置信度和张量
 * @param score_sum_zp 置信度和零点
 * @param score_sum_scale 置信度和缩放
 * @param grid_h/grid_w 网格高宽
 * @param stride 步长
 * @param dfl_len DFL长度
 * @param boxes 检测框输出
 * @param objProbs 置信度输出
 * @param classId 类别输出
 * @param threshold 阈值
 * @return int 有效框数量
 */
static int process_u8(uint8_t *box_tensor, int32_t box_zp, float box_scale,
                      uint8_t *score_tensor, int32_t score_zp, float score_scale,
                      uint8_t *score_sum_tensor, int32_t score_sum_zp, float score_sum_scale,
                      int grid_h, int grid_w, int stride, int dfl_len,
                      std::vector<float> &boxes,
                      std::vector<float> &objProbs,
                      std::vector<int> &classId,
                      float threshold)
{
    int validCount = 0;
    int grid_len = grid_h * grid_w;
    uint8_t score_thres_u8 = qnt_f32_to_affine_u8(threshold, score_zp, score_scale);
    uint8_t score_sum_thres_u8 = qnt_f32_to_affine_u8(threshold, score_sum_zp, score_sum_scale);

    for (int i = 0; i < grid_h; i++)
    {
        for (int j = 0; j < grid_w; j++)
        {
            int offset = i * grid_w + j;
            int max_class_id = -1;

            // 利用 score sum 实现快速过滤
            if (score_sum_tensor != nullptr)
            {
                if (score_sum_tensor[offset] < score_sum_thres_u8)
                {
                    continue;
                }
            }

            uint8_t max_score = -score_zp;
            for (int c = 0; c < OBJ_CLASS_NUM; c++)
            {
                if ((score_tensor[offset] > score_thres_u8) && (score_tensor[offset] > max_score))
                {
                    max_score = score_tensor[offset];
                    max_class_id = c;
                }
                offset += grid_len;
            }

            // 计算检测框坐标
            if (max_score > score_thres_u8)
            {
                offset = i * grid_w + j;
                float box[4];
                float before_dfl[dfl_len * 4];
                for (int k = 0; k < dfl_len * 4; k++)
                {
                    before_dfl[k] = deqnt_affine_u8_to_f32(box_tensor[offset], box_zp, box_scale);
                    offset += grid_len;
                }
                compute_dfl(before_dfl, dfl_len, box);

                float x1, y1, x2, y2, w, h;
                x1 = (-box[0] + j + 0.5) * stride;
                y1 = (-box[1] + i + 0.5) * stride;
                x2 = (box[2] + j + 0.5) * stride;
                y2 = (box[3] + i + 0.5) * stride;
                w = x2 - x1;
                h = y2 - y1;
                boxes.push_back(x1);
                boxes.push_back(y1);
                boxes.push_back(w);
                boxes.push_back(h);

                objProbs.push_back(deqnt_affine_u8_to_f32(max_score, score_zp, score_scale));
                classId.push_back(max_class_id);
                validCount++;
            }
        }
    }
    return validCount;
}

/**
 * @brief 处理量化i8模型输出，解析检测框、置信度、类别
 * @param box_tensor 边界框张量
 * @param box_zp 边界框零点
 * @param box_scale 边界框缩放
 * @param score_tensor 置信度张量
 * @param score_zp 置信度零点
 * @param score_scale 置信度缩放
 * @param score_sum_tensor 置信度和张量
 * @param score_sum_zp 置信度和零点
 * @param score_sum_scale 置信度和缩放
 * @param grid_h/grid_w 网格高宽
 * @param stride 步长
 * @param dfl_len DFL长度
 * @param boxes 检测框输出
 * @param objProbs 置信度输出
 * @param classId 类别输出
 * @param threshold 阈值
 * @return int 有效框数量
 */
static int process_i8(int8_t *box_tensor, int32_t box_zp, float box_scale,
                      int8_t *score_tensor, int32_t score_zp, float score_scale,
                      int8_t *score_sum_tensor, int32_t score_sum_zp, float score_sum_scale,
                      int grid_h, int grid_w, int stride, int dfl_len,
                      std::vector<float> &boxes, 
                      std::vector<float> &objProbs, 
                      std::vector<int> &classId, 
                      float threshold)
{
    int validCount = 0;
    int grid_len = grid_h * grid_w;
    int8_t score_thres_i8 = qnt_f32_to_affine(threshold, score_zp, score_scale);
    int8_t score_sum_thres_i8 = qnt_f32_to_affine(threshold, score_sum_zp, score_sum_scale);

    for (int i = 0; i < grid_h; i++)
    {
        for (int j = 0; j < grid_w; j++)
        {
            int offset = i* grid_w + j;
            int max_class_id = -1;

            // 通过 score sum 起到快速过滤的作用
            if (score_sum_tensor != nullptr){
                if (score_sum_tensor[offset] < score_sum_thres_i8){
                    continue;
                }
            }

            int8_t max_score = -score_zp;
            for (int c= 0; c< OBJ_CLASS_NUM; c++){
                if ((score_tensor[offset] > score_thres_i8) && (score_tensor[offset] > max_score))
                {
                    max_score = score_tensor[offset];
                    max_class_id = c;
                }
                offset += grid_len;
            }

            // 计算检测框坐标
            if (max_score> score_thres_i8){
                offset = i* grid_w + j;
                float box[4];
                float before_dfl[dfl_len*4];
                for (int k=0; k< dfl_len*4; k++){
                    before_dfl[k] = deqnt_affine_to_f32(box_tensor[offset], box_zp, box_scale);
                    offset += grid_len;
                }
                compute_dfl(before_dfl, dfl_len, box);

                float x1,y1,x2,y2,w,h;
                x1 = (-box[0] + j + 0.5)*stride;
                y1 = (-box[1] + i + 0.5)*stride;
                x2 = (box[2] + j + 0.5)*stride;
                y2 = (box[3] + i + 0.5)*stride;
                w = x2 - x1;
                h = y2 - y1;
                boxes.push_back(x1);
                boxes.push_back(y1);
                boxes.push_back(w);
                boxes.push_back(h);

                objProbs.push_back(deqnt_affine_to_f32(max_score, score_zp, score_scale));
                classId.push_back(max_class_id);
                validCount ++;
            }
        }
    }
    return validCount;
}

/**
 * @brief 处理FP32模型输出，解析检测框、置信度、类别
 * @param box_tensor 边界框张量
 * @param score_tensor 置信度张量
 * @param score_sum_tensor 置信度和张量
 * @param grid_h/grid_w 网格高宽
 * @param stride 步长
 * @param dfl_len DFL长度
 * @param boxes 检测框输出
 * @param objProbs 置信度输出
 * @param classId 类别输出
 * @param threshold 阈值
 * @return int 有效框数量
 */
static int process_fp32(float *box_tensor, float *score_tensor, float *score_sum_tensor, 
                        int grid_h, int grid_w, int stride, int dfl_len,
                        std::vector<float> &boxes, 
                        std::vector<float> &objProbs, 
                        std::vector<int> &classId, 
                        float threshold)
{
    int validCount = 0;
    int grid_len = grid_h * grid_w;
    for (int i = 0; i < grid_h; i++)
    {
        for (int j = 0; j < grid_w; j++)
        {
            int offset = i* grid_w + j;
            int max_class_id = -1;

            // 通过 score sum 起到快速过滤的作用
            if (score_sum_tensor != nullptr){
                if (score_sum_tensor[offset] < threshold){
                    continue;
                }
            }

            float max_score = 0;
            for (int c= 0; c< OBJ_CLASS_NUM; c++){
                if ((score_tensor[offset] > threshold) && (score_tensor[offset] > max_score))
                {
                    max_score = score_tensor[offset];
                    max_class_id = c;
                }
                offset += grid_len;
            }

            // 计算检测框坐标
            if (max_score> threshold){
                offset = i* grid_w + j;
                float box[4];
                float before_dfl[dfl_len*4];
                for (int k=0; k< dfl_len*4; k++){
                    before_dfl[k] = box_tensor[offset];
                    offset += grid_len;
                }
                compute_dfl(before_dfl, dfl_len, box);

                float x1,y1,x2,y2,w,h;
                x1 = (-box[0] + j + 0.5)*stride;
                y1 = (-box[1] + i + 0.5)*stride;
                x2 = (box[2] + j + 0.5)*stride;
                y2 = (box[3] + i + 0.5)*stride;
                w = x2 - x1;
                h = y2 - y1;
                boxes.push_back(x1);
                boxes.push_back(y1);
                boxes.push_back(w);
                boxes.push_back(h);

                objProbs.push_back(max_score);
                classId.push_back(max_class_id);
                validCount ++;
            }
        }
    }
    return validCount;
}



/**
 * @brief YOLO11模型后处理主入口，解析推理输出为检测结果
 * @param app_ctx RKNN模型上下文
 * @param outputs 推理输出张量
 * @param letter_box letterbox预处理参数
 * @param conf_threshold 置信度阈值
 * @param nms_threshold NMS阈值
 * @param od_results 检测结果输出
 * @return int 状态码
 */
int post_process(rknn_app_context_t *app_ctx, void *outputs, letterbox_t *letter_box, float conf_threshold, float nms_threshold, object_detect_result_list *od_results)
{
    rknn_output *_outputs = (rknn_output *)outputs;
    std::vector<float> filterBoxes;
    std::vector<float> objProbs;
    std::vector<int> classId;
    int validCount = 0;
    int stride = 0;
    int grid_h = 0;
    int grid_w = 0;
    int model_in_w = app_ctx->model_width;
    int model_in_h = app_ctx->model_height;

    memset(od_results, 0, sizeof(object_detect_result_list));

    // 3个分支
    int dfl_len = app_ctx->output_attrs[0].dims[2] / 4;
    int output_per_branch = app_ctx->io_num.n_output / 3;
    for (int i = 0; i < 3; i++)
    {
    void *score_sum = nullptr;
    int32_t score_sum_zp = 0;
    float score_sum_scale = 1.0;
    if (output_per_branch == 3){
        score_sum = _outputs[i*output_per_branch + 2].buf;
        score_sum_zp = app_ctx->output_attrs[i*output_per_branch + 2].zp;
        score_sum_scale = app_ctx->output_attrs[i*output_per_branch + 2].scale;
    }
    int box_idx = i*output_per_branch;
    int score_idx = i*output_per_branch + 1;

    grid_h = app_ctx->output_attrs[box_idx].dims[1];
    grid_w = app_ctx->output_attrs[box_idx].dims[0];
    stride = model_in_h / grid_h;

    if (app_ctx->is_quant)
    {
        validCount += process_u8((uint8_t *)_outputs[box_idx].buf, app_ctx->output_attrs[box_idx].zp, app_ctx->output_attrs[box_idx].scale,
                     (uint8_t *)_outputs[score_idx].buf, app_ctx->output_attrs[score_idx].zp, app_ctx->output_attrs[score_idx].scale,
                     (uint8_t *)score_sum, score_sum_zp, score_sum_scale,
                     grid_h, grid_w, stride, dfl_len,
                     filterBoxes, objProbs, classId, conf_threshold);
    }
    }

    // 没有检测到目标
    if (validCount <= 0)
    {
        return 0;
    }
    std::vector<int> indexArray;
    for (int i = 0; i < validCount; ++i)
    {
        indexArray.push_back(i);
    }
    quick_sort_indice_inverse(objProbs, 0, validCount - 1, indexArray);

    std::set<int> class_set(std::begin(classId), std::end(classId));

    for (auto c : class_set)
    {
        nms(validCount, filterBoxes, classId, indexArray, c, nms_threshold);
    }

    int last_count = 0;
    od_results->count = 0;

    // 有效检测目标框
    for (int i = 0; i < validCount; ++i)
    {
        if (indexArray[i] == -1 || last_count >= OBJ_NUMB_MAX_SIZE)
        {
            continue;
        }
        int n = indexArray[i];

        float x1 = filterBoxes[n * 4 + 0] - letter_box->x_pad;
        float y1 = filterBoxes[n * 4 + 1] - letter_box->y_pad;
        float x2 = x1 + filterBoxes[n * 4 + 2];
        float y2 = y1 + filterBoxes[n * 4 + 3];
        int id = classId[n];
        float obj_conf = objProbs[i];

    od_results->results[last_count].box.left = (int)(clip(x1, 0, model_in_w) / letter_box->scale);
    od_results->results[last_count].box.top = (int)(clip(y1, 0, model_in_h) / letter_box->scale);
    od_results->results[last_count].box.right = (int)(clip(x2, 0, model_in_w) / letter_box->scale);
    od_results->results[last_count].box.bottom = (int)(clip(y2, 0, model_in_h) / letter_box->scale);
        od_results->results[last_count].prop = obj_conf;
        od_results->results[last_count].cls_id = id;
        last_count++;
    }
    od_results->count = last_count;
    return 0;
}

/**
 * @brief 初始化后处理，加载类别名称
 * @return int 状态码
 */
int init_post_process()
{
    int ret = 0;
    ret = loadLabelName(LABEL_NAME_TXT_PATH, labels);
    if (ret < 0)
    {
    printf("Load %s failed!\n", LABEL_NAME_TXT_PATH);
        return -1;
    }
    return 0;
}

/**
 * @brief COCO类别ID转名称
 * @param cls_id 类别ID
 * @return char* 类别名称字符串
 */
char *coco_cls_to_name(int cls_id)
{

    if (cls_id >= OBJ_CLASS_NUM)
    {
        return "null";
    }

    if (labels[cls_id])
    {
        return labels[cls_id];
    }

    return "null";
}

/**
 * @brief 释放后处理资源，清理类别名称内存
 */
void deinit_post_process()
{
    for (int i = 0; i < OBJ_CLASS_NUM; i++)
    {
        if (labels[i] != nullptr)
        {
            free(labels[i]);
            labels[i] = nullptr;
        }
    }
}

/**
 * @brief 打印检测结果到终端
 * @param result 检测结果列表指针
 */
void print_detect_result(const object_detect_result_list* result) {
    if (!result) return;
    printf("[DETECTION] Found %d objects:\n", result->count);
    for (int i = 0; i < result->count; i++) {
        const object_detect_result *det_result = &(result->results[i]);
        printf("  - %s: %.2f%% at (%d,%d,%d,%d)\n",
               coco_cls_to_name(det_result->cls_id), det_result->prop * 100,
               det_result->box.left, det_result->box.top,
               det_result->box.right, det_result->box.bottom);
    }
}

/**
 * @brief 在OpenCV Mat上绘制检测结果
 * @param mat 图像Mat
 * @param result 检测结果列表指针
 * @param video_width 视频宽度
 * @param video_height 视频高度
 */
void draw_detect_result(cv::Mat& mat, const object_detect_result_list* result, int video_width, int video_height) {
    if (!result) return;
    for (int i = 0; i < result->count; i++) {
        const object_detect_result *det_result = &(result->results[i]);
        int left = det_result->box.left;
        int top = det_result->box.top;
        int right = det_result->box.right;
        int bottom = det_result->box.bottom;
        if (left < 0) left = 0;
        if (top < 0) top = 0;
        if (right > video_height) right = video_height;
        if (bottom > video_width) bottom = video_width;
        if (right <= left || bottom <= top) continue;
        cv::rectangle(mat, cv::Point(left, top), cv::Point(right, bottom), cv::Scalar(0, 255, 0), 3);
        char text[64];
        snprintf(text, sizeof(text), "%s:%.2f", coco_cls_to_name(det_result->cls_id), det_result->prop);
        double fontScale = 0.7;
        int thickness = 2;
        cv::Size labelSize = cv::getTextSize(text, cv::FONT_HERSHEY_SIMPLEX, fontScale, thickness, NULL);
        cv::Point textPos;
        int text_margin = 5;
        if (top - labelSize.height - text_margin >= 0) {
            textPos.x = left;
            textPos.y = top - text_margin;
        } else {
            textPos.x = left + text_margin;
            textPos.y = top + labelSize.height + text_margin;
        }
        if (textPos.x + labelSize.width > video_height) {
            textPos.x = video_height - labelSize.width - text_margin;
        }
        if (textPos.x < 0) {
            textPos.x = text_margin;
        }
        if (textPos.y > video_width - text_margin) {
            textPos.y = video_width - text_margin;
        }
        cv::putText(mat, text, textPos, cv::FONT_HERSHEY_SIMPLEX, fontScale, cv::Scalar(0, 255, 0), thickness);
    }
}
