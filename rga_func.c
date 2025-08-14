// Copyright (c) 2021 by Rockchip Electronics Co., Ltd. All Rights Reserved.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.


#include "./include/rga_func.h"  // RGA功能头文件

/**
 * @brief 初始化RGA环境
 * @param rga_ctx RGA上下文结构体指针
 * @return int 成功返回0，失败返回-1
 * @description 此函数执行如下操作：
 *              1. 动态加载librga.so
 *              2. 获取RGA相关函数指针
 *              3. 初始化RGA硬件环境
 * @note 在使用RGA功能前必须调用本函数
 */
int RGA_init(rga_context *rga_ctx)
{
    // 动态加载RGA库，RTLD_LAZY表示延迟加载
    rga_ctx->rga_handle = dlopen("/usr/lib/librga.so", RTLD_LAZY);
    if (!rga_ctx->rga_handle)
    {
        printf("dlopen /usr/lib/librga.so failed\n");
        return -1;
    }
    
    // 获取RGA初始化函数指针
    rga_ctx->init_func = (FUNC_RGA_INIT)dlsym(rga_ctx->rga_handle, "c_RkRgaInit");
    // 获取RGA反初始化函数指针
    rga_ctx->deinit_func = (FUNC_RGA_DEINIT)dlsym(rga_ctx->rga_handle, "c_RkRgaDeInit");
    // 获取RGA blit函数指针（图像缩放/拷贝）
    rga_ctx->blit_func = (FUNC_RGA_BLIT)dlsym(rga_ctx->rga_handle, "c_RkRgaBlit");
    
    // 初始化RGA硬件
    rga_ctx->init_func();
    return 0;
}

/**
 * @brief 使用文件描述符和物理地址进行图像缩放
 * @param rga_ctx RGA上下文结构体指针
 * @param src_fd 源图像文件描述符
 * @param src_w 源图像宽度
 * @param src_h 源图像高度
 * @param dst_phys 目标缓冲区物理地址
 * @param dst_w 目标图像宽度
 * @param dst_h 目标图像高度
 * @description 使用RGA硬件进行高效图像缩放：
 *              - 源图像通过文件描述符访问，需开启MMU
 *              - 目标图像使用物理地址，不用MMU
 *              - 支持RGB_888格式图像
 * @note 如需DMA加速，需保证物理内存连续
 */
void img_resize_fast(rga_context *rga_ctx, int src_fd, int src_w, int src_h, uint64_t dst_phys, int dst_w, int dst_h)
{
    // printf("rga use fd, src(%dx%d) -> dst(%dx%d)\n", src_w, src_h, dst_w, dst_h);

    if (rga_ctx->rga_handle)
    {
        int ret = 0;
        rga_info_t src, dst;  // RGA源/目标信息结构体

        // ================================ 填充源图像信息 ================================
        memset(&src, 0, sizeof(rga_info_t));
        src.fd = src_fd;        // 使用文件描述符
        src.mmuFlag = 1;        // 开启MMU支持
        // src.virAddr = (void *)psrc;  // 不用虚拟地址

        // ================================ 填充目标图像信息 ================================
        memset(&dst, 0, sizeof(rga_info_t));
        dst.fd = -1;            // 不用文件描述符
        dst.mmuFlag = 0;        // 不用MMU，直接用物理地址

// 兼容ARM和x86物理地址赋值
#if defined(__arm__)
        dst.phyAddr = (void *)((uint32_t)dst_phys);  // 32位ARM物理地址
#else
        dst.phyAddr = (void *)dst_phys;               // 64位物理地址
#endif

        dst.nn.nn_flag = 0;     // 不用神经网络加速

        // ================================ 设置源/目标区域 ================================
        // 设置源图像区域，起点(0,0)，宽高src_w/src_h，格式RGB_888
        rga_set_rect(&src.rect, 0, 0, src_w, src_h, src_w, src_h, RK_FORMAT_RGB_888);
        // 设置目标图像区域，起点(0,0)，宽高dst_w/dst_h，格式RGB_888
        rga_set_rect(&dst.rect, 0, 0, dst_w, dst_h, dst_w, dst_h, RK_FORMAT_RGB_888);

        // ================================ 执行RGA blit操作 ================================
        ret = rga_ctx->blit_func(&src, &dst, NULL);
        if (ret)
        {
            printf("c_RkRgaBlit error : %s\n", strerror(errno));
        }

        return;
    }
    return;
}

/**
 * @brief 使用虚拟地址进行图像缩放
 * @param rga_ctx RGA上下文结构体指针
 * @param src_virt 源图像虚拟地址
 * @param src_w 源图像宽度
 * @param src_h 源图像高度
 * @param dst_virt 目标图像虚拟地址
 * @param dst_w 目标图像宽度
 * @param dst_h 目标图像高度
 * @description 使用RGA硬件进行图像缩放，使用虚拟地址：
 *              - 源和目标图像都用虚拟地址
 *              - 需开启MMU地址映射
 *              - 若需跨进程共享请用物理地址
 * @note 适合用户空间内存缓冲区
 */
void img_resize_slow(rga_context *rga_ctx, void *src_virt, int src_w, int src_h, void *dst_virt, int dst_w, int dst_h)
{
    // printf("rga use virtual, src(%dx%d) -> dst(%dx%d)\n", src_w, src_h, dst_w, dst_h);

    if (rga_ctx->rga_handle)
    {
        int ret = 0;
        rga_info_t src, dst;  // RGA源/目标信息结构体

        // ================================ 填充源图像信息 ================================
        memset(&src, 0, sizeof(rga_info_t));
        src.fd = -1;                    // 不用文件描述符
        src.mmuFlag = 1;                // 开启MMU
        src.virAddr = (void *)src_virt; // 使用虚拟地址

        // ================================ 填充目标图像信息 ================================
        memset(&dst, 0, sizeof(rga_info_t));
        dst.fd = -1;            // 不用文件描述符
        dst.mmuFlag = 1;        // 开启MMU
        dst.virAddr = dst_virt; // 使用虚拟地址

        dst.nn.nn_flag = 0;     // 不用神经网络加速

        // ================================ 设置源/目标区域 ================================
        // 设置源图像区域，起点(0,0)，宽高src_w/src_h，格式RGB_888
        rga_set_rect(&src.rect, 0, 0, src_w, src_h, src_w, src_h, RK_FORMAT_RGB_888);
        // 设置目标图像区域，起点(0,0)，宽高dst_w/dst_h，格式RGB_888
        rga_set_rect(&dst.rect, 0, 0, dst_w, dst_h, dst_w, dst_h, RK_FORMAT_RGB_888);

        // ================================ 执行RGA blit操作 ================================
        ret = rga_ctx->blit_func(&src, &dst, NULL);
        if (ret)
        {
            printf("c_RkRgaBlit error : %s\n", strerror(errno));
        }

        return;
    }
    return;
}

/**
 * @brief 反初始化RGA环境
 * @param rga_ctx RGA上下文结构体指针
 * @return int 当前实现未返回有效值，建议return 0;
 * @description 释放RGA相关资源：
 *              1. 关闭动态库句柄
 *              2. 置空指针
 * @note 程序退出前应调用本函数释放资源
 */
int RGA_deinit(rga_context *rga_ctx)
{
    // 检查RGA句柄是否有效
    if(rga_ctx->rga_handle)
    {
        // 关闭动态库句柄
        dlclose(rga_ctx->rga_handle);
        // 置空指针，防止野指针
        rga_ctx->rga_handle = NULL;
    }
    // 注意：当前函数为int型但未返回值，建议return 0;
}