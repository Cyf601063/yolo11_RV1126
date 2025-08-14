# atk_yolo11_object_recognize

## 简介

本项目基于 Rockchip RKNN NPU 平台，集成 YOLO11 目标检测模型，支持摄像头实时采集、RGA硬件加速预处理、RKNN模型推理、检测结果后处理与画框、H264编码及RTSP实时推流。适用于 RV1126 平台的端侧智能视觉应用开发。

- 支持摄像头实时采集与推理
- 支持RTSP推流，便于远程访问检测结果
- 支持量化/非量化YOLO11模型（`.rknn`格式）
- 代码在正点原子RV1126开发板测试通过

## 依赖环境

- RKNN Toolkit 1.7.5（模型转换、推理工具包）
- OpenCV（图像处理与画框）
- easymedia、librtsp（多媒体与RTSP推流）
- RGA、drm等硬件加速库
- 交叉编译链（如arm-linux-gnueabihf-g++）

## 工程结构

- `atk_yolo11_object_recognize.cpp`：主程序，摄像头采集、通道绑定、推理与推流主流程
- `yolo11.cc/h`：YOLO11模型加载、推理、后处理
- `postprocess.cc/h`：检测框解析与NMS
- `drm_func.c/h`、`rga_func.c/h`：硬件加速相关
- `include/`：头文件与第三方依赖
- `lib/`、`librtsp/`：依赖库
- `yolo11n-precompile.rknn`：示例模型文件
- `coco_80_labels_list.txt`：类别标签
- `qt_yolo11/`：上位机Qt控制工具，实现远程控制开发板检测程序、拉流播放与结果保存，受限于Qt工作环境，请自行编译安装，将代码复制到你的Qt工程中即可

## 上位机Qt控制工具

本项目配套提供了 `qt_yolo11` 目录下的上位机Qt应用，可实现远程控制开发板目标检测程序的启动/停止，并在PC端实时播放检测视频流、自动保存检测结果。但由于RV1126开发板中的buildroot系统为精简的Linux系统，出于兼容性移植性与自动化批处理等因素考虑，所以我预先在开发板中写了脚本/root/start_detection.sh，qt实质上是调用此脚本，完成目标检测程序启动/停止。脚本具体内容如下：
#!/bin/bash
# 加载终端环境变量（添加存在性检查）
if [ -f ~/.bashrc ]; then
    source ~/.bashrc
fi
if [ -f /etc/profile ]; then
    source /etc/profile
fi

# 设置库路径
export LD_LIBRARY_PATH=$LD_LIBRARY_PATH:/oem/usr/lib

# 设置视频分辨率
export VIDEO_RESOLUTION=720x1280

# 检查参数
if [ -z "$1" ]; then
    echo "Usage: $0 <executable_path> [args...]"
    exit 1
fi

# 获取可执行文件目录
exe_path="$1"
exe_dir=$(dirname "$exe_path")
exe_name=$(basename "$exe_path")

# 切换到可执行文件目录
cd "$exe_dir" || exit 1
# 启动检测程序并输出PID
echo "Starting detection program..."
"$@" &
DETECT_PID=$!
echo "DETECT_PID=$DETECT_PID"

# 等待程序结束
wait $DETECT_PID

### 主要功能

- 通过SSH远程启动/停止开发板上的目标检测程序
- 支持密钥/密码两种SSH认证方式
- 自动检测RTSP流启动，调用ffplay在PC端播放检测视频
- 实时解析检测日志，自动保存检测结果为CSV文件
- 友好的图形界面，便于参数配置和操作

### 使用方法

1. **编译Qt程序**  
   使用Qt Creator编译 `qt_yolo11` 目录下工程。

2. **参数配置**  
   - 填写开发板IP、用户名、密码或私钥路径、目标检测程序路径（如 `/demo/bin/atk_yolo11_object_recognize`）
   - 支持选择密钥或密码认证

3. **启动检测**  
   - 点击“启动检测”按钮，程序将通过SSH远程执行开发板端检测程序，并自动检测RTSP流启动
   - 检测到RTSP流后，自动调用ffplay播放视频

4. **检测结果保存**  
   - 程序自动解析检测日志，将检测到的目标类别、坐标、置信度等信息保存为本地CSV文件，便于后续分析

5. **停止检测**  
   - 点击“停止检测”按钮，自动终止开发板检测进程和本地视频播放

### 依赖说明

- Qt5版本
- ffplay（需本地已安装ffmpeg工具包）
- Linux系统

### 典型流程

1. 上位机Qt工具通过SSH远程启动开发板端检测程序
2. 检测程序运行后，开发板推送RTSP流
3. 上位机自动拉取RTSP流并播放，同时解析检测日志
4. 检测结果自动保存为CSV，便于后续统计与分析

## 编译方法

1. 配置交叉编译环境
2. 进入工程目录，执行：

```bash
mkdir build && cd build
cmake ..
make -j4
```

编译成功后生成可执行文件 `atk_yolo11_object_recognize`。

## 单独运行方法

1. 将模型文件（如`yolo11n-precompile.rknn`）、标签文件、可执行文件放在同一目录
2. 连接摄像头，运行：

```bash
./atk_yolo11_object_recognize
```

- 默认使用 `/dev/video0` 采集，分辨率1280x720
- RTSP流地址为 `rtsp://<设备IP>:554/live/main_stream`
- 支持帧率跳帧策略，提升推理效率

## 工作流程

1. 摄像头采集图像，RGA硬件加速转RGB
2. 图像送入RKNN模型推理
3. 后处理解析检测框、类别、置信度
4. 画框后送H264编码
5. 通过RTSP推流实时输出
6. 上位机终端输入视频播放命令，例如:ffplay -fflags nobuffer -flags low_delay rtsp://192.168.3.217:554/live/main_stream

## 输入输出说明

- **输入**：摄像头实时视频流
- **输出**：RTSP推流（H264编码），可用ffplay播放器访问
- **检测结果**：支持COCO80类，画框叠加在视频流上

## 模型说明

- 预训练模型来源如下链接：https://github.com/airockchip/rknn_model_zoo
- 也可通过RKNN Toolkit 1.7.5自行转换训练好的YOLO11模型

## 致谢

- Rockchip RKNN团队
- 正点原子团队
- YOLO11开源社区
