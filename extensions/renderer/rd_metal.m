/* rd_metal.m - the Metal backend, for macOS.
 *
 * Each window has a color and a depth texture of its own that is drawn in, so a frame can be read
 * back and hidden windows work. Presenting copies the color texture to the window's CAMetalLayer.
 */
#import "rd_cocoa.h"
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <stdlib.h>
#include <string.h>

/* What the shaders get for each draw; laid out as in the source below. */
typedef struct {
	float mvp[16];
	float normal[3][4];
	float tint[4];
	float light_dir[4];
	float light_color[4];
	float ambient[4];
	int lighting, textured, pad[2];
} Uniforms;

static NSString *const shader_source =
	@"#include <metal_stdlib>\n"
	"using namespace metal;\n"
	"struct Vertex { packed_float3 position; packed_float3 normal; uchar4 color; packed_float2 uv; };\n"
	"struct Uniforms { float4x4 mvp; float3x3 normal; float4 tint, light_dir, light_color, ambient; int lighting, textured; };\n"
	"struct Varying { float4 position [[position]]; float4 color; float2 uv; };\n"
	"vertex Varying vertex_main(uint id [[vertex_id]], const device Vertex *vertices [[buffer(0)]],\n"
	"		constant Uniforms &u [[buffer(1)]]) {\n"
	"	Vertex v = vertices[id];\n"
	"	Varying out;\n"
	"	float4 color = float4(v.color.bgra) / 255.0 * u.tint;\n" /* the bytes of 0xAARRGGBB are B, G, R, A */
	"	if (u.lighting) {\n"
	"		float3 n = normalize(u.normal * float3(v.normal));\n"
	"		float d = max(dot(n, -u.light_dir.xyz), 0.0);\n"
	"		color.rgb = min(color.rgb * (u.ambient.rgb + u.light_color.rgb * d), float3(1.0));\n"
	"	}\n"
	"	out.position = u.mvp * float4(float3(v.position), 1.0);\n"
	"	out.position.z = (out.position.z + out.position.w) * 0.5;\n" /* from OpenGL's -w..w to 0..w */
	"	out.color = color;\n"
	"	out.uv = v.uv;\n"
	"	return out;\n"
	"}\n"
	"fragment float4 fragment_main(Varying in [[stage_in]], constant Uniforms &u [[buffer(1)]],\n"
	"		texture2d<float> image [[texture(0)]], sampler s [[sampler(0)]]) {\n"
	"	return u.textured ? in.color * image.sample(s, in.uv) : in.color;\n"
	"}\n";

@interface RdMetalTarget : NSObject {
@public
	RdWindow window;
	CAMetalLayer *layer;
	id<MTLTexture> color, depth;
	int width, height, vsync;
}
@end
@implementation RdMetalTarget
@end

@interface RdMetalTexture : NSObject {
@public
	id<MTLTexture> texture;
	int smooth;
}
@end
@implementation RdMetalTexture
@end

@interface RdMetalMesh : NSObject {
@public
	id<MTLBuffer> vertices, indices;
	int vertex_count, index_count;
}
@end
@implementation RdMetalMesh
@end

#define CHUNK_SIZE (256 * 1024)
#define COLOR_FORMAT MTLPixelFormatBGRA8Unorm
#define DEPTH_FORMAT MTLPixelFormatDepth32Float

static id<MTLDevice> device;
static id<MTLCommandQueue> queue;
static id<MTLRenderPipelineState> pipelines[4]; /* by blend mode */
static id<MTLDepthStencilState> depth_states[2][2]; /* by test, write */
static id<MTLSamplerState> samplers[2]; /* by smooth */
static id<MTLTexture> no_texture; /* bound when there is none */
static RdMetalTarget *main_target, *target;
static id<MTLCommandBuffer> commands; /* the frame so far, or nil */
static id<MTLRenderCommandEncoder> encoder; /* drawing in target, or nil */
static id<MTLBuffer> chunk; /* memory for vertices that are drawn once */
static NSUInteger chunk_used;

static id<MTLCommandBuffer> frame(void) {
	if (!commands) commands = [queue commandBuffer];
	return commands;
}

static void end_encoder(void) {
	[encoder endEncoding];
	encoder = nil;
}

static void submit(int wait) {
	id<MTLCommandBuffer> done = commands;
	end_encoder();
	commands = nil;
	chunk = nil; /* the GPU still reads it */
	[done commit];
	if (wait) [done waitUntilCompleted];
}

/* Starts drawing in the target. Clearing is cheapest at the start of a pass, so it makes a new one. */
static void begin_pass(const float *clear_color, int clear_depth) {
	MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
	end_encoder();
	pass.colorAttachments[0].texture = target->color;
	pass.colorAttachments[0].loadAction = clear_color ? MTLLoadActionClear : MTLLoadActionLoad;
	pass.colorAttachments[0].storeAction = MTLStoreActionStore;
	if (clear_color) {
		pass.colorAttachments[0].clearColor = MTLClearColorMake(clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
	}
	pass.depthAttachment.texture = target->depth;
	pass.depthAttachment.loadAction = clear_depth ? MTLLoadActionClear : MTLLoadActionLoad;
	pass.depthAttachment.storeAction = MTLStoreActionStore;
	pass.depthAttachment.clearDepth = 1;
	encoder = [frame() renderCommandEncoderWithDescriptor:pass];
	[encoder setFrontFacingWinding:MTLWindingCounterClockwise];
}

/* Copies data that is drawn once to where the GPU can read it. */
static id<MTLBuffer> transient(const void *data, size_t size, NSUInteger *offset) {
	if (size > CHUNK_SIZE) {
		*offset = 0;
		return [device newBufferWithBytes:data length:size options:MTLResourceStorageModeShared];
	}
	if (!chunk || chunk_used + size > CHUNK_SIZE) {
		chunk = [device newBufferWithLength:CHUNK_SIZE options:MTLResourceStorageModeShared];
		chunk_used = 0;
	}
	if (!chunk) return nil;
	*offset = chunk_used;
	memcpy((char *)chunk.contents + chunk_used, data, size);
	chunk_used = (chunk_used + size + 255) & ~(NSUInteger)255;
	return chunk;
}

static int make_buffers(RdMetalTarget *t, int width, int height) {
	MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:COLOR_FORMAT
																				 width:(NSUInteger)width
																				height:(NSUInteger)height
																			 mipmapped:NO];
	const float black[4] = {0, 0, 0, 1};
	RdMetalTarget *selected = target;
	d.storageMode = MTLStorageModePrivate;
	d.usage = MTLTextureUsageRenderTarget;
	t->color = [device newTextureWithDescriptor:d];
	d.pixelFormat = DEPTH_FORMAT;
	t->depth = [device newTextureWithDescriptor:d];
	t->width = width;
	t->height = height;
	t->layer.drawableSize = CGSizeMake(width, height);
	t->layer.contentsScale = ((__bridge NSWindow *)t->window).backingScaleFactor;
	if (!t->color || !t->depth) return 0;
	target = t;
	begin_pass(black, 1);
	end_encoder();
	target = selected;
	return 1;
}

static RdMetalTarget *make_target(RdWindow window, int width, int height, int vsync, char *error) {
	RdMetalTarget *t = [[RdMetalTarget alloc] init];
	RdView *view = rd_view(window);
	CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	t->window = window;
	t->vsync = vsync;
	t->layer = [CAMetalLayer layer];
	t->layer.device = device;
	t->layer.pixelFormat = COLOR_FORMAT;
	t->layer.framebufferOnly = NO; /* it is copied to */
	t->layer.opaque = YES;
	t->layer.displaySyncEnabled = vsync != 0;
	t->layer.colorspace = srgb;
	/* While the window is resized, the last frame stays as it was at the top left. */
	t->layer.contentsGravity = kCAGravityTopLeft;
	CGColorSpaceRelease(srgb);
	view.layer = t->layer;
	view.wantsLayer = YES;
	if (!make_buffers(t, width, height)) {
		rd_set_error(error, "Metal cannot make a %dx%d frame", width, height);
		return nil;
	}
	return t;
}

static void metal_close(void) {
	int i;
	@autoreleasepool {
		if (commands) submit(1);
		for (i = 0; i < 4; ++i) pipelines[i] = nil;
		for (i = 0; i < 4; ++i) depth_states[i / 2][i % 2] = nil;
		samplers[0] = samplers[1] = nil;
		no_texture = nil;
		target = main_target = nil;
		chunk = nil;
		queue = nil;
		device = nil;
	}
}

static int make_states(char *error) {
	static const struct { MTLBlendFactor src, dst; } blends[4] = {
		{MTLBlendFactorOne, MTLBlendFactorZero},
		{MTLBlendFactorSourceAlpha, MTLBlendFactorOneMinusSourceAlpha},
		{MTLBlendFactorSourceAlpha, MTLBlendFactorOne},
		{MTLBlendFactorDestinationColor, MTLBlendFactorZero}
	};
	NSError *reason = nil;
	id<MTLLibrary> library = [device newLibraryWithSource:shader_source options:nil error:&reason];
	MTLRenderPipelineDescriptor *p = [[MTLRenderPipelineDescriptor alloc] init];
	MTLSamplerDescriptor *s = [[MTLSamplerDescriptor alloc] init];
	MTLTextureDescriptor *t;
	const unsigned white = 0xffffffffu;
	int i;
	if (!library) {
		rd_set_error(error, "The Metal shaders did not compile: %s", reason.localizedDescription.UTF8String);
		return 0;
	}
	p.vertexFunction = [library newFunctionWithName:@"vertex_main"];
	p.fragmentFunction = [library newFunctionWithName:@"fragment_main"];
	p.colorAttachments[0].pixelFormat = COLOR_FORMAT;
	p.depthAttachmentPixelFormat = DEPTH_FORMAT;
	for (i = 0; i < 4; ++i) {
		p.colorAttachments[0].blendingEnabled = i != RD_BLEND_NONE;
		p.colorAttachments[0].sourceRGBBlendFactor = p.colorAttachments[0].sourceAlphaBlendFactor = blends[i].src;
		p.colorAttachments[0].destinationRGBBlendFactor = p.colorAttachments[0].destinationAlphaBlendFactor = blends[i].dst;
		pipelines[i] = [device newRenderPipelineStateWithDescriptor:p error:&reason];
		if (!pipelines[i]) {
			rd_set_error(error, "Metal refused the pipeline: %s", reason.localizedDescription.UTF8String);
			return 0;
		}
	}
	for (i = 0; i < 4; ++i) {
		MTLDepthStencilDescriptor *d = [[MTLDepthStencilDescriptor alloc] init];
		/* As in OpenGL, nothing is written without the test. */
		d.depthCompareFunction = i / 2 ? MTLCompareFunctionLessEqual : MTLCompareFunctionAlways;
		d.depthWriteEnabled = i / 2 && i % 2;
		depth_states[i / 2][i % 2] = [device newDepthStencilStateWithDescriptor:d];
	}
	s.sAddressMode = s.tAddressMode = MTLSamplerAddressModeRepeat;
	samplers[0] = [device newSamplerStateWithDescriptor:s];
	s.minFilter = s.magFilter = MTLSamplerMinMagFilterLinear;
	samplers[1] = [device newSamplerStateWithDescriptor:s];
	t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:1 height:1 mipmapped:NO];
	no_texture = [device newTextureWithDescriptor:t];
	[no_texture replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&white bytesPerRow:4];
	return 1;
}

static int metal_open(RdWindow window, int width, int height, int vsync, RdInfo *info, char *error) {
	@autoreleasepool {
		device = MTLCreateSystemDefaultDevice();
		queue = [device newCommandQueue];
		if (!queue) {
			rd_set_error(error, "This Mac has no Metal device");
			metal_close();
			return 0;
		}
		if (!make_states(error)) {
			metal_close();
			return 0;
		}
		main_target = target = make_target(window, width, height, vsync, error);
		if (!main_target) {
			metal_close();
			return 0;
		}
		strlcpy(info->vendor, "Apple", sizeof(info->vendor));
		strlcpy(info->renderer, device.name.UTF8String, sizeof(info->renderer));
		strlcpy(info->version, "Metal", sizeof(info->version));
		if (@available(macOS 13.0, *)) {
			if ([device supportsFamily:MTLGPUFamilyMetal3]) strlcpy(info->version, "Metal 3", sizeof(info->version));
		}
		info->max_texture_size = 16384;
		info->npot = 1;
		return 1;
	}
}

static int metal_resize(int width, int height) {
	@autoreleasepool {
		end_encoder();
		return make_buffers(target, width, height);
	}
}

static void metal_clear(const float rgba[4], int color, int depth) {
	@autoreleasepool {
		begin_pass(color ? rgba : NULL, depth);
	}
}

static RdHandle metal_texture_create(int width, int height, const unsigned char *rgba, int smooth) {
	@autoreleasepool {
		RdMetalTexture *t = [[RdMetalTexture alloc] init];
		MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
																					 width:(NSUInteger)width
																					height:(NSUInteger)height
																				 mipmapped:NO];
		t->texture = [device newTextureWithDescriptor:d];
		t->smooth = smooth ? 1 : 0;
		if (!t->texture) return NULL;
		[t->texture replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)width, (NSUInteger)height)
					  mipmapLevel:0
						withBytes:rgba
					  bytesPerRow:(NSUInteger)width * 4];
		return (void *)CFBridgingRetain(t);
	}
}

/* Textures, meshes and windows: a frame that uses one keeps what it needs of it. */
static void metal_release(RdHandle handle) {
	if (handle) CFRelease(handle);
}

static RdHandle metal_mesh_create(const RdVertex *vertices, int vertex_count, const unsigned short *indices,
		int index_count) {
	@autoreleasepool {
		RdMetalMesh *m = [[RdMetalMesh alloc] init];
		m->vertices = [device newBufferWithBytes:vertices
										  length:sizeof(RdVertex) * (size_t)vertex_count
										 options:MTLResourceStorageModeShared];
		if (index_count) {
			m->indices = [device newBufferWithBytes:indices
											 length:sizeof(unsigned short) * (size_t)index_count
											options:MTLResourceStorageModeShared];
		}
		m->vertex_count = vertex_count;
		m->index_count = index_count;
		if (!m->vertices || (index_count && !m->indices)) return NULL;
		return (void *)CFBridgingRetain(m);
	}
}

static void multiply4(float *out, const float *a, const float *b) {
	int r, c, k;
	for (c = 0; c < 4; ++c) {
		for (r = 0; r < 4; ++r) {
			float sum = 0;
			for (k = 0; k < 4; ++k) sum += a[k * 4 + r] * b[c * 4 + k];
			out[c * 4 + r] = sum;
		}
	}
}

static void metal_draw(const RdState *s, int primitive, RdHandle mesh, const RdVertex *vertices, int vertex_count,
		const unsigned short *indices, int index_count) {
	@autoreleasepool {
		MTLPrimitiveType type = primitive == RD_LINES ? MTLPrimitiveTypeLine : MTLPrimitiveTypeTriangle;
		id<MTLBuffer> vertex_buffer, index_buffer = nil;
		NSUInteger vertex_offset = 0, index_offset = 0;
		RdMetalTexture *texture = (__bridge RdMetalTexture *)s->texture;
		Uniforms u;
		float pv[16];
		int i;
		if (mesh) {
			RdMetalMesh *m = (__bridge RdMetalMesh *)mesh;
			vertex_buffer = m->vertices;
			index_buffer = m->indices;
			vertex_count = m->vertex_count;
			index_count = m->index_count;
		} else {
			if (vertex_count <= 0) return;
			vertex_buffer = transient(vertices, sizeof(RdVertex) * (size_t)vertex_count, &vertex_offset);
			if (indices && index_count) {
				index_buffer = transient(indices, sizeof(unsigned short) * (size_t)index_count, &index_offset);
				if (!index_buffer) return;
			}
			if (!vertex_buffer) return;
		}
		memset(&u, 0, sizeof(u));
		multiply4(pv, s->projection, s->view);
		multiply4(u.mvp, pv, s->model);
		for (i = 0; i < 9; ++i) u.normal[i / 3][i % 3] = s->normal[i];
		memcpy(u.tint, s->tint, sizeof(s->tint));
		memcpy(u.light_dir, s->light_dir, sizeof(s->light_dir));
		memcpy(u.light_color, s->light_color, sizeof(s->light_color));
		memcpy(u.ambient, s->ambient, sizeof(s->ambient));
		u.lighting = s->lighting;
		u.textured = texture != nil;
		if (!encoder) begin_pass(NULL, 0);
		[encoder setRenderPipelineState:pipelines[s->blend]];
		[encoder setDepthStencilState:depth_states[s->depth_test ? 1 : 0][s->depth_write ? 1 : 0]];
		[encoder setCullMode:s->cull == RD_CULL_NONE ? MTLCullModeNone
						: s->cull == RD_CULL_BACK ? MTLCullModeBack : MTLCullModeFront];
		[encoder setVertexBuffer:vertex_buffer offset:vertex_offset atIndex:0];
		[encoder setVertexBytes:&u length:sizeof(u) atIndex:1];
		[encoder setFragmentBytes:&u length:sizeof(u) atIndex:1];
		[encoder setFragmentTexture:texture ? texture->texture : no_texture atIndex:0];
		[encoder setFragmentSamplerState:samplers[texture ? texture->smooth : 0] atIndex:0];
		if (index_buffer) {
			[encoder drawIndexedPrimitives:type
								indexCount:(NSUInteger)index_count
								 indexType:MTLIndexTypeUInt16
							   indexBuffer:index_buffer
						 indexBufferOffset:index_offset];
		} else {
			[encoder drawPrimitives:type vertexStart:0 vertexCount:(NSUInteger)vertex_count];
		}
	}
}

static int metal_read_pixels(int x, int y, int w, int h, unsigned char *rgb) {
	@autoreleasepool {
		NSUInteger pitch = ((NSUInteger)w * 4 + 255) & ~(NSUInteger)255;
		id<MTLBuffer> buffer = [device newBufferWithLength:pitch * (NSUInteger)h options:MTLResourceStorageModeShared];
		id<MTLBlitCommandEncoder> blit;
		id<MTLCommandBuffer> reading;
		int i, j;
		if (!buffer) return 0;
		end_encoder();
		blit = [frame() blitCommandEncoder];
		[blit copyFromTexture:target->color
							 sourceSlice:0
							 sourceLevel:0
							sourceOrigin:MTLOriginMake((NSUInteger)x, (NSUInteger)y, 0)
							  sourceSize:MTLSizeMake((NSUInteger)w, (NSUInteger)h, 1)
								toBuffer:buffer
					   destinationOffset:0
				  destinationBytesPerRow:pitch
				destinationBytesPerImage:pitch * (NSUInteger)h];
		[blit endEncoding];
		reading = commands;
		submit(1);
		if (reading.status != MTLCommandBufferStatusCompleted) return 0;
		for (j = 0; j < h; ++j) {
			const unsigned char *p = (const unsigned char *)buffer.contents + pitch * (NSUInteger)j;
			for (i = 0; i < w; ++i, p += 4) {
				*rgb++ = p[2];
				*rgb++ = p[1];
				*rgb++ = p[0];
			}
		}
		return 1;
	}
}

static int metal_present(void) {
	@autoreleasepool {
		id<CAMetalDrawable> drawable;
		end_encoder();
		if (rd_can_present(target->window, target->vsync)) {
			drawable = [target->layer nextDrawable];
			/* None comes while the system has no use for one, as behind the lock screen. */
			if (drawable && drawable.texture.width == (NSUInteger)target->width &&
					drawable.texture.height == (NSUInteger)target->height) {
				id<MTLBlitCommandEncoder> blit = [frame() blitCommandEncoder];
				[blit copyFromTexture:target->color
							 sourceSlice:0
							 sourceLevel:0
							sourceOrigin:MTLOriginMake(0, 0, 0)
							  sourceSize:MTLSizeMake((NSUInteger)target->width, (NSUInteger)target->height, 1)
							   toTexture:drawable.texture
						destinationSlice:0
						destinationLevel:0
					   destinationOrigin:MTLOriginMake(0, 0, 0)];
				[blit endEncoding];
				[commands presentDrawable:drawable];
			}
		}
		if (commands) submit(0);
		return 1;
	}
}

static RdHandle metal_window_create(RdWindow window, int width, int height, char *error) {
	@autoreleasepool {
		RdMetalTarget *t;
		end_encoder();
		t = make_target(window, width, height, 0, error);
		return t ? (void *)CFBridgingRetain(t) : NULL;
	}
}

static int metal_window_select(RdHandle handle) {
	RdMetalTarget *t = handle ? (__bridge RdMetalTarget *)handle : main_target;
	if (t != target) end_encoder();
	target = t;
	return 1;
}

const RdBackend rd_metal_backend = {
	"metal", metal_open, metal_close, metal_resize, metal_clear, metal_texture_create, metal_release,
	metal_mesh_create, metal_release, metal_draw, metal_read_pixels, metal_present,
	metal_window_create, metal_release, metal_window_select
};
