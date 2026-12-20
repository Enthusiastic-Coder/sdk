#pragma once

#include <jibbs/instruments/AnalogueAppearance.h>

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QSizeF>

#include <optional>
#include <vector>

namespace jibbs
{
class AnalogueFlightDial
{
public:
    enum class Kind { Airspeed, Altimeter, Heading, VerticalSpeed, TurnAndSlip };

    struct OperatingArc
    {
        double fromKnots;
        double toKnots;
        QColor color;
    };

    struct AirspeedScale
    {
        double maximumKnots = 200;
        double minorTickKnots = 10;
        double majorTickKnots = 40;
        std::vector<OperatingArc> arcs;
    };

    explicit AnalogueFlightDial(Kind kind);
    void setAirspeedScale(AirspeedScale scale);
    void setVerticalSpeedRange(double feetPerMinute);
    void setGroundSpeedMode(bool groundSpeed);
    void setTrackRateMode(bool trackRate);
    void setStyle(AnalogueStyle style);
    const QImage& image(std::optional<double> value, QSizeF displaySize, bool night,
                        int resolution = 256, int maximumRefreshHz = 15);

private:
    void paintFace(bool night);
    void paintCompassCard(bool night);
    void paintValue(std::optional<double> value, bool night);

    Kind _kind;
    AirspeedScale _scale;
    double _verticalSpeedRange = 2000;
    QImage _face;
    QImage _compassCard;
    QImage _frame;
    QElapsedTimer _refreshClock;
    QSizeF _displaySize;
    std::optional<double> _value;
    bool _night = false;
    bool _faceDirty = true;
    bool _groundSpeed = false;
    bool _trackRate = false;
    AnalogueStyle _style = AnalogueStyle::Classic;
};
}
