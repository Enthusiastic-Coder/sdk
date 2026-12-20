#include <jibbs/instruments/AnalogueHorizon.h>

#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace jibbs
{
namespace
{
constexpr double designSize = 256.0;
const QPointF center(128, 128);
constexpr double apertureRadius = 99.0;

double pitchOffset(double degrees)
{
    if (degrees < -10)
        return 2.8 * (-10 + (degrees + 10) * 0.5);
    if (degrees > 20)
        return 2.8 * (20 + (degrees - 20) * 0.8);
    return 2.8 * degrees;
}

void preparePainter(QPainter& painter, int width)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    const double scale = width / designSize;
    painter.scale(scale, scale);
    painter.translate(center);
}
}

void AnalogueHorizon::setStyle(AnalogueStyle style)
{
    if (_style != style)
    {
        _style = style;
        _styleDirty = true;
    }
}

const QImage& AnalogueHorizon::image(double pitchDegrees, double bankDegrees, const Appearance& appearance)
{
    const int resolution = std::clamp(appearance.resolution, 64, 1024);
    const int maximumRefreshHz = std::clamp(appearance.maximumRefreshHz, 1, 30);
    const QSize pixels(resolution, resolution);
    const bool resolutionChanged = _frame.size() != pixels;
    const bool lightingChanged = _lighting != appearance.lighting;
    const bool displaySizeChanged = _displaySize != appearance.displaySize;
    if (resolutionChanged)
    {
        _face = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        _frame = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
    }
    if (_face.isNull() || _frame.isNull())
        return _frame;

    const bool available = std::isfinite(pitchDegrees) && std::isfinite(bankDegrees);
    const double pitch = available
        ? std::round(std::clamp(pitchDegrees, -90.0, 90.0) * 10) / 10 : 0.0;
    const double bank = available
        ? std::round(std::remainder(bankDegrees, 360.0) * 10) / 10 : 0.0;
    const bool faceChanged = resolutionChanged || lightingChanged || _styleDirty;
    if (faceChanged)
        paintFace(appearance.lighting);
    if (faceChanged || displaySizeChanged
        || !_refreshClock.isValid()
        || ((available != _available || pitch != _pitch || bank != _bank)
            && _refreshClock.nsecsElapsed() >= (1'000'000'000LL + maximumRefreshHz - 1) / maximumRefreshHz))
    {
        if (available)
            paintAttitude(pitch, bank, appearance.lighting);
        else
            paintUnavailable();
        _available = available;
        _pitch = pitch;
        _bank = bank;
        _lighting = appearance.lighting;
        _displaySize = appearance.displaySize;
        _styleDirty = false;
        _refreshClock.start();
    }
    return _frame;
}

void AnalogueHorizon::paintUnavailable()
{
    _frame.fill(Qt::transparent);
    QPainter painter(&_frame);
    painter.drawImage(0, 0, _face);
    preparePainter(painter, _frame.width());
    painter.setPen(Qt::NoPen);
    painter.setBrush(_style == AnalogueStyle::Classic ? QColor("#101216") : analogueAppearance(_style).dial);
    painter.drawEllipse(QPointF(), apertureRadius, apertureRadius);
    QFont font = painter.font();
    font.setPixelSize(21);
    painter.setFont(font);
    painter.setPen(QColor("#ffd45e"));
    painter.drawText(QRectF(-60, -14, 120, 28), Qt::AlignCenter, QStringLiteral("ATT N/A"));
}

void AnalogueHorizon::paintFace(Lighting lighting)
{
    const bool night = lighting == Lighting::Night;
    const auto& style = analogueAppearance(_style);
    const bool classic = _style == AnalogueStyle::Classic;
    _face.fill(Qt::transparent);
    QPainter painter(&_face);
    preparePainter(painter, _face.width());

    QPainterPath housing;
    housing.addRoundedRect(QRectF(-124, -124, 248, 248), style.housingRadius, style.housingRadius);
    QPainterPath aperture;
    aperture.addEllipse(QPointF(), apertureRadius, apertureRadius);
    painter.setPen(Qt::NoPen);
    painter.fillPath(housing.subtracted(aperture),
                      !night ? style.housing : classic ? QColor("#17181b") : style.housing.darker(150));

    QPainterPath bezel;
    bezel.addEllipse(QPointF(), style.bezelRadius, style.bezelRadius);
    painter.fillPath(bezel.subtracted(aperture), analogueBezelBrush(_style, night));
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor("#111216"), style.rimWidth));
    painter.drawEllipse(QPointF(), 101, 101);

    for (const QPointF screw : {QPointF(-101, -101), QPointF(101, -101),
                                QPointF(-101, 101), QPointF(101, 101)})
    {
        painter.setBrush(night ? QColor("#50514e") : QColor("#747672"));
        painter.setPen(QPen(QColor("#17181a"), 1.3));
        painter.drawEllipse(screw, 5.5, 5.5);
        painter.drawLine(screw + QPointF(-3, 2), screw + QPointF(3, -2));
    }

    painter.setPen(QPen(style.markingColor(night, _style), style.tickWidth));
    for (const int angle : {-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60})
    {
        painter.save();
        painter.rotate(angle);
        painter.drawLine(QPointF(0, -std::min<qreal>(110, style.bezelRadius - 1)),
                         QPointF(0, angle % 30 == 0 ? -98 : -103));
        painter.restore();
    }

    painter.setPen(QPen(night ? (classic ? QColor("#d9ad55") : style.reference.darker(120)) : style.reference,
                       3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(QPolygonF{QPointF(-55, 0), QPointF(-22, 0), QPointF(-22, 8)});
    painter.drawPolyline(QPolygonF{QPointF(55, 0), QPointF(22, 0), QPointF(22, 8)});
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(QRectF(-3, -3, 6, 6));
}

void AnalogueHorizon::paintAttitude(double pitch, double bank, Lighting lighting)
{
    const bool night = lighting == Lighting::Night;
    const auto& style = analogueAppearance(_style);
    _frame.fill(Qt::transparent);
    QPainter painter(&_frame);
    painter.save();
    preparePainter(painter, _frame.width());
    QPainterPath aperture;
    aperture.addEllipse(QPointF(), apertureRadius, apertureRadius);
    painter.setClipPath(aperture);
    painter.rotate(-bank);
    painter.translate(0, pitchOffset(pitch));
    painter.fillRect(QRectF(-420, -420, 840, 420), night ? QColor("#205375") : QColor("#327aa1"));
    painter.fillRect(QRectF(-420, 0, 840, 420), night ? QColor("#53382e") : QColor("#895c43"));
    painter.setPen(QPen(style.markingColor(night, _style), style.tickWidth));
    painter.drawLine(QPointF(-420, 0), QPointF(420, 0));
    QFont font = painter.font();
    font.setPixelSize(12);
    if (style.weight != QFont::Normal)
        font.setWeight(style.weight);
    painter.setFont(font);
    for (int angle = -90; angle <= 90; angle += 5)
    {
        if (angle == 0 || std::abs(pitchOffset(pitch) - pitchOffset(angle)) > apertureRadius + 8)
            continue;
        const bool major = angle % 10 == 0;
        const double y = -pitchOffset(angle);
        const double halfWidth = major ? 25 : 12;
        painter.drawLine(QPointF(-halfWidth, y), QPointF(halfWidth, y));
        if (major)
        {
            const QString degrees = QString::number(std::abs(angle));
            painter.drawText(QRectF(-54, y - 8, 23, 16), Qt::AlignRight | Qt::AlignVCenter, degrees);
            painter.drawText(QRectF(31, y - 8, 23, 16), Qt::AlignLeft | Qt::AlignVCenter, degrees);
        }
    }
    painter.restore();
    painter.drawImage(0, 0, _face);

    preparePainter(painter, _frame.width());
    painter.rotate(-bank);
    painter.setBrush(_style == AnalogueStyle::Classic ? style.markingColor(night, _style) : style.reference);
    painter.setPen(Qt::NoPen);
    painter.drawPolygon(QPolygonF{QPointF(0, -96), QPointF(-6, -85), QPointF(6, -85)});
}
}
