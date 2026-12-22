#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QRectF>
#include <QStringList>

#include <optional>

class QPainter;

namespace jibbs
{
void drawReportedNavigationModes(QPainter& painter, const QRectF& viewport, const QStringList& modes);

struct GlassPfdTelemetry
{
    enum class Direction { TrueHeading, MagneticHeading, Track };

    std::optional<double> pitchDegrees;
    std::optional<double> bankDegrees;
    std::optional<double> speedKnots;
    bool usesGroundSpeed = false;
    std::optional<double> altitudeFeet;
    std::optional<double> directionDegrees;
    Direction direction = Direction::TrueHeading;
    std::optional<double> groundSpeedKnots;
    std::optional<double> verticalSpeedFeetPerMinute;

    std::optional<double> mach;
    QStringList reportedNavigationModes;

    bool operator==(const GlassPfdTelemetry& other) const;
};

class GlassPfdRenderer
{
public:
    enum class Style { SR22, C172G1000, AW139, Boeing, Embraer, Airbus };
    static constexpr int designWidth = 770;
    static constexpr int designHeight = 512;

    void render(QPainter& painter, const QRectF& viewport, GlassPfdTelemetry telemetry, Style style = Style::SR22);

private:
    QImage _frame;
    QElapsedTimer _refresh;
    GlassPfdTelemetry _previous;
    Style _style = Style::SR22;
    bool _compact = false;
};
}
