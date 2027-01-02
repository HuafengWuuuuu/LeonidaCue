#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace caption::lyrics3d {

struct Point2 {
    float x{}, y{};
};

struct ScreenQuad {
    Point2 tl{}, tr{}, br{}, bl{};
    bool valid{};
};

struct RenderBudget {
    std::size_t maxWarpPixels = 512 * 1024;
    std::size_t maxUploadBytes = 2 * 1024 * 1024;
    std::size_t maxDrawCalls = 32;
    std::size_t warpPixels{}, uploadBytes{}, drawCalls{}, cacheHits{}, degradations{};

    bool canUpload(std::size_t bytes) const { return bytes <= maxUploadBytes - uploadBytes; }
    bool canDraw() const { return drawCalls < maxDrawCalls; }
};

struct WarpOutput {
    float drawX{}, drawY{}, drawW{}, drawH{};
    int texW{}, texH{};
    int canvasW{}, canvasH{};
    bool reused{};
    bool empty = true;
    bool budgetLimited{};
    bool reducedResolution{};
    std::size_t bytes() const { return static_cast<std::size_t>(canvasW) * canvasH * 4; }
};

struct WarpSource {
    // RGB is multiplied by the byte alpha without quantization; the border is transparent.
    using Texel = std::array<std::uint16_t, 4>;
    std::vector<Texel> texels;
    int width{}, height{};

    void prepare(std::span<const std::uint8_t> rgba, int w, int h) {
        if (w <= 0 || h <= 0 || static_cast<std::size_t>(w) > rgba.size() / 4 / h) {
            width = height = 0;
            texels.clear();
            return;
        }
        const auto stride = static_cast<std::size_t>(w) + 2;
        texels.assign(stride * (static_cast<std::size_t>(h) + 2), Texel{});
        width = w;
        height = h;
        for (int row = 0; row < h; ++row) {
            auto* dst = texels.data() + (row + 1) * stride + 1;
            for (int col = 0; col < w; ++col, rgba = rgba.subspan(4)) {
                const auto alpha = rgba[3];
                dst[col] = {static_cast<std::uint16_t>(rgba[0] * alpha),
                            static_cast<std::uint16_t>(rgba[1] * alpha),
                            static_cast<std::uint16_t>(rgba[2] * alpha), alpha};
            }
        }
    }
};

class WarpCache {
public:
    // Keep the straight-alpha RGBA8 output buffer with this cache. Change the
    // source version when re-preparing the source, whose texels are premultiplied.
    WarpOutput warp(const WarpSource& source,
                    std::uint64_t sourceVersion, const ScreenQuad& quad, int vw, int vh,
                    std::vector<std::uint8_t>& pixels, int maxCanvasDim = 1024,
                    int bucketW = 1, int bucketH = 1, RenderBudget* budget = nullptr,
                    bool needsUpload = false, std::size_t sharing = 1) {
        const auto empty = [&] {
            output_ = {};
            pixels.clear();
            return output_;
        };
        const int srcW = source.width, srcH = source.height;
        if (!quad.valid || vw <= 0 || vh <= 0 || srcW <= 0 || srcH <= 0) {
            return empty();
        }
        const std::array<Point2, 4> corners{quad.tl, quad.tr, quad.br, quad.bl};
        double minX = corners[0].x, maxX = minX;
        double minY = corners[0].y, maxY = minY;
        double maxMotionSquared = 0;
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const double x = corners[i].x, y = corners[i].y;
            if (!std::isfinite(x) || !std::isfinite(y)) {
                return empty();
            }
            minX = std::min(minX, x);
            minY = std::min(minY, y);
            maxX = std::max(maxX, x);
            maxY = std::max(maxY, y);
            const double dx = x - corners_[i].x, dy = y - corners_[i].y;
            maxMotionSquared = std::max(maxMotionSquared, dx * dx + dy * dy);
        }

        const double boxW = maxX - minX, boxH = maxY - minY;
        if (!(boxW > 0 && boxH > 0)) {
            return empty();
        }

        const double clipX = std::max(0.0, minX), clipY = std::max(0.0, minY);
        const double clipW = std::min(static_cast<double>(vw), maxX) - clipX;
        const double clipH = std::min(static_cast<double>(vh), maxY) - clipY;
        if (clipW <= 0 || clipH <= 0) {
            return empty();
        }

        std::array<XY, 4> p{};
        for (std::size_t i = 0; i < p.size(); ++i) {
            p[i] = {(corners[i].x - minX) / boxW, (corners[i].y - minY) / boxH};
        }
        const double firstTurn = cross(p[1] - p[0], p[2] - p[1]);
        double area2 = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const XY a = p[i], b = p[(i + 1) % p.size()], c = p[(i + 2) % p.size()];
            if (firstTurn * cross(b - a, c - b) <= 0) {
                return empty();
            }
            area2 += cross(a, b);
        }
        if (std::abs(area2) * boxW * boxH < 8.0) {
            return empty();
        }

        const XY side1 = p[1] - p[2], side2 = p[3] - p[2];
        const XY diagonal = (p[2] - p[1]) - (p[3] - p[0]);
        const double divisor = cross(side1, side2);
        if (!(std::abs(divisor) > 1e-12)) {
            return empty();
        }
        const double g = cross(diagonal, side2) / divisor;
        const double h = cross(side1, diagonal) / divisor;
        if (!std::isfinite(g) || !std::isfinite(h)) {
            return empty();
        }

        maxCanvasDim = std::clamp(maxCanvasDim, 1, 1024);
        const auto slice = budget ? std::min(budget->maxWarpPixels - budget->warpPixels,
                                             (budget->maxUploadBytes - budget->uploadBytes) / 4) /
            std::max<std::size_t>(1, sharing) : std::size_t(1024 * 1024);
        const auto frameCapacity = budget ? std::min(budget->maxWarpPixels,budget->maxUploadBytes/4) :
            std::size_t(1024 * 1024);
        const double preferredScale = std::min(1.0, maxCanvasDim / std::max(clipW, clipH));
        const auto preferredArea = static_cast<std::size_t>(std::ceil(clipW * preferredScale)) *
            static_cast<std::size_t>(std::ceil(clipH * preferredScale));
        const bool inside = minX >= 0 && maxX <= vw && minY >= 0 && maxY <= vh;
        const bool sameBuffer = !output_.empty && buffer_ == &pixels && data_ == pixels.data() &&
            pixels.size() == output_.bytes();
        if (sameBuffer && sourceVersion == version_ && srcW == srcW_ && srcH == srcH_ &&
            vw == viewW_ && vh == viewH_ && maxCanvasDim == limit_ &&
            bucketW == bucketW_ && bucketH == bucketH_) {
            const bool canUpgrade = output_.reducedResolution && frameCapacity > frameCapacity_ && preferredArea <= slice &&
                preferredArea > static_cast<std::size_t>(output_.texW) * output_.texH;
            const bool canReuse = !canUpgrade && (!budget || !needsUpload || budget->canUpload(output_.bytes()));
            if (canReuse && inside && inside_ && sameShape(corners, boxW, boxH)) {
                output_.drawX = static_cast<float>(clipX);
                output_.drawY = static_cast<float>(clipY);
                output_.drawW = static_cast<float>(clipW);
                output_.drawH = static_cast<float>(clipH);
                output_.reused = true;
                if (budget) ++budget->cacheHits;
                return output_;
            }
            if (canReuse && !inside && !inside_ && maxMotionSquared < 0.10 * 0.10) {
                output_.reused = true;
                if (budget) ++budget->cacheHits;
                return output_;
            }
        }

        // Map the unit texture square to the normalized quad, then use its adjugate
        // for the inverse. The homogeneous divide cancels the common determinant.
        const XY a = p[1] * (1 + g) - p[0], b = p[3] * (1 + h) - p[0], c = p[0];
        const std::array<XY, 3> coefficients{{
            {b.y - c.y * h, c.x * h - b.x},
            {c.y * g - a.y, a.x - c.x * g},
            {a.y * h - b.y * g, b.x * g - a.x * h}
        }};
        const std::array<double, 3> constants{cross(b, c), cross(c, a), cross(a, b)};

        const bool sameBuckets = sameBuffer && bucketW == bucketW_ && bucketH == bucketH_;
        const auto bucket = [sameBuckets](int extent, int capacity, int step) {
            step = std::clamp(step, 1, 1024);
            if (step == 1) return extent;
            if (sameBuckets && extent <= capacity && (capacity <= 2 * step || extent > capacity - 2 * step))
                return capacity;
            return std::min(1024, (extent + step - 1) / step * step);
        };
        int texW{}, texH{}, canvasW{}, canvasH{};
        const auto chooseExtent = [&](int dim, bool padded) {
            const double scale = std::min(1.0, dim / std::max(clipW, clipH));
            texW = std::clamp(static_cast<int>(std::ceil(clipW * scale)), 1, dim);
            texH = std::clamp(static_cast<int>(std::ceil(clipH * scale)), 1, dim);
            canvasW = padded ? bucket(texW, output_.canvasW, bucketW) : texW;
            canvasH = padded ? bucket(texH, output_.canvasH, bucketH) : texH;
        };
        chooseExtent(maxCanvasDim, true);
        bool reducedResolution = false;
        if (budget) {
            const auto area = [&] { return static_cast<std::size_t>(canvasW) * canvasH; };
            // Charge the entire surface, including padding initialization. A shared
            // slice prevents the first dirty projection from using the whole frame.
            if (area() > slice) {
                ++budget->degradations;
                chooseExtent(maxCanvasDim, false);
                for (int dim = maxCanvasDim; area() > slice && dim > 64;) {
                    dim = std::max(64, dim / 2);
                    chooseExtent(dim, false);
                    reducedResolution = true;
                }
                if (area() > slice) return {.budgetLimited = true};
            }
            budget->warpPixels += area();
        }
        if (!sameBuffer || canvasW != output_.canvasW || canvasH != output_.canvasH) {
            const bool hasOldPixels = !pixels.empty();
            pixels.resize(static_cast<std::size_t>(canvasW) * canvasH * 4);
            if (hasOldPixels) {
                for (int row = 0; row < texH; ++row)
                    std::fill_n(pixels.data() + (static_cast<std::size_t>(row) * canvasW + texW) * 4,
                                (canvasW - texW) * 4, std::uint8_t{});
                std::fill_n(pixels.data() + static_cast<std::size_t>(texH) * canvasW * 4,
                            static_cast<std::size_t>(canvasH - texH) * canvasW * 4, std::uint8_t{});
            }
        } else if (texW < output_.texW || texH < output_.texH) {
            // The active rectangle is fully overwritten below. Clear only the padding it exposes.
            for (int row = 0; row < output_.texH; ++row) {
                const int left = row < texH ? texW : 0;
                if (left < output_.texW)
                    std::fill_n(pixels.data() + (static_cast<std::size_t>(row) * canvasW + left) * 4,
                                (output_.texW - left) * 4, std::uint8_t{});
            }
        }
        output_ = {static_cast<float>(clipX), static_cast<float>(clipY),
                   static_cast<float>(clipW), static_cast<float>(clipH),
                   texW, texH, canvasW, canvasH, false, false, false, reducedResolution};
        const double dx = (clipW / texW) / boxW;
        const double dy = (clipH / texH) / boxH;
        const double startX = (clipX - minX) / boxW + 0.5 * dx;
        const double startY = (clipY - minY) / boxH + 0.5 * dy;
        const double du = coefficients[0].x * dx;
        const double dv = coefficients[1].x * dx;
        const double dw = coefficients[2].x * dx;
        for (int row = 0; row < texH; ++row) {
            const double y = startY + row * dy;
            auto* pixel = pixels.data() + static_cast<std::size_t>(row) * canvasW * 4;
            const auto [first, last] = scanSpan(p, y, startX, dx, texW);
            std::fill_n(pixel, first * 4, std::uint8_t{});
            std::fill_n(pixel + last * 4, (texW - last) * 4, std::uint8_t{});
            if (first == last) continue;
            const double x = startX + first * dx;
            const auto atStart = [&](int i) {
                return coefficients[i].x * x + coefficients[i].y * y + constants[i];
            };
            const double u0 = atStart(0), v0 = atStart(1), w0 = atStart(2);
            // For a severely foreshortened row, cancellation at the far end
            // can overwhelm float precision. Keep the homogeneous solve in double there.
            const double wEnd = w0 + (last - first - 1) * dw;
            if (std::min(std::abs(w0), std::abs(wEnd)) <
                0.125 * std::max(std::abs(w0), std::abs(wEnd))) {
                sampleSpan(source, pixel + first * 4, last - first, u0, v0, w0, du, dv, dw);
            } else {
                sampleSpan(source, pixel + first * 4, last - first, static_cast<float>(u0),
                           static_cast<float>(v0), static_cast<float>(w0),
                           static_cast<float>(du), static_cast<float>(dv), static_cast<float>(dw));
            }
        }
        corners_ = corners;
        boxW_ = boxW;
        boxH_ = boxH;
        inside_ = inside;
        version_ = sourceVersion;
        srcW_ = srcW;
        srcH_ = srcH;
        viewW_ = vw;
        viewH_ = vh;
        limit_ = maxCanvasDim;
        bucketW_ = bucketW;
        bucketH_ = bucketH;
        frameCapacity_ = frameCapacity;
        buffer_ = &pixels;
        data_ = pixels.data();
        return output_;
    }

private:
    struct XY {
        double x, y;
        XY operator-(XY rhs) const { return {x - rhs.x, y - rhs.y}; }
        XY operator*(double scale) const { return {x * scale, y * scale}; }
    };

    static double cross(XY a, XY b) { return a.x * b.y - a.y * b.x; }

    bool sameShape(const std::array<Point2, 4>& corners, double w, double h) const {
        // Measure residual shape change in screen pixels against the last raster.
        constexpr double tolerance = 0.25;
        constexpr double minScale = 0.875, maxScale = 1.125;
        const double scale = boxW_ >= boxH_ ? w / boxW_ : h / boxH_;
        if (scale < minScale || scale > maxScale ||
            std::abs(w - boxW_ * scale) >= tolerance || std::abs(h - boxH_ * scale) >= tolerance)
            return false;
        for (std::size_t i = 1; i < corners.size(); ++i) {
            const double dx = (double(corners[i].x) - corners[0].x) -
                              (double(corners_[i].x) - corners_[0].x) * scale;
            const double dy = (double(corners[i].y) - corners[0].y) -
                              (double(corners_[i].y) - corners_[0].y) * scale;
            if (dx * dx + dy * dy >= tolerance * tolerance) return false;
        }
        return true;
    }

    // Return a half-open span of destination pixel centers inside the convex quad.
    static std::pair<int, int> scanSpan(const std::array<XY, 4>& p, double y,
                                        double startX, double dx, int width) {
        double left = 1, right = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            // Canonicalize each edge's direction so flipping the quad preserves coverage.
            XY a = p[i], b = p[(i + 1) % p.size()];
            if (a.y > b.y) std::swap(a, b);
            if (y < a.y || y > b.y || a.y == b.y) continue;
            const double x = std::lerp(a.x, b.x, (y - a.y) / (b.y - a.y));
            left = std::min(left, x);
            right = std::max(right, x);
        }
        if (left > right) return {0, 0};
        const auto clampColumn = [width](double col) {
            return static_cast<int>(std::clamp(col, 0.0, double(width)));
        };
        // Include a pixel center on a polygon edge despite roundoff in the intersection.
        constexpr double edgeTolerance = 1e-9;
        const int first = clampColumn(std::ceil((left - startX) / dx - edgeTolerance));
        const int last = clampColumn(std::floor((right - startX) / dx + edgeTolerance) + 1);
        return {first, std::max(first, last)};
    }

    static float inverseAlpha(float alpha) {
        static constexpr auto reciprocal = [] {
            std::array<float, 256> table{};
            for (std::size_t i = 0; i < table.size(); ++i)
                table[i] = 1.f / (1.f + (static_cast<float>(i) + 0.5f) / 256.f);
            return table;
        }();
        // Index the normalized mantissa so sub-byte coverage keeps its precision.
        const auto bits = std::bit_cast<std::uint32_t>(alpha);
        const float power = std::bit_cast<float>(0x7f000000u - (bits & 0x7f800000u));
        const float estimate = reciprocal[(bits >> 15) & 255u] * power;
        return estimate * (2.f - alpha * estimate);
    }

    template<typename Number>
    static void sampleSpan(const WarpSource& source, std::uint8_t* pixel, int length,
                           Number u0, Number v0, Number w0, Number du, Number dv, Number dw) {
        const auto stride = static_cast<std::size_t>(source.width) + 2;
        const Number width = static_cast<Number>(source.width), height = static_cast<Number>(source.height);
        for (int col = 0; col < length; ++col, pixel += 4) {
            const Number t = static_cast<Number>(col);
            const Number inverseW = Number{1} / (w0 + t * dw);
            const Number u = std::clamp((u0 + t * du) * inverseW, Number{0}, Number{1});
            const Number v = std::clamp((v0 + t * dv) * inverseW, Number{0}, Number{1});
            const Number x = u * width + Number{0.5}, y = v * height + Number{0.5};
            const int ix = static_cast<int>(x), iy = static_cast<int>(y);
            const auto* top = source.texels.data() + static_cast<std::size_t>(iy) * stride + ix;
            const auto* bottom = top + stride;
            if (!(top[0][3] | top[1][3] | bottom[0][3] | bottom[1][3])) {
                std::fill_n(pixel, 4, std::uint8_t{});
                continue;
            }
            const float fx = static_cast<float>(x - static_cast<Number>(ix));
            const float fy = static_cast<float>(y - static_cast<Number>(iy));
            const float w00 = (1.f - fx) * (1.f - fy), w10 = fx * (1.f - fy);
            const float w01 = (1.f - fx) * fy, w11 = fx * fy;
            const auto blend = [&](int c) {
                return (w00 * top[0][c] + w10 * top[1][c]) + (w01 * bottom[0][c] + w11 * bottom[1][c]);
            };
            const float alpha = blend(3);
            pixel[3] = static_cast<std::uint8_t>(alpha + 0.50001f);
            if (!pixel[3]) {
                std::fill_n(pixel, 3, std::uint8_t{});
                continue;
            }
            const float scale = inverseAlpha(alpha);
            for (int c = 0; c < 3; ++c)
                pixel[c] = static_cast<std::uint8_t>(blend(c) * scale + 0.50001f);
        }
    }

    WarpOutput output_{};
    std::array<Point2, 4> corners_{};
    double boxW_{}, boxH_{};
    bool inside_{};
    std::uint64_t version_{};
    int srcW_{}, srcH_{}, viewW_{}, viewH_{}, limit_{}, bucketW_{}, bucketH_{};
    std::size_t frameCapacity_{};
    const std::vector<std::uint8_t>* buffer_{};
    const std::uint8_t* data_{};
};

} // namespace caption::lyrics3d
