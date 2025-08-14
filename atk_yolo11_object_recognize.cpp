#include "include/atk_yolo11_object_recognize.h"
#include "include/yolo11.h"

// 全局变量定义
int disp_width = 720;
int disp_height = 1280;
RK_U32 video_width = 1280;
RK_U32 video_height = 720;

// 跳帧策略：主要用于减轻推理负载，让推理线程不用每帧都推理，适合推理速度跟不上采集速度时的场景。
// 修改这个数值来调整跳帧策略:
// FRAME_SKIP_RATIO = 1: 不跳帧 (1:1，每帧都检测)
// FRAME_SKIP_RATIO = 2: 每2帧检测1帧 (2:1，每两帧检测一次)  
const int FRAME_SKIP_RATIO = 2;  
const int MAX_RESULT_AGE = FRAME_SKIP_RATIO * 2;  // 检测结果最大保持时间

// RTSP播放帧率计算变量
static float g_rtsp_streaming_fps = 0.0f;
static int rtsp_total_frame_count = 0;
static struct timespec rtsp_total_start;
static bool rtsp_fps_initialized = false;

// 信号处理函数
static void sigterm_handler(int sig) {
    fprintf(stderr, "signal %d\n", sig);
    quit = true;
}

int main(int argc, char *argv[])
{
  // 摄像头、显示、IQ文件等参数初始化
  RK_CHAR *pDeviceName = "rkispp_scale0";
  char *iq_file_dir = "/etc/iqfiles";
  RK_S32 s32CamId = 0;
  RK_U32 u32BufCnt = 8;  
  RK_U32 fps = 15;       
  int ret;
  pthread_t rkmedia_rknn_tidp;
  pthread_t rtsp_tidp;
  RK_BOOL bMultictx = RK_FALSE;

  // 注册信号处理函数
  signal(SIGINT, sigterm_handler);
  signal(SIGTERM, sigterm_handler);

  // 打印配置信息
  printf("\n════════════════════════════════════════════════════════\n");
  printf("   YOLO11目标检测系统\n");
  printf("════════════════════════════════════════════════════════\n");
  printf("摄像头配置: CameraIdx=%d, Device=%s, 分辨率=%dx%d\n",
          s32CamId, pDeviceName, video_width, video_height);
  printf("缓冲区设置: %d个缓冲区, 目标帧率=%dFPS\n", u32BufCnt, fps);
  printf("════════════════════════════════════════════════════════\n\n");


  // ISP初始化（可选）
  if (iq_file_dir) 
  {
#ifdef RKAIQ
  printf("#Rkaiq XML DirPath: %s\n", iq_file_dir);
  printf("#bMultictx: %d\n\n", bMultictx);
  rk_aiq_working_mode_t hdr_mode = RK_AIQ_WORKING_MODE_NORMAL;
  SAMPLE_COMM_ISP_Init(s32CamId,hdr_mode, bMultictx,iq_file_dir);
  SAMPLE_COMM_ISP_Run(s32CamId);
  SAMPLE_COMM_ISP_SetFrameRate(s32CamId,fps);
#endif
  }

  // 初始化RTSP服务
  printf("Initializing RTSP server...\n");
  g_rtsplive = create_rtsp_demo(554);
  if (!g_rtsplive) {
      printf("ERROR: Create RTSP server failed\n");
      return -1;
  }
  g_rtsp_session = rtsp_new_session(g_rtsplive, "/live/main_stream");
  if (!g_rtsp_session) {
      printf("ERROR: Create RTSP session failed\n");
      rtsp_del_demo(g_rtsplive);
      return -1;
  }
  rtsp_set_video(g_rtsp_session, RTSP_CODEC_ID_VIDEO_H264, NULL, 0);
  rtsp_sync_video_ts(g_rtsp_session, rtsp_get_reltime(), rtsp_get_ntptime());
  printf("RTSP server initialization completed\n");

  // 初始化多媒体系统
  printf("Initializing RK_MPI_SYS...\n");
  RK_MPI_SYS_Init();

  // 配置并启用VI通道（摄像头输入）
  VI_CHN_ATTR_S vi_chn_attr;
  vi_chn_attr.pcVideoNode = pDeviceName;
  vi_chn_attr.u32BufCnt = u32BufCnt;
  vi_chn_attr.u32Width = video_width;
  vi_chn_attr.u32Height = video_height;
  vi_chn_attr.enPixFmt = IMAGE_TYPE_NV12;
  vi_chn_attr.enBufType = VI_CHN_BUF_TYPE_MMAP;
  vi_chn_attr.enWorkMode = VI_WORK_MODE_NORMAL;

  ret = RK_MPI_VI_SetChnAttr(s32CamId, 0, &vi_chn_attr);
  if (ret)
  {
    printf("ERROR: RK_MPI_VI_SetChnAttr failed! ret=%d\n", ret);
    return -1;
  }
  ret = RK_MPI_VI_EnableChn(s32CamId, 0);
  if (ret)
  {
    printf("ERROR: RK_MPI_VI_EnableChn failed! ret=%d\n", ret);
    return -1;
  }

  printf("VI channel enabled successfully\n");

  // 等待摄像头稳定
  printf("Waiting for camera to stabilize...\n");
  sleep(1);  

  // 配置并创建RGA通道（图像处理/格式转换/旋转）
  RGA_ATTR_S stRgaAttr;
  memset(&stRgaAttr, 0, sizeof(stRgaAttr));
  stRgaAttr.bEnBufPool = RK_TRUE;
  stRgaAttr.u16BufPoolCnt = u32BufCnt;
  stRgaAttr.u16Rotaion = 270;
  stRgaAttr.stImgIn.u32X = 0;
  stRgaAttr.stImgIn.u32Y = 0;
  stRgaAttr.stImgIn.imgType = IMAGE_TYPE_NV12;
  stRgaAttr.stImgIn.u32Width = video_width;
  stRgaAttr.stImgIn.u32Height = video_height;
  stRgaAttr.stImgIn.u32HorStride = video_width;
  stRgaAttr.stImgIn.u32VirStride = video_height;
  stRgaAttr.stImgOut.u32X = 0;
  stRgaAttr.stImgOut.u32Y = 0;
  stRgaAttr.stImgOut.imgType = IMAGE_TYPE_RGB888;
  stRgaAttr.stImgOut.u32Width = video_height;   // 旋转270°后：720
  stRgaAttr.stImgOut.u32Height = video_width;   // 旋转270°后：1280
  stRgaAttr.stImgOut.u32HorStride = video_height;   // 720
  stRgaAttr.stImgOut.u32VirStride = video_width;    // 1280

  ret = RK_MPI_RGA_CreateChn(0, &stRgaAttr);
  if (ret) 
  {
    printf("ERROR: create RGA[0:0] falied! ret=%d\n", ret);
    return -1;
  }
  printf("RGA channel created\n");

  // VENC初始化
  VENC_CHN_ATTR_S venc_chn_attr;
  memset(&venc_chn_attr, 0, sizeof(venc_chn_attr));
  venc_chn_attr.stVencAttr.enType = RK_CODEC_TYPE_H264;
  venc_chn_attr.stRcAttr.enRcMode = VENC_RC_MODE_H264CBR;
  venc_chn_attr.stRcAttr.stH264Cbr.u32Gop = 15;   
  venc_chn_attr.stRcAttr.stH264Cbr.u32BitRate = disp_width * disp_height * 3; 
  venc_chn_attr.stRcAttr.stH264Cbr.fr32DstFrameRateNum = fps;  
  venc_chn_attr.stRcAttr.stH264Cbr.fr32DstFrameRateDen = 1;
  venc_chn_attr.stRcAttr.stH264Cbr.u32SrcFrameRateNum = fps;   
  venc_chn_attr.stRcAttr.stH264Cbr.u32SrcFrameRateDen = 1;
  venc_chn_attr.stVencAttr.imageType = IMAGE_TYPE_BGR888;
  venc_chn_attr.stVencAttr.u32PicWidth = disp_width;
  venc_chn_attr.stVencAttr.u32PicHeight = disp_height;
  venc_chn_attr.stVencAttr.u32VirWidth = disp_width;
  venc_chn_attr.stVencAttr.u32VirHeight = disp_height;
  venc_chn_attr.stVencAttr.u32Profile = 66;  

  ret = RK_MPI_VENC_CreateChn(0, &venc_chn_attr);
  if (ret) {
      printf("ERROR: Create venc failed!\n");
      return -1;
  }

  // 通道绑定：VI -> RGA
  MPP_CHN_S stSrcChn;
  MPP_CHN_S stDestChn;
  printf("Bind VI[0:0] to RGA[0:0]....\n");
  stSrcChn.enModId = RK_ID_VI;
  stSrcChn.s32DevId = s32CamId;
  stSrcChn.s32ChnId = 0;
  stDestChn.enModId = RK_ID_RGA;
  stDestChn.s32DevId = 0;
  stDestChn.s32ChnId = 0;
  ret = RK_MPI_SYS_Bind(&stSrcChn, &stDestChn);
  if (ret) 
  {
    printf("ERROR: bind VI[0:0] to RGA[0:0] failed! ret=%d\n", ret);
    return -1;
  }

  // 启动目标检测和RTSP推流线程
  ret = pthread_create(&rkmedia_rknn_tidp, NULL, rkmedia_rknn_thread, NULL);
  if (ret) {
      printf("ERROR: Create rkmedia_rknn_thread failed!\n");
      return -1;
  }
  ret = pthread_create(&rtsp_tidp, NULL, venc_rtsp_thread, NULL);
  if (ret) {
      printf("ERROR: Create venc_rtsp_thread failed!\n");
      return -1;
  }

  printf("%s initial finish\n", __func__);

  // 主循环，等待退出
  while (!quit)
  {
    usleep(500000);
  }

  // 资源释放与解绑
  printf("%s exit...\n", __func__);
  
  // 等待线程结束
  pthread_join(rkmedia_rknn_tidp, NULL);
  pthread_join(rtsp_tidp, NULL);
  
  // 解绑通道
  printf("UnBind VI[0:0] to RGA[0:0]....\n");
  stSrcChn.enModId = RK_ID_VI;
  stSrcChn.s32DevId = s32CamId;
  stSrcChn.s32ChnId = 0;
  stDestChn.enModId = RK_ID_RGA;
  stDestChn.s32DevId = 0;
  stDestChn.s32ChnId = 0;
  ret = RK_MPI_SYS_UnBind(&stSrcChn, &stDestChn);
  if (ret) 
  {
    printf("ERROR: unbind VI[0:0] to RGA[0:0] failed! ret=%d\n", ret);
  }
  
  // 销毁通道
  printf("Clean up resources...\n");
  RK_MPI_VENC_DestroyChn(0);
  RK_MPI_RGA_DestroyChn(0);
  RK_MPI_VI_DisableChn(s32CamId, 0);
  
  if (iq_file_dir) 
  {
#if RKAIQ
    SAMPLE_COMM_ISP_Stop(s32CamId);
#endif
  }
  
  // 清理RTSP资源
  if (g_rtsp_session) {
      rtsp_del_session(g_rtsp_session);
      g_rtsp_session = NULL;
  }
  if (g_rtsplive) {
      rtsp_del_demo(g_rtsplive);
      g_rtsplive = NULL;
  }
  
  printf("Program exit successfully\n");
  return 0;
}

// 推理线程，负责从RGA获取帧，送入RKNN推理，后处理并画框，推送到编码器
void *rkmedia_rknn_thread(void *args)
{
    pthread_detach(pthread_self());
    int ret;
    static const char *model_path = "./yolo11n-precompile.rknn";
    rknn_app_context_t app_ctx;
    
    // 预分配模型输入缓冲区
    static unsigned char* model_input_buffer = NULL;
    static int model_input_buffer_size = 0;
    
    // 预分配OpenCV Mat对象，避免每帧重复创建
    static cv::Mat orig_img_mat;
    static bool mat_initialized = false;
    
    // 帧率计算变量
    struct timespec fps_start, fps_current;
    int frame_count = 0;
    float pure_inference_fps = 0.0f;  
    
    // 推理时间统计 
    static double recent_inference_times[16];  // 存储最近16次推理时间
    static int inference_time_index = 0;

    // 实际帧率统计 - 基于时间间隔
    clock_gettime(CLOCK_MONOTONIC, &fps_start);
    struct timespec last_frame_time = fps_start;
    
    // 跳帧处理相关变量
    static int frame_skip_counter = 0;
    
    // 检测结果缓存，用于在跳帧时保持显示连续性
    static object_detect_result_list last_detect_result;
    static bool has_last_result = false;
    static int last_result_age = 0;  // 记录上次检测结果的年龄
    memset(&last_detect_result, 0, sizeof(last_detect_result));
    
    // 初始化后处理
    printf("[RKNN] initing post_process ...\n");   
    if (init_post_process() != 0) {
        printf("ERROR: init_post_process fail!\n");
        // 释放资源
        if (model_input_buffer) {
            free(model_input_buffer);
            model_input_buffer = NULL;
            printf("[RKNN] Released pre-allocated model input buffer\n");
        }
        release_yolo11_model(&app_ctx);
        deinit_post_process();
        return NULL;
    }
    
    // 初始化模型
    printf("[RKNN] Loading model ...\n");   
    if (init_yolo11_model(model_path, &app_ctx) != 0) {
        printf("ERROR: init_yolo11_model %s fail!\n", model_path);
        if (model_input_buffer) {
            free(model_input_buffer);
            model_input_buffer = NULL;
            printf("[RKNN] Released pre-allocated model input buffer\n");
        }
        release_yolo11_model(&app_ctx);
        deinit_post_process();
        return NULL;
    }
    printf("[RKNN] YOLO11 loaded: %dx%dx%d\n", app_ctx.model_width, app_ctx.model_height, app_ctx.model_channel);
    printf("[RKNN] Frame skip strategy: Process 1 in every %d frames (detection fps ≈ camera_fps/%d)\n", 
           FRAME_SKIP_RATIO, FRAME_SKIP_RATIO);

    // 预分配模型输入缓冲区
    model_input_buffer_size = app_ctx.model_width * app_ctx.model_height * app_ctx.model_channel;
    model_input_buffer = (unsigned char*)malloc(model_input_buffer_size);
    if (!model_input_buffer) {
        printf("ERROR: Failed to allocate model input buffer!\n");
        release_yolo11_model(&app_ctx);
        deinit_post_process();
        return NULL;
    }
    
    // 初始化OpenCV Mat对象
    if (!mat_initialized) {
        orig_img_mat = cv::Mat(video_width, video_height, CV_8UC3);
        mat_initialized = true;
        printf("[RKNN] Pre-allocated OpenCV Mat for better performance\n");
    }

    // 初始化推理时间数组
    for (int i = 0; i < 16; i++) {
        recent_inference_times[i] = 60.0;
    }

    printf("[RKNN] Starting object detection immediately\n");

    // 主循环使用的变量 
    static object_detect_result_list detect_result;  // 当前帧的检测结果

    // 主循环：简化跳帧逻辑并优化内存使用
    while (!quit)
    {        
        frame_skip_counter++;
        
        MEDIA_BUFFER src_mb = NULL;
        src_mb = RK_MPI_SYS_GetMediaBuffer(RK_ID_RGA, 0, 100000);  // 100ms超时
        if (!src_mb) {
            usleep(1000);
            continue;
        }

        // 只在指定帧才做推理
        bool should_inference = (frame_skip_counter % FRAME_SKIP_RATIO == 0);
        
        if (should_inference) {
                image_buffer_t img;
                img.width = video_height;   // 720
                img.height = video_width;   // 1280
                img.format = IMAGE_FORMAT_RGB888;
                img.size = video_height * video_width * 3;
                img.virt_addr = (unsigned char *)RK_MPI_MB_GetPtr(src_mb);
                memset(&detect_result, 0, sizeof(detect_result));
                ret = inference_yolo11_model(&app_ctx, &img, &detect_result, model_input_buffer);
                if (ret != 0) {
                    printf("[RKNN] ERROR:inference_yolo11_model failed! ret=%d\n", ret);
                    RK_MPI_MB_ReleaseBuffer(src_mb);
                    continue;
                }
                double pure_model_inference_time = get_last_inference_time_ms();
                if (pure_model_inference_time > 0) {
                    update_inference_fps(recent_inference_times, &inference_time_index, pure_model_inference_time, &pure_inference_fps);
                }
                memcpy(&last_detect_result, &detect_result, sizeof(detect_result));
                has_last_result = true;
                print_detect_result(&detect_result);
        }
        
        // 决定显示哪个结果
        object_detect_result_list* display_result = should_inference ? &detect_result : 
                                                   (has_last_result ? &last_detect_result : nullptr);
        
        // 画框显示，解决闪烁/花屏现象：clone一份Mat用于所有绘制，最后memcpy回原始buffer
        using namespace cv;
        orig_img_mat.data = (unsigned char*)RK_MPI_MB_GetPtr(src_mb);
        cv::Mat display_mat = orig_img_mat.clone();
        frame_count++;
        // 显示帧率信息（自适应背景板）
        char fps_text[150];
        snprintf(fps_text, sizeof(fps_text), "Infer:%.1ffps,Stream:%.1ffps", pure_inference_fps, g_rtsp_streaming_fps);
        double fontScale = 0.6;
        int thickness = 2;
        cv::Size textSize = getTextSize(fps_text, FONT_HERSHEY_SIMPLEX, fontScale, thickness, NULL);
        int bg_x = 10, bg_y = 10;
        int bg_w = textSize.width + 16;  // 文字宽度+padding
        int bg_h = textSize.height + 16; // 文字高度+padding
        rectangle(display_mat, Point(bg_x, bg_y), Point(bg_x + bg_w, bg_y + bg_h), Scalar(0, 0, 0), -1);
        putText(display_mat, fps_text, Point(bg_x + 8, bg_y + bg_h - 8), FONT_HERSHEY_SIMPLEX, fontScale, Scalar(0, 255, 0), thickness);
        
    draw_detect_result(display_mat, display_result, video_width, video_height);

    // 将绘制结果拷回原始buffer，避免花屏和闪烁
    memcpy(orig_img_mat.data, display_mat.data, display_mat.total() * display_mat.elemSize());
    ret = RK_MPI_SYS_SendMediaBuffer(RK_ID_VENC, 0, src_mb);
    if (ret != 0) {
        printf("ERROR: RK_MPI_SYS_SendMediaBuffer failed! ret=%d\n", ret);
    }
    ret = RK_MPI_MB_ReleaseBuffer(src_mb);
    if (ret != 0) {
        printf("ERROR: RK_MPI_MB_ReleaseBuffer failed! ret=%d\n", ret);
    }
    }
    
    // 释放预分配的缓冲区
    if (model_input_buffer) {
        free(model_input_buffer);
        model_input_buffer = NULL;
        printf("[RKNN] Released pre-allocated model input buffer\n");
    }
    
    // 释放模型
    release_yolo11_model(&app_ctx);
    deinit_post_process();
    return NULL;
}

// RTSP流媒体线程，从编码器获取H264数据，并将其推送到RTSP服务器
void *venc_rtsp_thread(void *args)
{
    pthread_detach(pthread_self());
    printf("[RTSP] RTSP thread started\n");
    MEDIA_BUFFER mb = NULL;
    
    // 初始化RTSP播放帧率计算
    if (!rtsp_fps_initialized) {
        clock_gettime(CLOCK_MONOTONIC, &rtsp_total_start);
        rtsp_fps_initialized = true;
    }
    
    while (!quit) {
        mb = RK_MPI_SYS_GetMediaBuffer(RK_ID_VENC, 0, -1);
        if (!mb) {
            printf("[RTSP] ERROR: RK_MPI_SYS_GetMediaBuffer get null buffer!\n");
            usleep(10000);
            continue;
        }
        
        if (g_rtsp_session) {
            void *data = RK_MPI_MB_GetPtr(mb);
            size_t size = RK_MPI_MB_GetSize(mb);
            uint64_t pts = RK_MPI_MB_GetTimestamp(mb);
            
            rtsp_tx_video(g_rtsp_session, (uint8_t*)data, size, pts);
            rtsp_do_event(g_rtsplive);
            
            // 计算RTSP播放帧率
            rtsp_total_frame_count++;
            
            if (rtsp_total_frame_count % 16 == 0) {  
                struct timespec rtsp_fps_current;
                clock_gettime(CLOCK_MONOTONIC, &rtsp_fps_current);
                
                double total_elapsed_time = (rtsp_fps_current.tv_sec - rtsp_total_start.tv_sec) + 
                                          (rtsp_fps_current.tv_nsec - rtsp_total_start.tv_nsec) / 1000000000.0;
                
                if (total_elapsed_time > 0 && rtsp_total_frame_count > 0) {
                    g_rtsp_streaming_fps = (float)rtsp_total_frame_count / total_elapsed_time;
                }
            }
        }
        
        RK_MPI_MB_ReleaseBuffer(mb);
        mb = NULL;
    }
    printf("[RTSP] RTSP thread exit\n");
    return NULL;
}
