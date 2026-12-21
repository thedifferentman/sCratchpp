// The upstream D3D11 backend uses the C COM interfaces.
#define NK_IMPLEMENTATION
#include "config.h"

// Keep the vendor file unchanged. Only override the circle setting when requested.
unsigned circleSegments = 22;
static nk_flags convertPanel(struct nk_context *ctx, struct nk_buffer *cmds, struct nk_buffer *vertices,
                             struct nk_buffer *elements, const struct nk_convert_config *defaults) {
    struct nk_convert_config config = *defaults;
    config.circle_segment_count = circleSegments;
    nk_flags result = nk_convert(ctx, cmds, vertices, elements, &config);
    NK_ASSERT(result == NK_CONVERT_SUCCESS);
    return result;
}

#define nk_convert convertPanel
#define NK_D3D11_IMPLEMENTATION
#include "nuklear_d3d11.h"
