#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace caption::lyrics3d {

struct Point2 {
    float x{}, y{};
};

struct ScreenQuad {
    Point2 tl{}, tr{}, br{}, bl{};
    bool valid{};
};

struct WarpOutput {
    float drawX{}, drawY{}, drawW{}, drawH{};
    int texW{}, texH{};
    bool reused{};
    bool empty = true;
};

class WarpCache {
public:
    // Source and output are separate straight-alpha RGBA8 buffers.
    // Keep the output buffer with this cache and change sourceVersion when source pixels change.
    WarpOutput warp(std::span<const std::uint8_t> source, int srcW, int srcH,
                    std::uint64_t sourceVersion, const ScreenQuad& quad, int vw, int vh,
                    std::vector<std::uint8_t>& pixels, int maxCanvasDim = 1024) {
        const auto empty = [&] {
            output_ = {};
            pixels.clear();
            return output_;
        };
        if (!quad.valid || vw <= 0 || vh <= 0 || srcW <= 0 || srcH <= 0) {
            return empty();
        }
        const auto width = static_cast<std::size_t>(srcW);
        const auto height = static_cast<std::size_t>(srcH);
        if (width > source.size() / 4 / height) {
            return empty();
        }
        const std::array<Point2, 4> corners{quad.tl, quad.tr, quad.br, quad.bl};
        double minX = corners[0].x, maxX = minX;
        double minY = corners[0].y, maxY = minY;
        double maxMotionSquared = 0, maxShapeMotionSquared = 0;
        const double shiftX = minX - corners_[0].x, shiftY = minY - corners_[0].y;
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
            const double sx = dx - shiftX, sy = dy - shiftY;
            maxShapeMotionSquared = std::max(maxShapeMotionSquared, sx * sx + sy * sy);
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
        const bool inside = minX >= 0 && maxX <= vw && minY >= 0 && maxY <= vh;
        if (!output_.empty && sourceVersion == version_ && srcW == srcW_ && srcH == srcH_ &&
            vw == viewW_ && vh == viewH_ && maxCanvasDim == limit_ &&
            buffer_ == &pixels && data_ == pixels.data() && pixels.size() == outputBytes(output_)) {
            if (inside && inside_ && maxShapeMotionSquared < 0.25 * 0.25) {
                // Keep the rasterized corners as the shape reference across translations.
                output_.drawX = static_cast<float>(clipX);
                output_.drawY = static_cast<float>(clipY);
                output_.reused = true;
                return output_;
            }
            if (!inside && !inside_ && maxMotionSquared < 0.10 * 0.10) {
                output_.reused = true;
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

        const double scale = std::min(1.0, maxCanvasDim / std::max(clipW, clipH));
        const int texW = std::clamp(static_cast<int>(std::ceil(clipW * scale)), 1, maxCanvasDim);
        const int texH = std::clamp(static_cast<int>(std::ceil(clipH * scale)), 1, maxCanvasDim);
        output_ = {static_cast<float>(clipX), static_cast<float>(clipY),
                   static_cast<float>(clipW), static_cast<float>(clipH), texW, texH, false, false};
        pixels.resize(outputBytes(output_));
        const double dx = (clipW / texW) / boxW;
        const double dy = (clipH / texH) / boxH;
        const double startX = (clipX - minX) / boxW + 0.5 * dx;
        const double startY = (clipY - minY) / boxH + 0.5 * dy;
        const double du = coefficients[0].x * dx;
        const double dv = coefficients[1].x * dx;
        const double dw = coefficients[2].x * dx;
        auto* pixel = pixels.data();
        for (int row = 0; row < texH; ++row) {
            const double y = startY + row * dy;
            const double u0 = coefficients[0].x * startX + coefficients[0].y * y + constants[0];
            const double v0 = coefficients[1].x * startX + coefficients[1].y * y + constants[1];
            const double w0 = coefficients[2].x * startX + coefficients[2].y * y + constants[2];
            for (int col = 0; col < texW; ++col, pixel += 4) {
                const double w = w0 + col * dw;
                const double u = (u0 + col * du) / w, v = (v0 + col * dv) / w;
                if (u >= 0 && u <= 1 && v >= 0 && v <= 1) {
                    sample(source.data(), srcW, srcH, u * srcW - 0.5, v * srcH - 0.5, pixel);
                } else {
                    std::fill_n(pixel, 4, std::uint8_t{0});
                }
            }
        }
        corners_ = corners;
        inside_ = inside;
        version_ = sourceVersion;
        srcW_ = srcW;
        srcH_ = srcH;
        viewW_ = vw;
        viewH_ = vh;
        limit_ = maxCanvasDim;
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

    static std::size_t outputBytes(const WarpOutput& output) {
        return static_cast<std::size_t>(output.texW) * output.texH * 4;
    }

    static std::uint8_t roundChannel(double value) {
        // Treat roundoff around half-integers identically in both windings.
        return static_cast<std::uint8_t>(value + 0.5000000001);
    }

    static void sample(const std::uint8_t* source, int width, int height, double x, double y,
                       std::uint8_t* pixel) {
        const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
        const double fx = x - x0, fy = y - y0;
        const std::array<double, 2> weightsX{1 - fx, fx}, weightsY{1 - fy, fy};
        double alpha = 0;
        std::array<double, 3> rgb{};
        for (int row = 0; row < 2; ++row) {
            for (int col = 0; col < 2; ++col) {
                const int sx = x0 + col, sy = y0 + row;
                if (sx >= 0 && sx < width && sy >= 0 && sy < height) {
                    const auto* texel = source + (static_cast<std::size_t>(sy) * width + sx) * 4;
                    const double contribution = weightsX[col] * weightsY[row] * texel[3];
                    alpha += contribution;
                    for (std::size_t channel = 0; channel < rgb.size(); ++channel) {
                        rgb[channel] += texel[channel] * contribution;
                    }
                }
            }
        }
        pixel[3] = roundChannel(alpha);
        for (std::size_t channel = 0; channel < rgb.size(); ++channel) {
            pixel[channel] = pixel[3] == 0 ? std::uint8_t{0}
                : roundChannel(rgb[channel] / alpha);
        }
    }

    WarpOutput output_{};
    std::array<Point2, 4> corners_{};
    bool inside_{};
    std::uint64_t version_{};
    int srcW_{}, srcH_{}, viewW_{}, viewH_{}, limit_{};
    const std::vector<std::uint8_t>* buffer_{};
    const std::uint8_t* data_{};
};

} // namespace caption::lyrics3d
