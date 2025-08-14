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

#include "./include/drm_func.h"

#include <dlfcn.h>           // 动态链接库操作

/**
 * @brief 初始化DRM设备上下文
 * @param drm_ctx DRM上下文结构体指针，用于存储DRM相关句柄和函数指针
 * @return int 成功返回DRM文件描述符(>=0)，失败返回-1
 * @description 该函数执行以下操作：
 *              1. 打开DRM设备文件 /dev/dri/card0
 *              2. 动态加载libdrm.so库
 *              3. 获取drmIoctl函数指针用于后续DRM操作
 * @note 需要确保系统中安装了libdrm库且路径正确
 */
int drm_init(drm_context *drm_ctx)
{
    static const char *card = "/dev/dri/card0";  // DRM设备节点路径，card0表示第一个GPU设备
    int flag = O_RDWR;                           // 读写权限标志
    int drm_fd = -1;                            // DRM设备文件描述符

    // 打开DRM设备文件，获取设备句柄
    drm_fd = open(card, flag);
    if (drm_fd < 0)
    {
        printf("failed to open %s\n", card);
        return -1;
    }

    // 动态加载libdrm.so库，RTLD_LAZY表示延迟绑定符号
    drm_ctx->drm_handle = dlopen("/usr/lib/libdrm.so", RTLD_LAZY);
    if (!drm_ctx->drm_handle)
    {
        printf("failed to dlopen /usr/lib/libdrm.so\n");
        drm_deinit(drm_ctx, drm_fd);
        return -1;
    }

    // 获取drmIoctl函数指针，用于执行DRM相关的ioctl操作
    drm_ctx->io_func = (FUNC_DRM_IOCTL)dlsym(drm_ctx->drm_handle, "drmIoctl");
    if (drm_ctx->io_func == NULL)
    {
        dlclose(drm_ctx->drm_handle);
        drm_ctx->drm_handle = NULL;
        drm_deinit(drm_ctx, drm_fd);
        printf("failed to dlsym drmIoctl\n");
        return -1;
    }
    return drm_fd;  // 返回DRM设备文件描述符
}

/**
 * @brief 清理和释放DRM设备资源
 * @param drm_ctx DRM上下文结构体指针
 * @param drm_fd DRM设备文件描述符
 * @description 该函数执行资源清理操作：
 *              1. 关闭动态链接库句柄
 *              2. 关闭DRM设备文件描述符
 * @note 应该在程序退出或DRM操作完成后调用此函数
 */
void drm_deinit(drm_context *drm_ctx, int drm_fd)
{
    // 关闭动态链接库句柄，释放libdrm.so
    if (drm_ctx->drm_handle)
    {
        dlclose(drm_ctx->drm_handle);
        drm_ctx->drm_handle = NULL;
    }
    // 关闭DRM设备文件描述符
    if (drm_fd > 0)
    {
        close(drm_fd);
    }
}

/**
 * @brief 分配DRM缓冲区并进行内存映射
 * @param drm_ctx DRM上下文结构体指针
 * @param drm_fd DRM设备文件描述符
 * @param TexWidth 纹理/缓冲区宽度（像素）
 * @param TexHeight 纹理/缓冲区高度（像素）
 * @param bpp 每像素位数(bits per pixel)
 * @param fd 输出参数：返回缓冲区对应的文件描述符
 * @param handle 输出参数：返回DRM对象句柄
 * @param actual_size 输出参数：返回实际分配的缓冲区大小
 * @return void* 成功返回映射的虚拟内存地址，失败返回NULL
 * @description 该函数执行完整的DRM缓冲区分配流程：
 *              1. 创建dumb buffer（简单缓冲区）
 *              2. 将handle转换为文件描述符
 *              3. 将缓冲区映射到用户空间虚拟地址
 * @note dumb buffer是DRM中最简单的缓冲区类型，适用于CPU访问
 */
void *drm_buf_alloc(drm_context *drm_ctx, int drm_fd, int TexWidth, int TexHeight, int bpp, int *fd, unsigned int *handle, size_t *actual_size)
{
    int ret;
    // 参数有效性检查
    if (drm_ctx == NULL)
    {
        printf("drm context is unvalid\n");
        return NULL;
    }
    char *map = NULL;

    void *vir_addr = NULL;                      // 虚拟内存地址
    struct drm_prime_handle fd_args;            // handle转fd的参数结构
    struct drm_mode_map_dumb mmap_arg;         // 内存映射参数结构
    struct drm_mode_destroy_dumb destory_arg;  // 销毁缓冲区参数结构

    struct drm_mode_create_dumb alloc_arg;      // 创建dumb buffer参数结构

    // 初始化分配参数结构体
    memset(&alloc_arg, 0, sizeof(alloc_arg));
    alloc_arg.bpp = bpp;              // 每像素位数
    alloc_arg.width = TexWidth;       // 缓冲区宽度
    alloc_arg.height = TexHeight;     // 缓冲区高度
    // alloc_arg.flags = ROCKCHIP_BO_CONTIG;  // 可选：连续内存标志

    // 第一步：创建dumb buffer，获取handle和size
    ret = drm_ctx->io_func(drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &alloc_arg);
    if (ret)
    {
        printf("failed to create dumb buffer: %s\n", strerror(errno));
        return NULL;
    }
    // 返回分配的handle和实际大小
    if (handle != NULL)
    {
        *handle = alloc_arg.handle;
    }
    if (actual_size != NULL)
    {
        *actual_size = alloc_arg.size;
    }
    // printf("create width=%u, height=%u, bpp=%u, size=%lu dumb buffer\n",alloc_arg.width,alloc_arg.height,alloc_arg.bpp,alloc_arg.size);
    // printf("out handle= %d\n",alloc_arg.handle);

    // 第二步：将handle转换为文件描述符
    memset(&fd_args, 0, sizeof(fd_args));
    fd_args.fd = -1;                    // 初始化fd为无效值
    fd_args.handle = alloc_arg.handle;  // 使用前面创建的handle
    fd_args.flags = 0;                  // 标志位
    ret = drm_ctx->io_func(drm_fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &fd_args);
    if (ret)
    {
        printf("rk-debug handle_to_fd failed ret=%d,err=%s, handle=%x \n", ret, strerror(errno), fd_args.handle);
        return NULL;
    }
    // printf("out fd = %d, drm fd: %d\n",fd_args.fd,drm_fd);
    // 返回文件描述符给调用者
    if (fd != NULL)
    {
        *fd = fd_args.fd;
    }

    // 第三步：映射缓冲区到用户空间虚拟地址
    memset(&mmap_arg, 0, sizeof(mmap_arg));
    mmap_arg.handle = alloc_arg.handle;  // 使用创建的handle

    ret = drm_ctx->io_func(drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &mmap_arg);
    if (ret)
    {
        printf("failed to create map dumb: %s\n", strerror(errno));
        vir_addr = NULL;
        goto destory_dumb;  // 出错时跳转到清理代码
    }
    // 执行内存映射，将物理内存映射到虚拟地址空间
    vir_addr = map = (char *)mmap(0, alloc_arg.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd, mmap_arg.offset);
    if (map == MAP_FAILED)
    {
        printf("failed to mmap buffer: %s\n", strerror(errno));
        vir_addr = NULL;
        goto destory_dumb;  // 出错时跳转到清理代码
    }
    // printf("alloc map=%x \n",map);
    return vir_addr;  // 成功返回虚拟地址

destory_dumb:
    // 错误处理：销毁已创建的dumb buffer
    memset(&destory_arg, 0, sizeof(destory_arg));
    destory_arg.handle = alloc_arg.handle;
    ret = drm_ctx->io_func(drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destory_arg);
    if (ret)
        printf("failed to destory dumb %d\n", ret);
    return vir_addr;  // 返回NULL（因为vir_addr在错误情况下被设置为NULL）
}

/**
 * @brief 销毁DRM缓冲区并释放相关资源
 * @param drm_ctx DRM上下文结构体指针
 * @param drm_fd DRM设备文件描述符
 * @param buf_fd 缓冲区对应的文件描述符
 * @param handle DRM对象句柄
 * @param drm_buf 映射的虚拟内存地址指针
 * @param size 缓冲区大小
 * @return int 成功返回0，失败返回-1
 * @description 该函数执行完整的缓冲区清理流程：
 *              1. 取消内存映射
 *              2. 销毁DRM dumb buffer
 *              3. 关闭文件描述符
 */
int drm_buf_destroy(drm_context *drm_ctx, int drm_fd, int buf_fd, int handle, void *drm_buf, size_t size)
{
    int ret = -1;
    // 参数有效性检查
    if (drm_buf == NULL)
    {
        printf("drm buffer is NULL\n");
        return -1;
    }

    // 第一步：取消内存映射，释放虚拟地址空间
    munmap(drm_buf, size);

    // 第二步：销毁DRM dumb buffer
    struct drm_mode_destroy_dumb destory_arg;
    memset(&destory_arg, 0, sizeof(destory_arg));
    destory_arg.handle = handle;  // 设置要销毁的handle
    ret = drm_ctx->io_func(drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destory_arg);
    if (ret)
        printf("failed to destory dumb %d, error=%s\n", ret, strerror(errno));
    
    // 第三步：关闭缓冲区文件描述符
    if (buf_fd > 0)
    {
        close(buf_fd);
    }

    return ret;  // 返回操作结果
}
