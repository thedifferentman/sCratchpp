#include <nuklear/nuklear.hpp>
#include "panel.hpp"

namespace {
nk_context ctx;
alignas(16) unsigned char arena[16384];
} // namespace

int main() {
    scratch::shapes::init();
    nk_user_font font = {};
    font.height = 16;
    font.width = nk_shapes::measure;
    if (!nk_init_fixed(&ctx, arena, sizeof arena, &font))
        return 1;
    theme(ctx.style);
    nk_shapes::Pointer previous{0, 0, -1};
    for (;;) {
        const auto p = nk_shapes::pointer();
        // This panel has no animation, key input or repeating buttons.
        if (!(p == previous)) {
            previous = p;
            nk_shapes::input(ctx, p);
            panel(ctx);
            if (!nk_shapes::render(ctx))
                return 2;
            nk_clear(&ctx);
        }
        asm volatile("looks_thinkforsecs MESSAGE=\"\" SECS=0" : : : "memory");
    }
}
