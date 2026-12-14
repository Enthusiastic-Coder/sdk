#pragma once

#include <jibbs/matrix/Matrix4x4.h>
#include <algorithm>
#include <tuple>
#include <vector>

// Immutable model-space points with a hierarchy for conservative rejection.
// Leaves contain real vertices, so the flat-plane test is exact to float precision.
class AircraftClearanceGeometry
{
public:
    void build(std::vector<Vector3F> points)
    {
        const auto key = [](const Vector3F& p) { return std::tie(p.x, p.y, p.z); };
        std::sort(points.begin(), points.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
        points.erase(std::unique(points.begin(), points.end(), [&](const auto& a, const auto& b) {
            return key(a) == key(b);
        }), points.end());
        _points = std::move(points);
        if (!_points.empty())
            buildNode(0, _points.size());
    }

    bool empty() const { return _nodes.empty(); }

    bool clears(const Matrix4x4F& model, float groundY) const
    {
        return empty() || clearsNode(0, model, groundY, false);
    }

    // The runway matrix already maps its footprint to [-0.5, 0.5] in X/Z.
    bool clearsRunway(const Matrix4x4F& modelToRunway) const
    {
        return empty() || clearsNode(0, modelToRunway, 0.0f, true);
    }

    static std::pair<float, float> range(const Vector3F& low, const Vector3F& high,
                                        float x, float y, float z, float offset)
    {
        const float a = x * low.x, b = x * high.x;
        const float c = y * low.y, d = y * high.y;
        const float e = z * low.z, f = z * high.z;
        return {offset + std::min(a,b) + std::min(c,d) + std::min(e,f),
                offset + std::max(a,b) + std::max(c,d) + std::max(e,f)};
    }

private:
    struct Node
    {
        Vector3F low, high;
        size_t begin, end;
        size_t right = 0;
    };

    void buildNode(size_t begin, size_t end)
    {
        Node node{_points[begin], _points[begin], begin, end};
        for (size_t i = begin + 1; i < end; ++i)
        {
            const auto& p = _points[i];
            node.low = {std::min(node.low.x,p.x), std::min(node.low.y,p.y), std::min(node.low.z,p.z)};
            node.high = {std::max(node.high.x,p.x), std::max(node.high.y,p.y), std::max(node.high.z,p.z)};
        }
        const auto index = _nodes.size();
        _nodes.push_back(node);
        if (end - begin <= 16)
            return;

        const auto extent = node.high - node.low;
        const auto coordinate = [&](const Vector3F& p) {
            if (extent.x >= extent.y && extent.x >= extent.z)
                return p.x;
            return extent.y >= extent.z ? p.y : p.z;
        };
        const size_t middle = begin + (end - begin) / 2;
        std::nth_element(_points.begin() + begin, _points.begin() + middle, _points.begin() + end,
                         [&](const auto& a, const auto& b) { return coordinate(a) < coordinate(b); });
        buildNode(begin, middle);
        _nodes[index].right = _nodes.size();
        buildNode(middle, end);
    }

    bool clearsNode(size_t index, const Matrix4x4F& m, float surfaceY, bool runway) const
    {
        constexpr float tolerance = 0.02f; // World metres, including runway matrix Y.
        const auto& node = _nodes[index];
        const auto vertical = range(node.low, node.high, m.m21, m.m22, m.m23, m.m24);
        if (vertical.first >= surfaceY - tolerance)
            return true;
        if (runway)
        {
            const auto x = range(node.low, node.high, m.m11, m.m12, m.m13, m.m14);
            const auto z = range(node.low, node.high, m.m31, m.m32, m.m33, m.m34);
            if (x.first > 0.5f || x.second < -0.5f || z.first > 0.5f || z.second < -0.5f)
                return true;
        }
        else if (vertical.second < surfaceY - tolerance)
            return false;

        if (node.right)
            return clearsNode(index + 1, m, surfaceY, runway) && clearsNode(node.right, m, surfaceY, runway);

        for (size_t i = node.begin; i < node.end; ++i)
        {
            const auto& p = _points[i];
            const float y = m.m21*p.x + m.m22*p.y + m.m23*p.z + m.m24;
            if (y >= surfaceY - tolerance)
                continue;
            if (!runway)
                return false;
            const float x = m.m11*p.x + m.m12*p.y + m.m13*p.z + m.m14;
            const float z = m.m31*p.x + m.m32*p.y + m.m33*p.z + m.m34;
            if (std::abs(x) <= 0.5f && std::abs(z) <= 0.5f)
                return false;
        }
        return true;
    }

    std::vector<Vector3F> _points;
    std::vector<Node> _nodes;
};
