#include "software_gpu.h"

#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/dmabuf.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_renderer.h>

/* GL_GUILTY_CONTEXT_RESET_KHR, and DRM_FORMAT_XRGB8888 */
#define GUILTY 0x8253u
#define XRGB8888 0x34325258u
/* As on a GPU, and more than Mesa needs. */
#define ROW_ALIGNMENT 256

typedef void (*gl_function)(void);

static struct {
    gl_function (*find)(const char *name);
    void *(*current_context)(void);
    /* The next context that asks is lost, or every one. */
    bool due, broken;
    void *lost_context;
} driver;

void software_gpu_use(void) {
    setenv("WLR_RENDERER", "gles2", 1);
    setenv("WLR_RENDERER_FORCE_SOFTWARE", "1", 1);
    /* Without threads a frame is complete once its commands are sent. */
    setenv("LP_NUM_THREADS", "0", 1);
}

bool software_gpu_used(void) {
    return getenv("WLR_RENDERER_FORCE_SOFTWARE") != NULL;
}

void software_gpu_reset(void) {
    driver.due = true;
}

void software_gpu_break(void) {
    driver.broken = true;
}

void software_gpu_repair(void) {
    driver.broken = false;
}

/* In hikaru itself a file is the order, and gone once it is carried out. */
static bool reset_ordered(void) {
    const char *order = getenv("SOFTWARE_GPU_RESET");
    return order != NULL && unlink(order) == 0;
}

/* wlroots asks before every frame. */
static unsigned int reset_status(void) {
    void *context = driver.current_context();
    if (driver.due || driver.broken || reset_ordered()) {
        driver.due = false;
        driver.lost_context = context;
    }
    return context != NULL && context == driver.lost_context ? GUILTY : 0;
}

/* wlroots calls this one and not that of the library, and gets every other
 * function of OpenGL from there. */
gl_function eglGetProcAddress(const char *name);
gl_function eglGetProcAddress(const char *name) {
    if (driver.find == NULL) {
        *(void **)&driver.find = dlsym(RTLD_NEXT, "eglGetProcAddress");
        *(void **)&driver.current_context = dlsym(RTLD_NEXT, "eglGetCurrentContext");
        assert(driver.find != NULL && driver.current_context != NULL);
    }
    return software_gpu_used() && strcmp(name, "glGetGraphicsResetStatusKHR") == 0 ?
        (gl_function)reset_status : driver.find(name);
}

/* Mesa, and LLVM under it, keep some memory until the process ends. What
 * Hikaru or wlroots would leave behind is still reported. */
const char *__lsan_default_suppressions(void);
const char *__lsan_default_suppressions(void) {
    return "leak:libgallium\nleak:libEGL_mesa\nleak:libLLVM\n";
}

bool software_gpu_draws(struct wlr_renderer *renderer, struct wlr_allocator *allocator) {
    const struct wlr_drm_format format = { .format = XRGB8888 };
    struct wlr_buffer *buffer = wlr_allocator_create_buffer(allocator, 64, 64, &format);
    struct wlr_render_pass *pass = buffer != NULL ? wlr_renderer_begin_buffer_pass(renderer, buffer, NULL) : NULL;
    const bool draws = pass != NULL && wlr_render_pass_submit(pass);
    wlr_buffer_drop(buffer);
    return draws;
}

/* ---- buffers ---- */

struct memory {
    struct wlr_buffer base;
    int fd;
    uint32_t format;
    size_t stride;
    size_t size;
    void *data;
};

static void memory_destroy(struct wlr_buffer *base) {
    struct memory *memory = wl_container_of(base, memory, base);
    wlr_buffer_finish(base);
    munmap(memory->data, memory->size);
    close(memory->fd);
    free(memory);
}

/* Mesa maps the file, and does not mind that it is no real dma-buf. Modifier 0
 * is linear: one row after the other. */
static bool memory_get_dmabuf(struct wlr_buffer *base, struct wlr_dmabuf_attributes *attributes) {
    struct memory *memory = wl_container_of(base, memory, base);
    *attributes = (struct wlr_dmabuf_attributes){
        .width = base->width, .height = base->height, .format = memory->format,
        .n_planes = 1,
        .stride = { (uint32_t)memory->stride }, .fd = { memory->fd }
    };
    return true;
}

static bool memory_begin_access(struct wlr_buffer *base, uint32_t flags, void **data, uint32_t *format,
        size_t *stride) {
    struct memory *memory = wl_container_of(base, memory, base);
    (void)flags;
    *data = memory->data;
    *format = memory->format;
    *stride = memory->stride;
    return true;
}

static void memory_end_access(struct wlr_buffer *base) {
    (void)base;
}

static const struct wlr_buffer_impl memory_impl = {
    .destroy = memory_destroy,
    .get_dmabuf = memory_get_dmabuf,
    .begin_data_ptr_access = memory_begin_access,
    .end_data_ptr_access = memory_end_access
};

static struct wlr_buffer *create_memory(struct wlr_allocator *allocator, int width, int height,
        const struct wlr_drm_format *format) {
    struct memory *memory = calloc(1, sizeof(*memory));
    (void)allocator;
    assert(memory != NULL);
    memory->stride = ((size_t)width * 4 + ROW_ALIGNMENT - 1) / ROW_ALIGNMENT * ROW_ALIGNMENT;
    memory->size = memory->stride * (size_t)height;
    memory->format = format->format;
    memory->fd = memfd_create("hikaru-test-buffer", MFD_CLOEXEC);
    assert(memory->fd >= 0 && ftruncate(memory->fd, (off_t)memory->size) == 0);
    memory->data = mmap(NULL, memory->size, PROT_READ | PROT_WRITE, MAP_SHARED, memory->fd, 0);
    assert(memory->data != MAP_FAILED);
    wlr_buffer_init(&memory->base, &memory_impl, width, height);
    return &memory->base;
}

static void destroy_allocator(struct wlr_allocator *allocator) {
    free(allocator);
}

static const struct wlr_allocator_interface allocator_impl = {
    .create_buffer = create_memory, .destroy = destroy_allocator
};

/* Hikaru calls this one. wlroots needs a device for the buffers of a renderer
 * that draws with OpenGL. For any other renderer its own choice is right. */
struct wlr_allocator *wlr_allocator_autocreate(struct wlr_backend *backend, struct wlr_renderer *renderer) {
    static struct wlr_allocator *(*choice)(struct wlr_backend *backend, struct wlr_renderer *renderer);
    if (!software_gpu_used() || (renderer->render_buffer_caps & WLR_BUFFER_CAP_DATA_PTR) != 0) {
        if (choice == NULL) {
            *(void **)&choice = dlsym(RTLD_NEXT, "wlr_allocator_autocreate");
            assert(choice != NULL);
        }
        return choice(backend, renderer);
    }
    struct wlr_allocator *allocator = calloc(1, sizeof(*allocator));
    assert(allocator != NULL);
    wlr_allocator_init(allocator, &allocator_impl, WLR_BUFFER_CAP_DMABUF | WLR_BUFFER_CAP_DATA_PTR);
    return allocator;
}
