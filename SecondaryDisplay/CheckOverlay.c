#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <xf86drm.h>
#include <string.h>
#include <xf86drmMode.h>

int main() {
  const char *dev = "/dev/dri/card1"; // 默认DRM设备节点
  int fd = open(dev, O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    perror("Failed to open DRM device");
    return -1;
  }

  // 获取平面资源
  drmModePlaneRes *plane_resources = drmModeGetPlaneResources(fd);
  if (!plane_resources) {
    perror("Failed to get plane resources");
    close(fd);
    return -1;
  }

  printf("Total planes found: %d\n", plane_resources->count_planes);
  int overlay_count = 0;

  // 遍历所有平面
  for (int i = 0; i < plane_resources->count_planes; i++) {
    drmModePlane *plane = drmModeGetPlane(fd, plane_resources->planes[i]);
    if (plane) {
      // 获取平面的属性列表以确定其类型
      drmModeObjectProperties *props = drmModeObjectGetProperties(
          fd, plane->plane_id, DRM_MODE_OBJECT_PLANE);
      if (props) {
        for (int j = 0; j < props->count_props; j++) {
          drmModePropertyRes *prop = drmModeGetProperty(fd, props->props[j]);
          if (prop && strcmp(prop->name, "type") == 0) {
            // 根据属性值判断平面类型
            if (props->prop_values[j] == DRM_PLANE_TYPE_OVERLAY) {
              printf("Found Overlay Plane: ID=%d\n", plane->plane_id);
              overlay_count++;
            }
          }
          if (prop)
            drmModeFreeProperty(prop);
        }
        drmModeFreeObjectProperties(props);
      }
      drmModeFreePlane(plane);
    }
  }

  printf("System supports at least %d Overlay Plane(s).\n", overlay_count);

  drmModeFreePlaneResources(plane_resources);
  close(fd);
  return 0;
}
