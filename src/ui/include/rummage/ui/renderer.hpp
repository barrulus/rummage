#pragma once
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "rummage/ui/accessibility.hpp"
#include "rummage/ui/color.hpp"
#include "rummage/ui/geometry.hpp"
#include "rummage/ui/motion.hpp"
#include "rummage/ui/text.hpp"
#include "rummage/ui/texture.hpp"

namespace rummage::ui {

// A colour for the bytes [start, end) of a line of text (syntax colours).
struct ColorRun {
    std::uint32_t start{0};
    std::uint32_t end{0};
    Color color{};
};

struct BoxStyle {
    Color fill{};
    Corners radius{};
    float border_width{0.0F};  // drawn inside the box
    Color border{};
    std::optional<Color> fill_bottom{};  // vertical gradient; absent means a solid fill
};

// Batched 2D renderer for one GL context. Coordinates are logical pixels; the renderer maps
// them to physical pixels with the frame's scale and snaps box edges to the pixel grid so
// they stay sharp at fractional scales.
//
// Usage per frame: begin_frame, any number of draw/clip calls, end_frame. Draw order is
// paint order, also between boxes and text. Glyphs are rasterized on first use into two
// lazily allocated atlases and reused across frames. Coverage starts at 1024x1024 and grows
// once to 2048x2048; color uses 2048x2048 only when a color glyph is first drawn. Requires the GL
// context to be current for every call, including construction and destruction. Throws
// std::runtime_error if the shaders fail to build.
class Renderer {
public:
    explicit Renderer(FontSystem& fonts);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&) = delete;
    Renderer& operator=(Renderer&&) = delete;

    void begin_frame(std::int32_t buffer_width, std::int32_t buffer_height, float scale,
                     Color clear, float background_opacity = 1.0F);
    void end_frame();

    // One non-nested pane/overlay pass. Capture the backdrop, draw normal content, then
    // composite it. False means draw normally. Resources are lazy, reused and capped.
    // Isolated sprites capture transparent foreground, so warps never move the backdrop.
    bool begin_motion(const Rect& bounds, core::MotionConfig::Quality quality,
                      bool isolated = false);
    void end_motion(const Motion::Frame& frame, float origin_x, float origin_y, Color accent);
    // Release idle capture storage, keeping the compiled shader for the next effect.
    void release_motion_textures();
    void release_motion();  // call while the context is current, e.g. after disabling effects

    // Procedural effects draw directly, without capture textures. Custom background bodies
    // implement vec4 effect(vec2 uv); the wrapper owns alpha, intensity and colour conversion.
    bool draw_ambient(const Rect& bounds, const core::MotionConfig::Ambient& config,
                      float time_seconds, Color accent, bool selection = false,
                      bool preview = false);
    void release_ambient(bool preview = false);
    [[nodiscard]] std::string_view ambient_error(bool preview = false) const noexcept;

    struct MotionStats {
        std::size_t texture_bytes{0};
        std::size_t allocations{0};
        std::size_t passes{0};
        std::size_t fallbacks{0};
        std::size_t frames{0};
        double last_frame_ms{0};  // CPU submission, not GPU completion or presentation latency
        double max_frame_ms{0};
    };

    [[nodiscard]] const MotionStats& motion_stats() const noexcept { return motion_stats_; }

    void set_zoom(float zoom) noexcept { scale_ = frame_scale_ * zoom; }

    [[nodiscard]] float scale() const noexcept { return scale_; }

    [[nodiscard]] FontSystem& fonts() noexcept { return fonts_; }

    // Allocated glyph texture bytes across all live renderers (the process memory report).
    [[nodiscard]] static std::size_t atlas_bytes() noexcept;

    void draw_box(const Rect& rect, const BoxStyle& style);

    // Antialiased annular sector, batched with boxes; sweep is clamped to one turn.
    void draw_sector(const AnnularSector& sector, Color color);

    void fill_rect(const Rect& rect, Color color) { draw_box(rect, {.fill = color}); }

    // Replaces the base background inside rect, respecting clips and background opacity.
    // Draw before foreground content: overlapping panels must not accumulate alpha.
    void fill_background(const Rect& rect, Color color);

    // Soft shadow of a rounded box; blur is the Gaussian sigma in logical pixels. Offset the
    // rect to move the shadow.
    void draw_shadow(const Rect& rect, const Corners& radius, float blur, Color color);

    // texture stretched over rect, cut to its rounded corners, at opacity (0-1).
    void draw_image(const Texture& texture, const Rect& rect, const Corners& radius = {},
                    float opacity = 1.0F);

    // One line of text; (x, y) is the top-left of the line box, size the font size, both in
    // logical pixels. With max_width > 0 the text is truncated with an ellipsis. Returns the
    // drawn width in logical pixels.
    float draw_text(std::string_view utf8, float x, float y, float size, Color color,
                    float max_width = 0.0F, Ellipsis ellipsis = Ellipsis::end,
                    Typeface typeface = Typeface::proportional);

    // Like draw_text, one shaping for the whole line, each glyph in the colour of the run holding
    // the byte it comes from (runs in order, apart), the others in color.
    float draw_text_runs(std::string_view utf8, float x, float y, float size, Color color,
                         std::span<const ColorRun> runs, float max_width = 0.0F,
                         Ellipsis ellipsis = Ellipsis::end,
                         Typeface typeface = Typeface::proportional);

    // Draws text shaped by FontSystem::layout at the current scale; (x, y) as in draw_text; with
    // runs, coloured as in draw_text_runs.
    void draw_layout(const TextLayout& layout, float x, float y, Color color,
                     std::span<const ColorRun> runs = {});

    // Restricts drawing to rect, intersected with the current clip, until pop_clip.
    void push_clip(const Rect& rect);
    void pop_clip();
    void accessible(core::AccessibleNode node, const Rect& bounds);

private:
    struct Gl;
    struct MotionGl;
    struct AmbientGl;
    struct BoxInstance;
    struct GlyphInstance;
    struct GlyphEntry;

    GlyphEntry rasterize(const ShapedGlyph& glyph, float pixel_size, float x_offset);
    void push_box(const BoxInstance& instance);
    void push_glyph(const GlyphInstance& instance);
    void flush();
    void apply_clip();

    std::unique_ptr<Gl> gl_;
    std::unique_ptr<MotionGl> motion_gl_;
    std::unique_ptr<AmbientGl> ambient_gl_;
    std::unique_ptr<AmbientGl> preview_ambient_gl_;
    MotionStats motion_stats_;
    bool motion_failed_{false};
    bool ambient_failed_{false};
    std::chrono::steady_clock::time_point frame_started_;
    FontSystem& fonts_;
    std::vector<BoxInstance> boxes_;  // pending, at most one of the two lists is non-empty
    std::vector<GlyphInstance> glyphs_;
    std::vector<Rect> clips_;  // logical; empty = whole buffer
    std::int32_t buffer_width_{0};
    std::int32_t buffer_height_{0};
    float scale_{1.0F};
    float frame_scale_{1.0F};
    float background_opacity_{1.0F};
};

}  // namespace rummage::ui
