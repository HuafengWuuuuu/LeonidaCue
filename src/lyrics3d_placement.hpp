#pragma once

#include "lyrics3d_state.hpp"
#include "lyrics3d_warp.hpp"

namespace caption::lyrics3d {

struct PlacementRect {
    float left, top, right, bottom;

    float area() const { return std::max(0.0f, right-left) * std::max(0.0f, bottom-top); }
    PlacementRect intersect(PlacementRect other) const {
        return {std::max(left,other.left),std::max(top,other.top),
                std::min(right,other.right),std::min(bottom,other.bottom)};
    }
};

struct PlacementProjection {
    const CameraBasis& cam;
    float width, height;

    PlacementRect viewport() const { return {0,0,width,height}; }

    float focalLength() const {
        if (!(width>0 && height>0 && cam.fovDeg>0 && cam.fovDeg<180) ||
            !std::isfinite(width) || !std::isfinite(height)) return 0;
        return 0.5f*height/std::tan(cam.fovDeg*std::numbers::pi_v<float>/360.0f);
    }

    std::optional<Point2> project(Vec3 point, float focal) const {
        const auto rel = point-cam.pos;
        const float depth = rel.dot(cam.forward);
        if (!(focal>0 && depth>0.35f) || !std::isfinite(depth)) return std::nullopt;
        const Point2 screen{0.5f*width+focal*rel.dot(cam.right)/depth,
                            0.5f*height-focal*rel.dot(cam.up)/depth};
        if (!std::isfinite(screen.x) || !std::isfinite(screen.y)) return std::nullopt;
        return screen;
    }

    ScreenQuad quad(const std::array<Vec3,4>& world, bool stayOnScreen = false) const {
        const float focal = focalLength();
        std::array<Point2,4> points;
        PlacementRect bounds{};
        for (std::size_t i=0; i<points.size(); ++i) {
            const auto point = project(world[i],focal);
            if (!point) return {};
            points[i] = *point;
            if (i==0) bounds = {point->x,point->y,point->x,point->y};
            bounds.left = std::min(bounds.left,point->x);
            bounds.top = std::min(bounds.top,point->y);
            bounds.right = std::max(bounds.right,point->x);
            bounds.bottom = std::max(bounds.bottom,point->y);
        }
        if (stayOnScreen) {
            const auto fit = [](float lo,float hi,float extent) {
                const float margin = extent*0.025f;
                if (hi-lo>extent-2*margin) return extent*0.5f-(lo+hi)*0.5f;
                return std::clamp(0.0f,margin-lo,extent-margin-hi);
            };
            const float dx = fit(bounds.left,bounds.right,width);
            const float dy = fit(bounds.top,bounds.bottom,height);
            for (auto& point : points) {
                point.x += dx;
                point.y += dy;
            }
        } else if (bounds.right<0 || bounds.left>width || bounds.bottom<0 || bounds.top>height) {
            return {};
        }
        return {points[0],points[1],points[2],points[3],true};
    }

    std::optional<PlacementRect> protection(std::optional<Vec3> center, bool inVehicle,
                                            bool ordinaryThirdPerson) const {
        const float focal = focalLength();
        if (!(focal>0)) return std::nullopt;
        if (!center) {
            if (!ordinaryThirdPerson) return std::nullopt;
            const float halfWidth = (inVehicle?0.20f:0.11f)*height;
            return viewport().intersect({0.5f*width-halfWidth,0.58f*height,
                                         0.5f*width+halfWidth,0.94f*height});
        }
        const auto point = project(*center,focal);
        if (!point) return std::nullopt;
        const float pixelsPerMeter = focal/(*center-cam.pos).dot(cam.forward);
        const float halfWidth = std::clamp(pixelsPerMeter*(inVehicle?1.45f:0.52f),
                                           height*0.035f,height*(inVehicle?0.35f:0.20f));
        const float halfHeight = std::clamp(pixelsPerMeter*(inVehicle?1.05f:1.0f),
                                            height*0.045f,height*0.30f);
        const auto region = viewport().intersect({point->x-halfWidth,point->y-halfHeight,
                                                    point->x+halfWidth,point->y+halfHeight});
        return region.area()>0 ? std::optional{region} : std::nullopt;
    }
};

// A convex quad clipped to a rectangle has at most eight vertices.
inline float clippedQuadArea(const ScreenQuad& quad, std::optional<PlacementRect> clip = std::nullopt) {
    if (!quad.valid) return 0;
    std::array<Point2,8> points{quad.tl,quad.tr,quad.br,quad.bl};
    std::size_t count = 4;
    if (clip) {
        const auto trim = [&](float Point2::*axis,float bound,bool minimum) {
            if (count==0) return;
            std::array<Point2,8> output{};
            std::size_t used = 0;
            auto prior = points[count-1];
            const auto inside = [&](Point2 p) { return minimum ? p.*axis>=bound : p.*axis<=bound; };
            for (std::size_t i=0; i<count; ++i) {
                const auto point = points[i];
                const bool nowInside = inside(point);
                if (nowInside != inside(prior)) {
                    const float t = (bound-prior.*axis)/(point.*axis-prior.*axis);
                    auto crossing = Point2{std::lerp(prior.x,point.x,t),std::lerp(prior.y,point.y,t)};
                    crossing.*axis = bound;
                    output[used++] = crossing;
                }
                if (nowInside) output[used++] = point;
                prior = point;
            }
            points = output;
            count = used;
        };
        if (!(clip->area()>0)) return 0;
        trim(&Point2::x,clip->left,true);
        trim(&Point2::x,clip->right,false);
        trim(&Point2::y,clip->top,true);
        trim(&Point2::y,clip->bottom,false);
    }
    float twiceArea = 0;
    for (std::size_t i=1; i+1<count; ++i) {
        const Point2 a{points[i].x-points[0].x,points[i].y-points[0].y};
        const Point2 b{points[i+1].x-points[0].x,points[i+1].y-points[0].y};
        twiceArea += a.x*b.y-a.y*b.x;
    }
    return std::abs(twiceArea)*0.5f;
}

inline void placeFirstLyrics3D(State& state, std::size_t index, const PlacementProjection& projection,
                               const Config& cfg, std::optional<Vec3> center, bool inVehicle,
                               bool ordinaryThirdPerson, float textureWidth, float textureHeight,
                               float scale, bool alreadyDrawn, std::optional<float> groundZ = std::nullopt) {
    const auto lines = state.lines();
    if (index>=lines.size() || lines[index].placementLocked || !(textureWidth>0 && textureHeight>0 && scale>0) ||
        !std::isfinite(textureWidth) || !std::isfinite(textureHeight) || !std::isfinite(scale) ||
        !(projection.focalLength()>0)) return;
    const auto protection = cfg.avoidEntityOverlap ? projection.protection(center,inVehicle,ordinaryThirdPerson)
                                                    : std::nullopt;
    const auto score = [&](const LineInstance& line,const LineInstance* previous,float offset) -> std::optional<float> {
        const auto world = visibleQuadWorld(line,textureWidth,textureHeight,scale,cfg);
        if (!world) return std::nullopt;
        const auto quad = projection.quad(*world);
        const float visible = clippedQuadArea(quad,projection.viewport());
        if (!(visible>0)) return std::nullopt;
        const float overlap = clippedQuadArea(quad,*protection);
        const float lyricRatio = overlap/visible;
        const float subjectRatio = overlap/protection->area();
        if (lyricRatio<0.20f && subjectRatio<0.20f) return 0.0f;
        const float clipLoss = std::max(0.0f,1.0f-visible/clippedQuadArea(quad));
        const float spacing = previous ? std::max(0.0f,1.0f-(line.pos-previous->pos).length()/cfg.minLineSpacingM)
                                       : 0.0f;
        return lyricRatio+subjectRatio+0.45f*clipLoss+0.25f*spacing+0.08f*offset;
    };
    state.lockInitialPlacement(index,projection.cam,cfg,center,alreadyDrawn,groundZ,protection.has_value(),score);
}

} // namespace caption::lyrics3d
