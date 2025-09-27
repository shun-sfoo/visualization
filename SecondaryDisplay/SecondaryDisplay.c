#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define DRM_DEVICE "/dev/dri/card1"
#define DISPLAY_DURATION 5 // 显示5秒

// 帧缓冲区结构
struct buffer_object {
  uint32_t width;
  uint32_t height;
  uint32_t pitch;
  uint32_t handle;
  uint32_t size;
  uint32_t *vaddr;
  uint32_t fb_id;
};

// 全局变量
static int drm_fd;
static drmModeConnector *connector = NULL;
static drmModeCrtc *crtc = NULL;
static drmModeRes *resources = NULL;
static struct buffer_object buf;

/**
 * 创建帧缓冲区
 */
static int create_framebuffer(uint32_t width, uint32_t height) {
  struct drm_mode_create_dumb create_req;
  struct drm_mode_map_dumb map_req;
  int ret;

  // 初始化创建请求
  memset(&create_req, 0, sizeof(create_req));
  create_req.width = width;
  create_req.height = height;
  create_req.bpp = 32; // 32位色深，ARGB8888格式

  // 创建dumb buffer
  ret = drmIoctl(drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &create_req);
  if (ret < 0) {
    fprintf(stderr, "无法创建dumb buffer: %s\n", strerror(errno));
    return ret;
  }

  buf.width = width;
  buf.height = height;
  buf.pitch = create_req.pitch;
  buf.handle = create_req.handle;
  buf.size = create_req.size;

  // 注册为framebuffer
  ret = drmModeAddFB(drm_fd, width, height, 24, 32, buf.pitch, buf.handle,
                     &buf.fb_id);
  if (ret) {
    fprintf(stderr, "无法添加framebuffer: %s\n", strerror(errno));
    return ret;
  }

  // 映射buffer到用户空间
  memset(&map_req, 0, sizeof(map_req));
  map_req.handle = buf.handle;
  ret = drmIoctl(drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &map_req);
  if (ret) {
    fprintf(stderr, "无法映射dumb buffer: %s\n", strerror(errno));
    return ret;
  }

  buf.vaddr = mmap(0, buf.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd,
                   map_req.offset);
  if (buf.vaddr == MAP_FAILED) {
    fprintf(stderr, "mmap失败: %s\n", strerror(errno));
    return -1;
  }

  printf("创建framebuffer成功: %dx%d, fb_id: %u\n", width, height, buf.fb_id);
  return 0;
}

/**
 * 绘制从红色到蓝色的水平渐变色
 */
static void draw_gradient(void) {
  uint32_t x, y;
  uint32_t color;
  uint8_t r, g, b;

  printf("开始绘制渐变色...\n");

  for (y = 0; y < buf.height; y++) {
    for (x = 0; x < buf.width; x++) {
      // 计算渐变：从左到右，红色(255,0,0)到蓝色(0,0,255)
      r = 255 * (buf.width - x) / buf.width; // 红色分量从左到右减少
      g = 0;                                 // 绿色分量保持为0
      b = 255 * x / buf.width;               // 蓝色分量从左到右增加

      // ARGB格式 (0xFFRRGGBB)
      color = (0xFF << 24) | (r << 16) | (g << 8) | b;
      buf.vaddr[y * (buf.pitch / 4) + x] = color;
    }
  }

  printf("渐变色绘制完成\n");
}

/**
 * 清理资源
 */
static void cleanup(void) {
  printf("开始清理资源...\n");

  if (buf.vaddr) {
    munmap(buf.vaddr, buf.size);
    buf.vaddr = NULL;
  }

  if (buf.fb_id) {
    drmModeRmFB(drm_fd, buf.fb_id);
    buf.fb_id = 0;
  }

  if (buf.handle) {
    struct drm_mode_destroy_dumb destroy_req = {.handle = buf.handle};
    drmIoctl(drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy_req);
    buf.handle = 0;
  }

  if (crtc) {
    // 恢复原来的CRTC设置
    drmModeSetCrtc(drm_fd, crtc->crtc_id, crtc->buffer_id, crtc->x, crtc->y,
                   &connector->connector_id, 1, &crtc->mode);
    drmModeFreeCrtc(crtc);
    crtc = NULL;
  }

  if (connector) {
    drmModeFreeConnector(connector);
    connector = NULL;
  }

  if (resources) {
    drmModeFreeResources(resources);
    resources = NULL;
  }

  if (drm_fd >= 0) {
    close(drm_fd);
    drm_fd = -1;
  }

  printf("资源清理完成\n");
}

/**
 * 初始化DRM设备
 */
static int init_drm(void) {
  int ret;
  int i;

  printf("打开DRM设备: %s\n", DRM_DEVICE);

  // 打开DRM设备
  drm_fd = open(DRM_DEVICE, O_RDWR | O_CLOEXEC);
  if (drm_fd < 0) {
    fprintf(stderr, "无法打开DRM设备: %s\n", strerror(errno));
    return -1;
  }

  // 检查是否支持dumb buffer
  uint64_t has_dumb;
  if (drmGetCap(drm_fd, DRM_CAP_DUMB_BUFFER, &has_dumb) < 0 || !has_dumb) {
    fprintf(stderr, "DRM设备不支持dumb buffers\n");
    cleanup();
    return -1;
  }

  // 获取资源
  resources = drmModeGetResources(drm_fd);
  if (!resources) {
    fprintf(stderr, "无法获取DRM资源: %s\n", strerror(errno));
    cleanup();
    return -1;
  }

  printf("找到 %d 个连接器\n", resources->count_connectors);

  // 查找已连接的连接器
  for (i = 0; i < resources->count_connectors; i++) {
    connector = drmModeGetConnector(drm_fd, resources->connectors[i]);
    if (!connector) {
      continue;
    }

    if (connector->connection == DRM_MODE_CONNECTED &&
        connector->count_modes > 0) {
      printf("找到已连接的连接器: ID=%d, 类型=%d\n", connector->connector_id,
             connector->connector_type);
      break;
    }

    drmModeFreeConnector(connector);
    connector = NULL;
  }

  if (!connector) {
    fprintf(stderr, "未找到已连接的显示器\n");
    cleanup();
    return -1;
  }

  // 使用第一个显示模式
  drmModeModeInfo mode = connector->modes[0];
  printf("显示模式: %dx%d@%dHz\n", mode.hdisplay, mode.vdisplay, mode.vrefresh);

  // 获取CRTC
  if (connector->encoder_id) {
    drmModeEncoder *encoder = drmModeGetEncoder(drm_fd, connector->encoder_id);
    if (encoder) {
      crtc = drmModeGetCrtc(drm_fd, encoder->crtc_id);
      drmModeFreeEncoder(encoder);
    }
  }

  if (!crtc) {
    // 如果没有活动的CRTC，使用第一个可用的
    crtc = drmModeGetCrtc(drm_fd, resources->crtcs[0]);
  }

  if (!crtc) {
    fprintf(stderr, "无法获取CRTC\n");
    cleanup();
    return -1;
  }

  // 创建framebuffer
  ret = create_framebuffer(mode.hdisplay, mode.vdisplay);
  if (ret) {
    cleanup();
    return ret;
  }

  return 0;
}

int main(int argc, char *argv[]) {
  int ret;

  printf("=== DRM渐变色演示程序 ===\n");

  // 初始化DRM
  ret = init_drm();
  if (ret) {
    fprintf(stderr, "DRM初始化失败\n");
    return 1;
  }

  // 绘制渐变色
  draw_gradient();

  // 设置CRTC显示我们的framebuffer
  drmModeModeInfo mode = connector->modes[0];
  ret = drmModeSetCrtc(drm_fd, crtc->crtc_id, buf.fb_id, 0, 0,
                       &connector->connector_id, 1, &mode);
  if (ret) {
    fprintf(stderr, "设置CRTC失败: %s\n", strerror(errno));
    cleanup();
    return 1;
  }

  printf("渐变色已显示在屏幕上，等待 %d 秒...\n", DISPLAY_DURATION);
  sleep(DISPLAY_DURATION);

  // 清理资源
  cleanup();

  printf("程序正常退出\n");
  return 0;
}
