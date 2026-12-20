#pragma once

#include <jibbs/instruments/AnalogueAppearance.h>

#include <QElapsedTimer>
#include <QImage>
#include <QSizeF>

namespace jibbs
{
class AnalogueHorizon
{
public:
    enum class Lighting { Day, Night };

    struct Appearance
    {
        QSizeF displaySize;
        Lighting lighting = Lighting::Day;
        int resolution = 256;
        int maximumRefreshHz = 30;
    };

    // Positive pitch is nose-up. The bank convention matches the cockpit PFD.
    const QImage& image(double pitchDegrees, double bankDegrees, const Appearance& appearance);
    void setStyle(AnalogueStyle style);

private:
    void paintFace(Lighting lighting);
    void paintAttitude(double pitchDegrees, double bankDegrees, Lighting lighting);
    void paintUnavailable();

    QImage _face;
    QImage _frame;
    QElapsedTimer _refreshClock;
    QSizeF _displaySize;
    Lighting _lighting = Lighting::Day;
    double _pitch = 0;
    double _bank = 0;
    bool _available = false;
    AnalogueStyle _style = AnalogueStyle::Classic;
    bool _styleDirty = false;
};
}
