/* Spruce - Metal 2D renderer: pipelines, glyph atlas and draw-list consumer
 *
 * Structural mirror of src/render/vk/vk_renderer.c so both renderers stay
 * in lockstep:
 *   - same SpShapeVertex (60 B) / SpTextVertex (20 B) layouts as vertex data
 *   - same index type (u32), same draw loop over SpDrawCmd with logical
 *     clip rectangles scaled to pixel scissor rects (floor/ceil + clamp)
 *   - same blending: srcAlpha / oneMinusSrcAlpha (rgb), one / oneMinusSrcAlpha
 *     (alpha), written into a BGRA8Unorm target (matching the Vulkan
 *     renderer's preferred UNORM swapchain format)
 *   - same R8 coverage atlas uploaded whenever the atlas generation changes
 *   - one frame in flight: a dispatch semaphore released by the previous
 *     command buffer's completion handler (analogous to the Vulkan fence)
 * The vertex shaders flip y when converting logical coordinates to clip
 * space (Metal clip space is y-up; see the Metal shaders).
 */
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Foundation/Foundation.h>

#include "spruce/spruce_metal.h"
#include "spruce/draw.h"

#include "sp_embedded_metal.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static void set_err(char *err, size_t n, const char *fmt, ...) {
    if (!err || n == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

struct SpMetalRenderer {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLLibrary> library;
    id<MTLRenderPipelineState> pipe_shape;
    id<MTLRenderPipelineState> pipe_text;
    id<MTLSamplerState> sampler;

    id<MTLTexture> atlas;
    uint32_t atlas_w, atlas_h;
    uint64_t atlas_gen;
    bool atlas_ready;

    id<MTLBuffer> shape_vb, shape_ib, text_vb, text_ib;
    NSUInteger shape_vb_cap, shape_ib_cap, text_vb_cap, text_ib_cap;

    dispatch_semaphore_t in_flight;
    bool submitted;

    /* onscreen (CAMetalLayer) or offscreen (readback texture) */
    CAMetalLayer *layer;
    id<MTLTexture> target;
    uint32_t target_w, target_h;
};

/* ---- shader library -------------------------------------------------------- */

static id<MTLLibrary> compile_library(id<MTLDevice> device, char *err, size_t err_size) {
    /* Source compilation is slow; cache the compiled library for the process
     * so creating multiple renderers on the same device does not recompile. */
    static NSObject *cache_lock = nil;
    static id<MTLDevice> cached_device = nil;
    static id<MTLLibrary> cached_library = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        cache_lock = [[NSObject alloc] init];
    });
    @synchronized(cache_lock) {
        if (cached_library && cached_device == device) return cached_library;

        /* All four stages live in one library; they are independent functions. */
        NSString *src = [NSString stringWithFormat:
            @"%s\n%s\n%s\n%s\n",
            sp_msl_ui_shape_vert, sp_msl_ui_shape_frag,
            sp_msl_ui_text_vert, sp_msl_ui_text_frag];
        NSError *error = nil;
        id<MTLLibrary> lib = [device newLibraryWithSource:src options:nil error:&error];
        if (!lib) {
            set_err(err, err_size, "Metal shader compile failed: %s",
                    error.localizedDescription.UTF8String ? error.localizedDescription.UTF8String
                                                         : "unknown error");
            return nil;
        }
        cached_device = device;
        cached_library = lib;
        return lib;
    }
}

/* ---- pipelines ------------------------------------------------------------- */

static id<MTLRenderPipelineState> make_pipeline(SpMetalRenderer *r, NSString *vert, NSString *frag,
                                                MTLVertexDescriptor *vd, char *err,
                                                size_t err_size) {
    MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
    d.label = [NSString stringWithFormat:@"spruce %@", frag];
    d.vertexFunction = [r->library newFunctionWithName:vert];
    d.fragmentFunction = [r->library newFunctionWithName:frag];
    if (!d.vertexFunction || !d.fragmentFunction) {
        set_err(err, err_size, "Metal shader function not found (%s / %s)",
                vert.UTF8String, frag.UTF8String);
        return nil;
    }
    d.vertexDescriptor = vd;
    /* BGRA8Unorm matches the Vulkan renderer's preferred swapchain format:
     * straight 8-bit UNORM, blending in UNORM space. */
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    /* Vulkan: srcColor=SRC_ALPHA, dstColor=ONE_MINUS_SRC_ALPHA, op=ADD;
     *         srcAlpha=ONE, dstAlpha=ONE_MINUS_SRC_ALPHA, op=ADD. */
    d.colorAttachments[0].blendingEnabled = YES;
    d.colorAttachments[0].rgbBlendOperation = MTLBlendOperationAdd;
    d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    d.colorAttachments[0].alphaBlendOperation = MTLBlendOperationAdd;
    d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
    d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    d.colorAttachments[0].writeMask = MTLColorWriteMaskAll;

    NSError *error = nil;
    id<MTLRenderPipelineState> p = [r->device newRenderPipelineStateWithDescriptor:d
                                                                             error:&error];
    if (!p) {
        set_err(err, err_size, "Metal pipeline creation failed (%s): %s", frag.UTF8String,
                error.localizedDescription.UTF8String ? error.localizedDescription.UTF8String
                                                     : "unknown error");
    }
    return p;
}

static MTLVertexDescriptor *shape_vertex_desc(void) {
    MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
    vd.attributes[0].format = MTLVertexFormatFloat2;
    vd.attributes[0].offset = offsetof(SpShapeVertex, x);
    vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat2;
    vd.attributes[1].offset = offsetof(SpShapeVertex, lx);
    vd.attributes[1].bufferIndex = 0;
    vd.attributes[2].format = MTLVertexFormatFloat2;
    vd.attributes[2].offset = offsetof(SpShapeVertex, hx);
    vd.attributes[2].bufferIndex = 0;
    /* VK_FORMAT_R8G8B8A8_UNORM -> UChar4Normalized (identical 0..1 mapping) */
    vd.attributes[3].format = MTLVertexFormatUChar4Normalized;
    vd.attributes[3].offset = offsetof(SpShapeVertex, color);
    vd.attributes[3].bufferIndex = 0;
    vd.attributes[4].format = MTLVertexFormatUChar4Normalized;
    vd.attributes[4].offset = offsetof(SpShapeVertex, color2);
    vd.attributes[4].bufferIndex = 0;
    vd.attributes[5].format = MTLVertexFormatUChar4Normalized;
    vd.attributes[5].offset = offsetof(SpShapeVertex, border_color);
    vd.attributes[5].bufferIndex = 0;
    vd.attributes[6].format = MTLVertexFormatFloat;
    vd.attributes[6].offset = offsetof(SpShapeVertex, radius);
    vd.attributes[6].bufferIndex = 0;
    vd.attributes[7].format = MTLVertexFormatFloat;
    vd.attributes[7].offset = offsetof(SpShapeVertex, softness);
    vd.attributes[7].bufferIndex = 0;
    vd.attributes[8].format = MTLVertexFormatFloat;
    vd.attributes[8].offset = offsetof(SpShapeVertex, border);
    vd.attributes[8].bufferIndex = 0;
    vd.attributes[9].format = MTLVertexFormatFloat;
    vd.attributes[9].offset = offsetof(SpShapeVertex, kind);
    vd.attributes[9].bufferIndex = 0;
    vd.attributes[10].format = MTLVertexFormatFloat;
    vd.attributes[10].offset = offsetof(SpShapeVertex, start_angle);
    vd.attributes[10].bufferIndex = 0;
    vd.attributes[11].format = MTLVertexFormatFloat;
    vd.attributes[11].offset = offsetof(SpShapeVertex, sweep_angle);
    vd.attributes[11].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(SpShapeVertex);
    vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
    return vd;
}

static MTLVertexDescriptor *text_vertex_desc(void) {
    MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
    vd.attributes[0].format = MTLVertexFormatFloat2;
    vd.attributes[0].offset = offsetof(SpTextVertex, x);
    vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat2;
    vd.attributes[1].offset = offsetof(SpTextVertex, u);
    vd.attributes[1].bufferIndex = 0;
    vd.attributes[2].format = MTLVertexFormatUChar4Normalized;
    vd.attributes[2].offset = offsetof(SpTextVertex, color);
    vd.attributes[2].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(SpTextVertex);
    vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
    return vd;
}

/* ---- buffers ---------------------------------------------------------------- */

/* Grows like ensure_buf() in the Vulkan renderer: power-of-two capacity,
 * reused while large enough. The previous submission must have completed
 * before a buffer is written or replaced. */
static bool ensure_buffer(SpMetalRenderer *r, id<MTLBuffer> __strong *buf, NSUInteger *cap,
                          NSUInteger need, NSString *label) {
    if (*buf && *cap >= need) return true;
    NSUInteger ncap = *cap ? *cap : 4096;
    while (ncap < need) ncap *= 2;
    id<MTLBuffer> nb = [r->device newBufferWithLength:ncap
                                              options:MTLResourceStorageModeShared];
    if (!nb) return false;
    nb.label = label;
    *buf = nb; /* ARC releases the replaced buffer */
    *cap = ncap;
    return true;
}

static id<MTLTexture> make_offscreen_target(SpMetalRenderer *r, uint32_t w, uint32_t h) {
    MTLTextureDescriptor *d = [[MTLTextureDescriptor alloc] init];
    d.pixelFormat = MTLPixelFormatBGRA8Unorm;
    d.width = w;
    d.height = h;
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    /* CPU readback: shared storage on unified-memory GPUs; managed (with an
     * explicit blit synchronize before getBytes) on discrete GPUs. */
    BOOL unified = NO;
    if (@available(macOS 10.15, *)) unified = r->device.hasUnifiedMemory;
    d.storageMode = unified ? MTLStorageModeShared : MTLStorageModeManaged;
    return [r->device newTextureWithDescriptor:d];
}

/* ---- atlas ------------------------------------------------------------------ */

static void destroy_atlas_texture(SpMetalRenderer *r) {
    r->atlas = nil;
    r->atlas_w = r->atlas_h = 0;
    r->atlas_ready = false;
}

static bool upload_atlas(SpMetalRenderer *r, const SpAtlas *atlas) {
    if (!atlas || !atlas->pixels || atlas->width == 0 || atlas->height == 0) return false;
    if (r->atlas_ready && r->atlas_gen == atlas->generation && r->atlas_w == atlas->width &&
        r->atlas_h == atlas->height)
        return true;
    if (!r->atlas || r->atlas_w != atlas->width || r->atlas_h != atlas->height) {
        destroy_atlas_texture(r);
        MTLTextureDescriptor *d = [[MTLTextureDescriptor alloc] init];
        d.pixelFormat = MTLPixelFormatR8Unorm;
        d.width = atlas->width;
        d.height = atlas->height;
        d.usage = MTLTextureUsageShaderRead;
        r->atlas = [r->device newTextureWithDescriptor:d];
        r->atlas_w = atlas->width;
        r->atlas_h = atlas->height;
        if (!r->atlas) return false;
    }
    /* Single-channel coverage upload, mirroring the Vulkan transfer path. */
    MTLRegion region = MTLRegionMake2D(0, 0, atlas->width, atlas->height);
    [r->atlas replaceRegion:region mipmapLevel:0 withBytes:atlas->pixels
                bytesPerRow:atlas->width];
    r->atlas_ready = true;
    r->atlas_gen = atlas->generation;
    return true;
}

/* ---- public API -------------------------------------------------------------- */

SpMetalRenderer *sp_metal_create(const SpMetalSurfaceDesc *surface, char *err, size_t err_size) {
    if (err && err_size) err[0] = '\0';
    if (!surface) {
        set_err(err, err_size, "invalid surface descriptor");
        return NULL;
    }
    if (surface->type == SP_METAL_SURFACE_MACOS && !surface->window) {
        set_err(err, err_size, "MACOS surface requires window = CAMetalLayer*");
        return NULL;
    }
    if (surface->type != SP_METAL_SURFACE_MACOS && surface->type != SP_METAL_SURFACE_OFFSCREEN) {
        set_err(err, err_size, "unsupported Metal surface type (%d)", (int)surface->type);
        return NULL;
    }

    SpMetalRenderer *r = (SpMetalRenderer *)calloc(1, sizeof(SpMetalRenderer));
    if (!r) return NULL;

    r->device = MTLCreateSystemDefaultDevice();
    if (!r->device) {
        set_err(err, err_size, "no Metal-capable GPU found");
        sp_metal_destroy(r);
        return NULL;
    }
    r->queue = [r->device newCommandQueue];
    if (!r->queue) {
        set_err(err, err_size, "MTLCreateCommandQueue failed");
        sp_metal_destroy(r);
        return NULL;
    }
    r->library = compile_library(r->device, err, err_size);
    if (!r->library) {
        sp_metal_destroy(r);
        return NULL;
    }

    r->pipe_shape = make_pipeline(r, @"ui_shape_vert", @"ui_shape_frag", shape_vertex_desc(),
                                  err, err_size);
    if (!r->pipe_shape) {
        sp_metal_destroy(r);
        return NULL;
    }
    r->pipe_text = make_pipeline(r, @"ui_text_vert", @"ui_text_frag", text_vertex_desc(),
                                 err, err_size);
    if (!r->pipe_text) {
        sp_metal_destroy(r);
        return NULL;
    }

    /* Linear filtering, clamp-to-edge, no mips: matches the Vulkan sampler. */
    MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
    sd.minFilter = MTLSamplerMinMagFilterLinear;
    sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterNotMipmapped;
    sd.sAddressMode = MTLSamplerAddressModeClampToEdge;
    sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
    r->sampler = [r->device newSamplerStateWithDescriptor:sd];
    if (!r->sampler) {
        set_err(err, err_size, "MTLCreateSamplerState failed");
        sp_metal_destroy(r);
        return NULL;
    }

    /* A completion notification, not an initially available frame slot. */
    r->in_flight = dispatch_semaphore_create(0);
    r->submitted = false;

    if (surface->type == SP_METAL_SURFACE_MACOS) {
        r->layer = (__bridge CAMetalLayer *)surface->window;
        r->layer.device = r->device;
        r->layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        r->layer.framebufferOnly = YES; /* present path; parity uses OFFSCREEN */
        r->layer.maximumDrawableCount = 3; /* mirrors minImageCount + 1 */
    } else {
        /* The offscreen target is created lazily in sp_metal_render from the
         * SpFrame size, matching the Vulkan backend's behavior. */
        r->layer = nil;
        r->target = nil;
        r->target_w = 0;
        r->target_h = 0;
    }
    return r;
}

void sp_metal_destroy(SpMetalRenderer *r) {
    if (!r) return;
    sp_metal_wait_idle(r);
    r->device = nil;
    r->queue = nil;
    r->library = nil;
    r->pipe_shape = nil;
    r->pipe_text = nil;
    r->sampler = nil;
    destroy_atlas_texture(r);
    r->shape_vb = nil;
    r->shape_ib = nil;
    r->text_vb = nil;
    r->text_ib = nil;
    r->layer = nil;
    r->target = nil;
    if (r->in_flight) {
        r->in_flight = nil; /* ARC releases the semaphore */
    }
    free(r);
}

void sp_metal_wait_idle(SpMetalRenderer *r) {
    if (!r || !r->queue) return;
    if (r->submitted) {
        /* Mirror of vkWaitForFences(): drain the one in-flight frame. */
        dispatch_semaphore_wait(r->in_flight, DISPATCH_TIME_FOREVER);
        r->submitted = false;
    }
    id<MTLCommandBuffer> cb = [r->queue commandBuffer];
    [cb commit];
    [cb waitUntilCompleted];
}

static bool render_frame(SpMetalRenderer *r, const SpFrame *frame) {
    if (!r || !frame || !frame->draw_list) return false;
    if (frame->width <= 0.0f || frame->height <= 0.0f) return false;
    float scale = frame->scale > 0.0f ? frame->scale : 1.0f;
    uint32_t px_w = (uint32_t)lroundf(frame->width * scale);
    uint32_t px_h = (uint32_t)lroundf(frame->height * scale);
    if (px_w == 0 || px_h == 0) return false;

    /* One frame in flight: before touching shared buffers, wait for the
     * previous command buffer (same ordering as the Vulkan fence wait). */
    if (r->submitted) {
        dispatch_semaphore_wait(r->in_flight, DISPATCH_TIME_FOREVER);
        r->submitted = false;
    }

    if (frame->atlas && !upload_atlas(r, frame->atlas)) return false;

    /* Acquire the render target. */
    id<CAMetalDrawable> drawable = nil;
    if (r->layer) {
        CGSize ds = r->layer.drawableSize;
        if ((uint32_t)lroundf(ds.width) != px_w || (uint32_t)lroundf(ds.height) != px_h) {
            r->layer.drawableSize = CGSizeMake(px_w, px_h);
            r->layer.contentsScale = scale;
        }
        drawable = [r->layer nextDrawable];
        if (!drawable) return false;
    } else if (!r->target || r->target_w != px_w || r->target_h != px_h) {
        /* Offscreen target is recreated on size change (recreate_swapchain analog). */
        r->target = nil;
        r->target = make_offscreen_target(r, px_w, px_h);
        if (!r->target) return false;
        r->target_w = px_w;
        r->target_h = px_h;
    }
    id<MTLTexture> tex = r->layer ? drawable.texture : r->target;

    const SpDrawList *dl = frame->draw_list;
    NSUInteger svb = (NSUInteger)dl->shape_vertex_count * sizeof(SpShapeVertex);
    NSUInteger sib = (NSUInteger)dl->shape_index_count * sizeof(uint32_t);
    NSUInteger tvb = (NSUInteger)dl->text_vertex_count * sizeof(SpTextVertex);
    NSUInteger tib = (NSUInteger)dl->text_index_count * sizeof(uint32_t);

    if (svb) {
        if (!ensure_buffer(r, &r->shape_vb, &r->shape_vb_cap, svb, @"spruce shape vb"))
            return false;
        memcpy(r->shape_vb.contents, dl->shape_vertices, (size_t)svb);
    }
    if (sib) {
        if (!ensure_buffer(r, &r->shape_ib, &r->shape_ib_cap, sib, @"spruce shape ib"))
            return false;
        memcpy(r->shape_ib.contents, dl->shape_indices, (size_t)sib);
    }
    if (tvb) {
        if (!ensure_buffer(r, &r->text_vb, &r->text_vb_cap, tvb, @"spruce text vb"))
            return false;
        memcpy(r->text_vb.contents, dl->text_vertices, (size_t)tvb);
    }
    if (tib) {
        if (!ensure_buffer(r, &r->text_ib, &r->text_ib_cap, tib, @"spruce text ib"))
            return false;
        memcpy(r->text_ib.contents, dl->text_indices, (size_t)tib);
    }

    id<MTLCommandBuffer> cb = [r->queue commandBuffer];
    if (!cb) return false;
    cb.label = @"spruce frame";

    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = tex;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    SpColor cc = frame->clear_color;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(
        cc.r < 0.0f ? 0.0f : (cc.r > 1.0f ? 1.0f : cc.r),
        cc.g < 0.0f ? 0.0f : (cc.g > 1.0f ? 1.0f : cc.g),
        cc.b < 0.0f ? 0.0f : (cc.b > 1.0f ? 1.0f : cc.b),
        cc.a < 0.0f ? 0.0f : (cc.a > 1.0f ? 1.0f : cc.a));

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    if (!enc) return false;
    enc.label = @"spruce ui";
    [enc setViewport:(MTLViewport){ 0.0, 0.0, (double)px_w, (double)px_h, 0.0, 1.0 }];

    float sx = (float)px_w / frame->width;
    float sy = (float)px_h / frame->height;
    /* Push-constant analog: { logical_size, pixel_scale, pad } in logical
     * units, matching the Vulkan push constant block. */
    struct {
        float logical_size[2];
        float pixel_scale;
        float pad;
    } pcs = { { frame->width, frame->height }, sx, 0.0f };
    [enc setVertexBytes:&pcs length:sizeof(pcs) atIndex:1];

    int cur_pipeline = -1;
    for (uint32_t i = 0; i < dl->cmd_count; i++) {
        const SpDrawCmd *dc = &dl->cmds[i];
        if (dc->index_count == 0) continue;
        if (dc->pipeline != SP_PIPELINE_SHAPE && dc->pipeline != SP_PIPELINE_TEXT) continue;
        if (dc->pipeline == SP_PIPELINE_TEXT && !r->atlas_ready) continue;
        if (dc->clip.w <= 0.0f || dc->clip.h <= 0.0f) continue;

        /* Same scissor conversion as the Vulkan renderer. */
        int x0 = (int)floorf(dc->clip.x * sx);
        int y0 = (int)floorf(dc->clip.y * sy);
        int x1 = (int)ceilf((dc->clip.x + dc->clip.w) * sx);
        int y1 = (int)ceilf((dc->clip.y + dc->clip.h) * sy);
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > (int)px_w) x1 = (int)px_w;
        if (y1 > (int)px_h) y1 = (int)px_h;
        if (x1 <= x0 || y1 <= y0) continue;
        MTLScissorRect sc;
        sc.x = (NSUInteger)x0;
        sc.y = (NSUInteger)y0;
        sc.width = (NSUInteger)(x1 - x0);
        sc.height = (NSUInteger)(y1 - y0);
        [enc setScissorRect:sc];

        if ((int)dc->pipeline != cur_pipeline) {
            if (dc->pipeline == SP_PIPELINE_SHAPE) {
                [enc setRenderPipelineState:r->pipe_shape];
                [enc setVertexBuffer:r->shape_vb offset:0 atIndex:0];
            } else {
                [enc setRenderPipelineState:r->pipe_text];
                [enc setVertexBuffer:r->text_vb offset:0 atIndex:0];
                [enc setFragmentTexture:r->atlas atIndex:0];
                [enc setFragmentSamplerState:r->sampler atIndex:0];
            }
            cur_pipeline = (int)dc->pipeline;
        }
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                       indexCount:dc->index_count
                        indexType:MTLIndexTypeUInt32
                      indexBuffer:(dc->pipeline == SP_PIPELINE_SHAPE ? r->shape_ib : r->text_ib)
                indexBufferOffset:dc->index_offset * sizeof(uint32_t)];
    }
    [enc endEncoding];

    dispatch_semaphore_t sem = r->in_flight;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> _) {
        dispatch_semaphore_signal(sem);
    }];
    if (drawable) [cb presentDrawable:drawable];
    [cb commit];
    r->submitted = true;
    return true;
}

bool sp_metal_render(SpMetalRenderer *r, const SpFrame *frame) {
    /* The C application loop does not have an AppKit per-frame pool.
     * Drain temporary objects so they cannot retain pooled drawables. */
    @autoreleasepool {
        return render_frame(r, frame);
    }
}

bool sp_metal_readback_pixels(SpMetalRenderer *r, uint8_t *out_bgra, size_t cap) {
    if (!r || r->layer || !r->target) return false; /* offscreen only */
    size_t need = (size_t)r->target_w * r->target_h * 4;
    if (!out_bgra || cap < need) return false;
    if (r->submitted) {
        dispatch_semaphore_wait(r->in_flight, DISPATCH_TIME_FOREVER);
        r->submitted = false;
    }
    if (r->target.storageMode == MTLStorageModeManaged) {
        /* Managed textures need a blit synchronize before CPU getBytes(). */
        id<MTLCommandBuffer> cb = [r->queue commandBuffer];
        if (!cb) return false;
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        if (!blit) return false;
        [blit synchronizeResource:r->target];
        [blit endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
    }
    /* The target texture is BGRA8Unorm and getBytes() synchronizes CPU access
     * to the texture contents; the byte order matches the Vulkan readback. */
    [r->target getBytes:out_bgra
            bytesPerRow:r->target_w * 4
             fromRegion:MTLRegionMake2D(0, 0, r->target_w, r->target_h)
            mipmapLevel:0];
    return true;
}
