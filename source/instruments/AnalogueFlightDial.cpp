#include <jibbs/instruments/AnalogueFlightDial.h>

#include <QPainter>
#include <QPolygonF>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <utility>

namespace jibbs
{
namespace
{
constexpr double startAngle = -135;
constexpr double sweepAngle = 270;

QPointF radial(double angle, double radius)
{
    const double radians = qDegreesToRadians(angle);
    return {std::sin(radians) * radius, -std::cos(radians) * radius};
}

void setup(QPainter& painter, int width)
{
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    painter.scale(width / 256.0, width / 256.0);
    painter.translate(128, 128);
}

void text(QPainter& painter, const QRectF& rect, int size, const QString& label,
          QFont::Weight weight = QFont::Normal)
{
    QFont font = painter.font();
    font.setPixelSize(size);
    if (weight != QFont::Normal)
        font.setWeight(weight);
    painter.setFont(font);
    painter.drawText(rect, Qt::AlignCenter, label);
}
}

AnalogueFlightDial::AnalogueFlightDial(Kind kind) : _kind(kind)
{
}

void AnalogueFlightDial::setAirspeedScale(AirspeedScale scale)
{
    if (_kind != Kind::Airspeed || !std::isfinite(scale.maximumKnots)
        || !std::isfinite(scale.minorTickKnots) || !std::isfinite(scale.majorTickKnots)
        || scale.maximumKnots <= 0 || scale.minorTickKnots <= 0 || scale.majorTickKnots <= 0
        || scale.maximumKnots / scale.minorTickKnots > 200
        || scale.maximumKnots / scale.majorTickKnots > 50)
        return;

    _scale = std::move(scale);
    _faceDirty = true;
}

void AnalogueFlightDial::setVerticalSpeedRange(double feetPerMinute)
{
    if (_kind == Kind::VerticalSpeed && std::isfinite(feetPerMinute) && feetPerMinute > 0
        && feetPerMinute != _verticalSpeedRange)
    {
        _verticalSpeedRange = feetPerMinute;
        _faceDirty = true;
    }
}

void AnalogueFlightDial::setGroundSpeedMode(bool groundSpeed)
{
    if (_kind == Kind::Airspeed && _groundSpeed != groundSpeed)
    {
        _groundSpeed = groundSpeed;
        _faceDirty = true;
    }
}

void AnalogueFlightDial::setTrackRateMode(bool trackRate)
{
    if (_kind == Kind::TurnAndSlip && _trackRate != trackRate)
    {
        _trackRate = trackRate;
        _faceDirty = true;
    }
}

void AnalogueFlightDial::setStyle(AnalogueStyle style)
{
    if (_style != style)
    {
        _style = style;
        _faceDirty = true;
    }
}

const QImage& AnalogueFlightDial::image(std::optional<double> value, QSizeF displaySize, bool night,
                                        int resolution, int maximumRefreshHz)
{
    const int size = std::clamp(resolution, 64, 1024);
    const bool directionDial = _kind == Kind::Heading || _kind == Kind::TurnAndSlip;
    const int hz = std::clamp(maximumRefreshHz, 1, directionDial ? 20 : 15);
    if (value && (!std::isfinite(*value) || (_kind == Kind::Airspeed && *value < 0)))
        value.reset();
    if (value)
    {
        switch (_kind)
        {
        case Kind::Airspeed: *value = std::round(std::min(*value, _scale.maximumKnots)); break;
        case Kind::Altimeter: *value = std::round(std::fmod(*value, 100000.0)); break;
        case Kind::Heading:
            *value = std::fmod(std::round(std::remainder(*value, 360.0)) + 360.0, 360.0);
            break;
        case Kind::VerticalSpeed: *value = std::round(*value); break;
        case Kind::TurnAndSlip: *value = std::round(std::clamp(*value, -6.0, 6.0) * 10) / 10; break;
        }
    }

    const bool resize = _frame.size() != QSize(size, size);
    if (resize)
    {
        _face = QImage(size, size, QImage::Format_ARGB32_Premultiplied);
        _frame = QImage(size, size, QImage::Format_ARGB32_Premultiplied);
        if (_kind == Kind::Heading)
            _compassCard = QImage(size, size, QImage::Format_ARGB32_Premultiplied);
    }
    if (_face.isNull() || _frame.isNull())
        return _frame;

    const bool newFace = resize || _faceDirty || night != _night;
    if (newFace)
    {
        paintFace(night);
        if (_kind == Kind::Heading && !_compassCard.isNull())
            paintCompassCard(night);
    }
    if (newFace || displaySize != _displaySize || !_refreshClock.isValid()
        || (value != _value && _refreshClock.nsecsElapsed() >= (1'000'000'000LL + hz - 1) / hz))
    {
        paintValue(value, night);
        _value = value;
        _displaySize = displaySize;
        _night = night;
        _faceDirty = false;
        _refreshClock.start();
    }
    return _frame;
}

void AnalogueFlightDial::paintFace(bool night)
{
    _face.fill(Qt::transparent);
    QPainter painter(&_face);
    setup(painter, _face.width());
    const auto& style = analogueAppearance(_style);
    const bool classic = _style == AnalogueStyle::Classic;
    painter.setPen(Qt::NoPen);
    painter.setBrush(!night ? style.housing : classic ? QColor("#17181b") : style.housing.darker(150));
    painter.drawRoundedRect(QRectF(-124, -124, 248, 248), style.housingRadius, style.housingRadius);
    painter.setBrush(analogueBezelBrush(_style, night));
    painter.drawEllipse(QPointF(), style.bezelRadius, style.bezelRadius);
    painter.setPen(QPen(QColor("#111216"), style.rimWidth));
    painter.setBrush(style.dial);
    painter.drawEllipse(QPointF(), 101, 101);
    for (const QPointF screw : {QPointF(-101, -101), QPointF(101, -101),
                                QPointF(-101, 101), QPointF(101, 101)})
    {
        painter.setBrush(night ? QColor("#50514e") : QColor("#747672"));
        painter.setPen(QPen(QColor("#17181a"), 1.3));
        painter.drawEllipse(screw, 5.5, 5.5);
        painter.drawLine(screw + QPointF(-3, 2), screw + QPointF(3, -2));
    }

    const bool airspeed = _kind == Kind::Airspeed;
    const auto speedAngle = [this](double knots) { return startAngle + sweepAngle * knots / _scale.maximumKnots; };
    if (airspeed && !_groundSpeed)
    {
        for (const auto& arc : _scale.arcs)
        {
            if (!std::isfinite(arc.fromKnots) || !std::isfinite(arc.toKnots))
                continue;
            const double from = speedAngle(std::clamp(arc.fromKnots, 0.0, _scale.maximumKnots));
            const double to = speedAngle(std::clamp(arc.toKnots, 0.0, _scale.maximumKnots));
            if (to > from)
            {
                painter.setPen(QPen(arc.color, 4));
                painter.drawArc(QRectF(-95, -95, 190, 190), qRound((90 - from) * 16), qRound((from - to) * 16));
            }
        }
    }

    painter.setPen(QPen(style.markingColor(night, _style), style.tickWidth));
    const auto mark = [&](double angle, bool major, const QString& label = QString()) {
        painter.drawLine(radial(angle, 91), radial(angle, major ? 79 : 85));
        if (major)
        {
            const QPointF pos = radial(angle, 66);
            text(painter, QRectF(pos.x() - 18, pos.y() - 10, 36, 20), 18, label, style.weight);
        }
    };
    if (airspeed)
    {
        for (int i = 1; i * _scale.minorTickKnots < _scale.maximumKnots; ++i)
            mark(speedAngle(i * _scale.minorTickKnots), false);
        for (int i = 0; i * _scale.majorTickKnots < _scale.maximumKnots; ++i)
            mark(speedAngle(i * _scale.majorTickKnots), true, QString::number(i * _scale.majorTickKnots));
        mark(speedAngle(_scale.maximumKnots), true, QString::number(_scale.maximumKnots));
    }
    else if (_kind == Kind::Altimeter)
    {
        for (int i = 0; i < 50; ++i)
            mark(i * 7.2, i % 5 == 0, i % 5 == 0 ? QString::number(i / 5) : QString());
    }
    if (airspeed)
        text(painter, QRectF(-48, 31, 96, 20), 15, _groundSpeed ? QStringLiteral("GS kt") : QStringLiteral("IAS kt"));
    else if (_kind == Kind::Altimeter)
        text(painter, QRectF(-48, 31, 96, 20), 15, QStringLiteral("ALT ft"));
    else if (_kind == Kind::VerticalSpeed)
    {
        for (int i = -8; i <= 8; ++i)
        {
            const bool major = i % 4 == 0;
            const double rate = _verticalSpeedRange * i / 8000.0;
            const QString label = (i > 0 ? QStringLiteral("+") : QString()) + QString::number(rate, 'g', 3);
            mark(-90 + 145.0 * i / 8, major, label);
        }
        text(painter, QRectF(-52, 26, 104, 18), 13, QStringLiteral("×1000 ft/min"));
    }
    else if (_kind == Kind::TurnAndSlip)
    {
        for (const int angle : {-112, -90, -68, 68, 90, 112})
            painter.drawLine(radial(angle, 51), radial(angle, 62));
        text(painter, QRectF(-68, 28, 136, 18), 13,
             _trackRate ? QStringLiteral("EST. TRK RATE") : QStringLiteral("EST. HDG RATE"));
        painter.drawRoundedRect(QRectF(-48, 50, 96, 23), 9, 9);
        text(painter, QRectF(-48, 50, 96, 23), 13, QStringLiteral("SLIP N/A"));
    }
}

void AnalogueFlightDial::paintCompassCard(bool night)
{
    _compassCard.fill(Qt::transparent);
    QPainter painter(&_compassCard);
    setup(painter, _compassCard.width());
    const auto& style = analogueAppearance(_style);
    painter.setPen(QPen(style.markingColor(night, _style), style.tickWidth - 0.1));
    for (int angle = 0; angle < 360; angle += 5)
    {
        const bool major = angle % 30 == 0;
        painter.drawLine(radial(angle, 90), radial(angle, major ? 78 : 85));
        if (major)
        {
            painter.save();
            painter.rotate(angle);
            const QString label = angle % 90 == 0
                ? QStringLiteral("NESW").mid(angle / 90, 1) : QString::number(angle / 10);
            text(painter, QRectF(-15, -74, 30, 20), 16, label, style.weight);
            painter.restore();
        }
    }
}

void AnalogueFlightDial::paintValue(std::optional<double> value, bool night)
{
    QPainter painter(&_frame);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.drawImage(0, 0, _face);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    setup(painter, _frame.width());
    const auto& style = analogueAppearance(_style);
    const bool classic = _style == AnalogueStyle::Classic;
    const QColor ink = classic ? style.markingColor(night, _style) : night ? style.needle.darker(117) : style.needle;
    if (_kind == Kind::Heading)
    {
        if (value && !_compassCard.isNull())
        {
            painter.save();
            painter.rotate(-*value);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(QRectF(-128, -128, 256, 256), _compassCard);
            painter.restore();
            painter.setPen(QPen(ink, 3));
            painter.drawLine(-27, 0, 27, 0);
            painter.drawLine(0, -21, 0, 15);
            painter.drawLine(-10, 12, 10, 12);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(style.reference);
        painter.drawPolygon(QPolygonF{QPointF(0, -82), QPointF(-6, -95), QPointF(6, -95)});
        if (value && !_compassCard.isNull())
            return;
    }
    if (!value)
    {
        painter.setPen(QColor("#ffd45e"));
        text(painter, QRectF(-48, -12, 96, 24), 21, QStringLiteral("N/A"));
        return;
    }

    const auto needle = [&](double angle, double length, double halfWidth, const QColor& color) {
        painter.save();
        painter.rotate(angle);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        halfWidth *= style.needleWidth;
        const QPointF points[] = {{0, -length}, {-halfWidth, -length + style.needleShoulder},
                                  {-halfWidth, style.needleTail}, {halfWidth, style.needleTail},
                                  {halfWidth, -length + style.needleShoulder}};
        painter.drawPolygon(points, 5);
        painter.restore();
    };
    if (_kind == Kind::Airspeed)
        needle(startAngle + sweepAngle * std::min(*value, _scale.maximumKnots) / _scale.maximumKnots, 80, 3, ink);
    else if (_kind == Kind::Altimeter)
    {
        // One revolution per 100,000, 10,000 and 1,000 feet respectively.
        const double tensAngle = *value / 100000.0 * 360;
        painter.save();
        painter.rotate(tensAngle);
        painter.setPen(Qt::NoPen);
        painter.setBrush(classic ? (night ? QColor("#b69b65") : QColor("#e4c079")) : style.reference);
        painter.drawPolygon(QPolygonF{QPointF(0, -96), QPointF(-5, -86), QPointF(5, -86)});
        painter.restore();
        needle(std::fmod(*value, 10000.0) / 10000.0 * 360, 48, 5, ink);
        needle(std::fmod(*value, 1000.0) / 1000.0 * 360, 80, 2, ink);
    }
    else if (_kind == Kind::VerticalSpeed)
        needle(-90 + 145 * std::clamp(*value / _verticalSpeedRange, -1.0, 1.0), 79, 3, ink);
    else if (_kind == Kind::TurnAndSlip)
    {
        painter.save();
        painter.rotate(*value * (22.0 / 3.0));
        painter.setPen(QPen(ink, 4 * style.needleWidth, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(-41, 0, 41, 0);
        painter.drawLine(0, -16, 0, 12);
        painter.drawLine(-13, 10, 13, 10);
        painter.restore();
        return;
    }
    painter.setPen(QPen(QColor("#111216"), 1));
    painter.setBrush(classic ? ink : night ? style.cap.darker(117) : style.cap);
    painter.drawEllipse(QPointF(), style.capRadius, style.capRadius);
}
}
