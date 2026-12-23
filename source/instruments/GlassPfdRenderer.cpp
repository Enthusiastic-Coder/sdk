#include <jibbs/instruments/GlassPfdRenderer.h>

#include <QFontDatabase>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <tuple>

// Adapted from FlightSimulator/SR22CockpitRenderer.cpp, primary display only.
namespace jibbs
{
namespace
{
const QColor background(12, 19, 24), screen(5, 13, 18), border(60, 78, 87);
const QColor white(236, 244, 249), muted(148, 173, 185), cyan(109, 221, 244);
const QColor amber(255, 193, 91), boeingGreen(149, 232, 175);
const QColor airbusGreen(114, 245, 145), airbusYellow(255, 225, 74);

struct Appearance
{
    enum class Bezel { Rounded, Rectangular, Recessed };
    enum class Symbol { Wings, Diamond };
    enum class Airliner { None, Boeing, Embraer, Airbus };
    QString title;
    QColor sky;
    QColor earth;
    Bezel bezel = Bezel::Rounded;
    qreal speedTickSpacing = 30;
    qreal speedTickKnots = 10;
    Symbol symbol = Symbol::Wings;
    Airliner airliner = Airliner::None;

    bool isAirliner() const { return airliner != Airliner::None; }
    bool isBoeing() const { return airliner == Airliner::Boeing; }
    bool isEmbraer() const { return airliner == Airliner::Embraer; }
    bool isAirbus() const { return airliner == Airliner::Airbus; }
};

const Appearance& appearanceFor(GlassPfdRenderer::Style style)
{
    static const Appearance sr22{QStringLiteral("PRIMARY FLIGHT"), QColor(42, 121, 184), QColor(126, 82, 47)};
    static const Appearance c172{QStringLiteral("C172  PRIMARY FLIGHT"), QColor(39, 105, 173), QColor(114, 76, 44),
                                 Appearance::Bezel::Rectangular, 36};
    static const Appearance aw139{QStringLiteral("AW139  PRIMARY FLIGHT"), QColor(44, 109, 143), QColor(108, 78, 56),
                                  Appearance::Bezel::Recessed, 22, 5, Appearance::Symbol::Diamond};
    static const Appearance boeing{QStringLiteral("BOEING  PRIMARY FLIGHT"), QColor(48, 126, 194), QColor(145, 91, 48),
                                   Appearance::Bezel::Rectangular, 24, 10, Appearance::Symbol::Wings, Appearance::Airliner::Boeing};
    static const Appearance embraer{QString(), QColor(39, 112, 158), QColor(120, 84, 55),
                                    Appearance::Bezel::Recessed, 28, 10, Appearance::Symbol::Diamond, Appearance::Airliner::Embraer};
    static const Appearance airbus{QString(), QColor(36, 103, 178), QColor(130, 82, 47),
                                   Appearance::Bezel::Rectangular, 30, 10, Appearance::Symbol::Wings, Appearance::Airliner::Airbus};
    switch (style)
    {
    case GlassPfdRenderer::Style::SR22: return sr22;
    case GlassPfdRenderer::Style::C172G1000: return c172;
    case GlassPfdRenderer::Style::AW139: return aw139;
    case GlassPfdRenderer::Style::Boeing: return boeing;
    case GlassPfdRenderer::Style::Embraer: return embraer;
    case GlassPfdRenderer::Style::Airbus: return airbus;
    }
    return sr22;
}

void label(QPainter& p, const QRectF& box, const QString& value, int size,
           const QColor& colour = white, Qt::Alignment alignment = Qt::AlignCenter)
{
    QFont font = p.font();
    font.setPixelSize(size);
    p.setFont(font);
    p.setPen(colour);
    p.drawText(box, alignment, value);
}

void frame(QPainter& p, const QRectF& rect, const Appearance& appearance)
{
    if (appearance.bezel == Appearance::Bezel::Recessed)
    {
        p.setPen(QPen(QColor(68, 80, 88), 2));
        p.setBrush(QColor(23, 29, 35));
        p.drawRoundedRect(rect, 7, 7);
        p.setPen(QPen(QColor(50, 65, 73), 1.5));
        p.setBrush(QColor(7, 15, 19));
        p.drawRoundedRect(rect.adjusted(7, 6, -7, -6), 3, 3);
        return;
    }
    if (appearance.bezel == Appearance::Bezel::Rectangular)
    {
        p.setPen(QPen(QColor(63, 70, 76), 2));
        p.setBrush(QColor(26, 30, 34));
        p.drawRoundedRect(rect, 3, 3);
        p.setPen(QPen(QColor(8, 10, 12), 2));
        p.setBrush(QColor(5, 9, 12));
        p.drawRect(rect.adjusted(8, 7, -8, -7));
        return;
    }
    p.setPen(QPen(border, 2));
    p.setBrush(screen);
    p.drawRoundedRect(rect, 9, 9);
}

QString number(double n)
{
    return QString::number(n, 'f', 0);
}

QString bearing(double degrees)
{
    const int rounded = qRound(std::fmod(degrees, 360.0));
    return QStringLiteral("%1").arg((rounded + 360) % 360, 3, 10, QLatin1Char('0'));
}

QPointF polar(double degrees, double radius)
{
    const double angle = qDegreesToRadians(degrees);
    return {radius * std::sin(angle), -radius * std::cos(angle)};
}

void boeingAttitude(QPainter& p, const QRectF& rect, double pitchDegrees, double bankDegrees, bool compact)
{
    p.save();
    QPainterPath window;
    window.addRoundedRect(rect, 29, 29);
    p.setClipPath(window, Qt::IntersectClip);
    p.fillRect(rect, QColor(48, 100, 192));
    p.translate(rect.center());

    constexpr qreal pixelsPerDegree = 4.0;
    const qreal pitchOffset = std::clamp(pitchDegrees, -90.0, 90.0) * pixelsPerDegree;
    const qreal visibleRadius = std::hypot(rect.width(), rect.height()) / 2;
    const qreal backdrop = visibleRadius + std::abs(pitchOffset) + 2;
    p.save();
    p.rotate(-bankDegrees);
    p.translate(0, pitchOffset);
    p.fillRect(QRectF(-backdrop, 0, 2 * backdrop, backdrop), QColor(116, 75, 30));
    p.setPen(QPen(white, 2.8));
    p.drawLine(QPointF(-backdrop, 0), QPointF(backdrop, 0));

    const int pitchStep = compact ? 10 : 5;
    const qreal labelMargin = 13;
    for (int pitch = -90; pitch <= 90; pitch += pitchStep)
    {
        const qreal y = -pitch * pixelsPerDegree;
        if (pitch == 0 || std::abs(y + pitchOffset) > visibleRadius + labelMargin)
            continue;
        const bool major = pitch % 10 == 0;
        const qreal halfWidth = pitch % 20 == 0 ? 65 : major ? 48 : 25;
        p.setPen(QPen(white, major ? 2.5 : 1.7));
        p.drawLine(QPointF(-halfWidth, y), QPointF(halfWidth, y));
        if (major && (!compact || pitch % 20 == 0))
        {
            const QString degrees = QString::number(std::abs(pitch));
            label(p, QRectF(-halfWidth - 36, y - labelMargin, 32, 2 * labelMargin), degrees, 22);
            label(p, QRectF(halfWidth + 4, y - labelMargin, 32, 2 * labelMargin), degrees, 22);
        }
    }
    p.restore();

    const qreal radius = rect.height() / 2 - 8;
    p.setPen(QPen(QColor(224, 237, 247, 145), 1.4));
    p.drawArc(QRectF(-radius, -radius, 2 * radius, 2 * radius), 28 * 16, 124 * 16);
    p.setPen(QPen(white, 2.3));
    for (int angle : {-60, -45, -30, -20, -10, 10, 20, 30, 45, 60})
    {
        if (compact && angle % 30 != 0 && std::abs(angle) != 10)
            continue;
        p.drawLine(polar(angle, radius), polar(angle, radius - (angle % 30 == 0 ? 13 : 7)));
    }
    const QPointF zero[] = {{-7, -radius + 1}, {7, -radius + 1}, {0, -radius + 10}};
    p.setPen(Qt::NoPen);
    p.setBrush(white);
    p.drawPolygon(zero, 3);

    p.save();
    p.rotate(-std::remainder(bankDegrees, 360.0));
    const QPointF pointer[] = {{0, -radius + 14}, {-8, -radius + 29}, {8, -radius + 29}};
    p.setPen(QPen(QColor(12, 19, 24), 1.8));
    p.setBrush(amber);
    p.drawPolygon(pointer, 3);
    p.restore();

    // The fixed reference stays level while the background, ladder and roll pointer move.
    p.setPen(QPen(white, 2.6, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(QColor(7, 11, 15));
    for (const int side : {-1, 1})
    {
        const QPointF wing[] = {{side * 129.0, -5}, {side * 57.0, -5}, {side * 57.0, 16},
                                {side * 66.0, 16}, {side * 66.0, 4}, {side * 129.0, 4}};
        p.drawPolygon(wing, 6);
    }
    p.drawRect(QRectF(-5, -5, 10, 10));
    p.restore();
}

void attitude(QPainter& p, const QRectF& rect, double pitchDegrees, double bankDegrees, const Appearance& appearance,
              bool compact = false)
{
    if (appearance.isBoeing())
    {
        boeingAttitude(p, rect, pitchDegrees, bankDegrees, compact);
        return;
    }
    const QPointF c = rect.center();
    p.save();
    p.setClipRect(rect, Qt::IntersectClip);
    p.translate(c);
    p.rotate(-bankDegrees);
    constexpr double pixelsPerDegree = 4.0;
    p.translate(0, std::clamp(pitchDegrees, -90.0, 90.0) * pixelsPerDegree);
    p.fillRect(QRectF(-2000, -2000, 4000, 2000), appearance.sky);
    p.fillRect(QRectF(-2000, 0, 4000, 2000), appearance.earth);
    p.setPen(QPen(white, 2.5));
    p.drawLine(QPointF(-1000, 0), QPointF(1000, 0));
    const int pitchStep = appearance.isAirliner() ? 10 : 5;
    const int pitchLabelSize = appearance.isAirbus() ? 20 : 15;
    for (int pitch = -90; pitch <= 90; pitch += pitchStep)
    {
        if (pitch == 0) continue;
        const double y = -pitch * pixelsPerDegree;
        const bool major = pitch % (2 * pitchStep) == 0;
        const double w = major ? 34 : 18;
        p.setPen(QPen(white, 1.8));
        p.drawLine(QPointF(-w, y), QPointF(w, y));
        if (major)
        {
            label(p, QRectF(-83, y - 11, 40, 22), QString::number(std::abs(pitch)), pitchLabelSize);
            label(p, QRectF(43, y - 11, 40, 22), QString::number(std::abs(pitch)), pitchLabelSize);
        }
    }
    p.restore();

    // Fixed bank scale and moving bank pointer.
    p.save();
    p.setClipRect(rect, Qt::IntersectClip);
    p.translate(c);
    p.setPen(QPen(white, 1.8));
    const double radius = appearance.isAirliner() ? 148 : 110;
    for (int angle : {-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60})
        p.drawLine(polar(angle, radius), polar(angle, radius - (angle % 30 == 0 ? 12 : 6)));
    const bool airbus = appearance.isAirbus();
    const QPointF pointer = polar(-std::remainder(bankDegrees, 360.0), radius - 15);
    p.setPen(Qt::NoPen);
    p.setBrush(airbus ? airbusYellow : white);
    p.drawPolygon(QPolygonF{pointer, polar(-bankDegrees - 3, radius - 27),
                            polar(-bankDegrees + 3, radius - 27)});
    const bool diamond = appearance.symbol == Appearance::Symbol::Diamond;
    const auto wings = [&p, diamond, airbus] {
        for (const int side : {-1, 1})
        {
            const QPointF points[] = {{side * (diamond ? 79.0 : 92.0), 0}, {side * 28.0, 0},
                                      {side * 28.0, airbus ? 10.0 : diamond ? 8.0 : 13.0}};
            p.drawPolyline(points, 3);
        }
    };
    p.setPen(QPen(QColor(12, 19, 24), 7, Qt::SolidLine, Qt::RoundCap));
    wings();
    p.setPen(QPen(airbus ? airbusYellow : diamond ? QColor(149, 239, 189) : amber,
                  airbus ? 4 : 3, Qt::SolidLine, Qt::RoundCap));
    wings();
    if (diamond)
    {
        const QPointF center[] = {{-7, 0}, {0, -5}, {7, 0}, {0, 5}};
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(center, 4);
    }
    else if (airbus)
    {
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(-5, -5, 10, 10));
    }
    else
        p.drawEllipse(QPointF(), 3, 3);
    p.restore();
}

void tape(QPainter& p, const QRectF& rect, double value, bool speed, const Appearance& appearance, bool compact = false)
{
    p.save();
    p.setClipRect(rect, Qt::IntersectClip);
    const bool recessed = appearance.bezel == Appearance::Bezel::Recessed;
    const bool rectangular = appearance.bezel == Appearance::Bezel::Rectangular;
    const bool airbus = appearance.isAirbus();
    const bool boeing = appearance.isBoeing();
    p.fillRect(rect, boeing ? QColor(29, 38, 52) : recessed ? QColor(30, 48, 54) : rectangular ? QColor(41, 47, 53) : QColor(23, 38, 46));
    const double tickScale = boeing && compact ? 2.0 : 1.0;
    const double step = (speed ? appearance.speedTickKnots : 100) * tickScale;
    const double cy = rect.center().y();
    const double spacing = (speed ? appearance.speedTickSpacing : 30) * tickScale;
    const double base = std::floor(value / step) * step;
    const int tickCount = std::max(6, qCeil(rect.height() / (2 * spacing)) + 1);
    for (int i = -tickCount; i <= tickCount; ++i)
    {
        const double mark = base + i * step;
        if (speed && mark < 0) continue;
        const double y = cy - (mark - value) * spacing / step;
        if (boeing && (y < rect.top() - 12 || y > rect.bottom() + 12))
            continue;
        const double x = speed ? rect.right() : rect.left();
        p.setPen(QPen(airbus || boeing ? white : muted, boeing ? 2 : 1.5));
        const bool major = appearance.isAirliner()
            ? std::fmod(mark, speed ? 20.0 : 200.0) == 0
            : !speed || step >= 10 || std::fmod(mark, 10.0) == 0;
        const int tickLength = major ? 10 : 5;
        p.drawLine(QPointF(x, y), QPointF(x + (speed ? -tickLength : tickLength), y));
        if (major)
            label(p, QRectF(rect.x() + (speed ? 0 : 9), y - 12, rect.width() - 9, 24),
                  number(mark), (airbus || boeing || appearance.isEmbraer()) ? 20 : speed ? 19 : 18);
    }
    const qreal windowHalfHeight = airbus || boeing ? 27 : 23;
    const QRectF readout(rect.x() + 2, cy - windowHalfHeight, rect.width() - 4, 2 * windowHalfHeight);
    const QColor windowOutline = airbus ? airbusYellow
        : ((rectangular || appearance.airliner == Appearance::Airliner::Boeing) ? white : cyan);
    p.setPen(QPen(windowOutline, airbus ? 3 : 2));
    p.setBrush(airbus || boeing ? QColor(Qt::black) : background);
    if (recessed || airbus)
    {
        const qreal notch = airbus ? 13 : 9;
        const qreal left = readout.left() + (speed ? 0 : notch);
        const qreal right = readout.right() - (speed ? notch : 0);
        const qreal edge = speed ? right : left;
        const QPointF points[] = {{left, readout.top()}, {right, readout.top()},
                                  {edge, cy - 7}, {speed ? readout.right() : readout.left(), cy},
                                  {edge, cy + 7}, {right, readout.bottom()}, {left, readout.bottom()}};
        if (speed)
            p.drawPolygon(points, 7);
        else
        {
            const QPointF altitudePoints[] = {points[0], points[1], points[5], points[6], points[4], points[3], points[2]};
            p.drawPolygon(altitudePoints, 7);
        }
    }
    else if (rectangular)
        p.drawRect(readout);
    else
        p.drawRoundedRect(readout, 4, 4);
    if (airbus)
        label(p, readout.translated(speed ? -4 : 4, 0), number(value), speed ? 34 : 30, airbusGreen);
    else if (boeing)
        label(p, readout.translated(speed ? -4 : 4, 0), number(value), speed ? 39 : 33);
    else
        label(p, readout, number(value), appearance.isEmbraer() ? 30 : speed ? 29 : 25, white);
    p.restore();
}

void compass(QPainter& p, const QPointF& c, double radius, double heading)
{
    p.setPen(QPen(border, 1.5));
    p.setBrush(background);
    p.drawEllipse(c, radius, radius);
    for (int b = 0; b < 360; b += 10)
    {
        const double relative = b - heading;
        p.setPen(QPen(b % 30 == 0 ? white : muted, 1.5));
        p.drawLine(c + polar(relative, radius), c + polar(relative, radius - (b % 30 == 0 ? 10 : 5)));
        if (b % 30 == 0)
        {
            QString name = QString::number(b / 10);
            if (b % 90 == 0) name = QStringLiteral("NESW").mid(b / 90, 1);
            const auto a = c + polar(relative, radius - 22);
            label(p, QRectF(a.x()-16, a.y()-10, 32, 20), name, 14);
        }
    }
    p.setPen(QPen(white, 2.5));
    p.drawLine(c + QPointF(-14, 2), c + QPointF(14, 2));
    p.drawLine(c + QPointF(0, -15), c + QPointF(0, 13));
    p.drawLine(c + QPointF(-6, 10), c + QPointF(6, 10));
    p.setBrush(cyan);
    p.setPen(Qt::NoPen);
    p.drawPolygon(QPolygonF{c + QPointF(0, -radius + 8), c + QPointF(-5, -radius - 2), c + QPointF(5, -radius - 2)});
}

void airbusHeadingScale(QPainter& p, const QRectF& rect, double heading)
{
    p.save();
    p.setClipRect(rect, Qt::IntersectClip);
    p.fillRect(rect, background);
    const double center = rect.center().x();
    const double baseline = rect.top() + 16;
    constexpr double spacing = 4; // design pixels per degree
    p.setPen(QPen(white, 2));
    p.drawLine(QPointF(rect.left(), baseline), QPointF(rect.right(), baseline));
    for (int bearing = 0; bearing < 360; bearing += 5)
    {
        const double x = center + std::remainder(bearing - heading, 360.0) * spacing;
        if (x < rect.left() || x > rect.right())
            continue;
        const bool major = bearing % 10 == 0;
        p.setPen(QPen(white, 2));
        p.drawLine(QPointF(x, baseline), QPointF(x, baseline + (major ? 12 : 6)));
        if (major && x - 20 >= rect.left() && x + 20 <= rect.right())
            label(p, QRectF(x - 20, baseline + 13, 40, 22), QString::number(bearing / 10), 20);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(airbusYellow);
    p.drawPolygon(QPolygonF{QPointF(center, baseline + 3), QPointF(center - 9, baseline - 11),
                            QPointF(center + 9, baseline - 11)});
    p.restore();
}

void airlinerPrimary(QPainter& p, const GlassPfdTelemetry& f, const Appearance& appearance, bool compact)
{
    const bool boeing = appearance.isBoeing();
    const bool embraer = appearance.isEmbraer();
    const bool airbus = appearance.isAirbus();
    const bool modernReadouts = embraer || airbus;
    const QColor& sourceColour = modernReadouts || boeing ? cyan : white;
    QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    font.setStretch(modernReadouts ? 100 : 90);
    p.setFont(font);
    frame(p, QRectF(10, 10, 750, 492), appearance);
    constexpr qreal modeSpace = 36;
    drawReportedNavigationModes(p, QRectF(22, 18, 726, modeSpace), f.reportedNavigationModes);
    const QRectF horizon(204, 48 + modeSpace, 338, 338 - modeSpace);
    const QRectF speed(91, horizon.top(), 106, horizon.height());
    const QRectF altitude(549, horizon.top(), 113, horizon.height());
    const QString na = QStringLiteral("N/A");
    Appearance a = appearance;
    if (boeing)
    {
        a.bezel = Appearance::Bezel::Recessed; // pointed tape windows
    }
    label(p, QRectF(204, 19 + modeSpace, 338, 25), QStringLiteral("ESTIMATED ATTITUDE"), modernReadouts || boeing ? 19 : 15, modernReadouts || boeing ? white : muted);
    label(p, QRectF(91, 19 + modeSpace, 106, 25), f.usesGroundSpeed ? QStringLiteral("GS KT") : QStringLiteral("IAS KT"), modernReadouts || boeing ? 20 : 16, sourceColour);
    label(p, QRectF(549, 19 + modeSpace, 113, 25), QStringLiteral("ALT FT"), modernReadouts || boeing ? 20 : 16, sourceColour);
    if (f.pitchDegrees && f.bankDegrees)
        attitude(p, horizon, *f.pitchDegrees, *f.bankDegrees, a, compact);
    else label(p, horizon, QStringLiteral("ATT N/A"), 24, amber);
    if (f.speedKnots) tape(p, speed, *f.speedKnots, true, a, compact);
    else label(p, speed, na, 20, amber);
    if (f.altitudeFeet) tape(p, altitude, *f.altitudeFeet, false, a, compact);
    else label(p, altitude, na, 20, amber);

    const QRectF vs(669, horizon.top(), 69, horizon.height());
    const auto yFor = [&vs](double rate) {
        const double m = std::abs(rate);
        const double d = m <= 2000 ? m * 0.055 : 110 + std::min(m - 2000, 4000.0) * 0.012;
        return vs.center().y() - std::copysign(d * vs.height() / 338.0, rate);
    };
    const QColor vsBackground = embraer ? QColor(23, 41, 50) : QColor(32, 39, 44);
    p.fillRect(vs, vsBackground);
    if (boeing)
    {
        p.setPen(QPen(white, 1.5));
        p.drawLine(QPointF(671, yFor(6000)), QPointF(671, yFor(-6000)));
    }
    if (f.verticalSpeedFeetPerMinute)
    {
        const double y = yFor(*f.verticalSpeedFeetPerMinute);
        if (embraer || boeing)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(boeing ? boeingGreen : cyan);
            p.drawPolygon(QPolygonF{QPointF(709, y), QPointF(729, y - 7), QPointF(729, y + 7)});
        }
        else
        {
            p.setPen(QPen(airbus ? airbusGreen : white, airbus ? 4 : 2.5));
            p.drawLine(QPointF(735, vs.center().y()), QPointF(airbus ? 709 : 671, y));
        }
    }
    for (int rate : {-6000, -2000, -1000, 0, 1000, 2000, 6000})
    {
        const double y = yFor(rate);
        p.setPen(QPen(white, 1.5));
        if (boeing && compact && std::abs(rate) == 1000)
            continue;
        p.drawLine(QPointF(671, y), QPointF(680, y));
        if (boeing && compact)
            continue;
        const QRectF tickLabel = airbus ? QRectF(682, y - 11, 24, 22) : QRectF(682, y - 9, 24, 18);
        p.fillRect(tickLabel, vsBackground);
        label(p, tickLabel, QString::number(std::abs(rate)/1000), airbus ? 19 : 14);
    }
    if (f.verticalSpeedFeetPerMinute)
    {
        const double rate = *f.verticalSpeedFeetPerMinute;
        label(p, QRectF(550, 394, 188, 25), (rate > 0 ? QStringLiteral("+") : QString()) + number(rate) + QStringLiteral(" FPM"),
              boeing ? 23 : airbus ? 21 : 17, boeing ? boeingGreen : airbus ? airbusGreen : white);
    }
    else label(p, QRectF(550, 394, 188, 25), QStringLiteral("VS N/A"), 17, amber);
    label(p, QRectF(669, 19 + modeSpace, 69, 25), QStringLiteral("VS"), modernReadouts ? 20 : 15, sourceColour);

    // Partial compass rose: no selected-heading bug or invented guidance.
    const QRectF arcBox(204, 391, 338, 101);
    QString source = QStringLiteral("HDG");
    if (f.directionDegrees)
    {
        const double heading = *f.directionDegrees;
        if (f.direction == GlassPfdTelemetry::Direction::TrueHeading) source = QStringLiteral("HDG TRUE");
        else if (f.direction == GlassPfdTelemetry::Direction::MagneticHeading) source = QStringLiteral("HDG MAG");
        else source = QStringLiteral("TRACK");
        if (airbus)
            airbusHeadingScale(p, QRectF(212, 422, 322, 62), heading);
        else
        {
            p.save();
            p.setClipRect(arcBox, Qt::IntersectClip);
            const QPointF c(373, 573);
            constexpr double r = 151;
            p.setPen(QPen(white, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawArc(QRectF(c.x()-r,c.y()-r,2*r,2*r), 45*16, 90*16);
            for (int b = 0; b < 360; b += boeing && compact ? 10 : 5)
            {
                const double rel = std::remainder(b-heading, 360.0);
                if (std::abs(rel) > 45) continue;
                p.setPen(QPen(white, 1.5));
                p.drawLine(c+polar(rel,r), c+polar(rel,r-(b%10==0?10:5)));
                if (b % (boeing && compact ? 20 : 10) == 0)
                {
                    const QPointF pt = c+polar(rel,r-23);
                    label(p, boeing ? QRectF(pt.x()-16,pt.y()-11,32,22) : QRectF(pt.x()-15,pt.y()-9,30,18),
                          boeing && b == 0 ? QStringLiteral("N") : QString::number(b/10), boeing ? 20 : 15);
                }
            }
            p.setPen(QPen(boeing ? cyan : white, boeing ? 3 : 2));
            p.drawLine(QPointF(373, 414), QPointF(373, 425));
            p.restore();
        }
    }
    label(p, QRectF(204, 389, 338, 25), source + QStringLiteral(" ") + (f.directionDegrees ? bearing(*f.directionDegrees) + QChar(0x00b0) : na),
          modernReadouts || boeing ? 23 : 19, sourceColour);
    if ((airbus || boeing) && f.mach)
    {
        const QString mach = *f.mach == 0 ? QStringLiteral("<0.001") : QString::number(*f.mach, 'f', 3);
        label(p, QRectF(25, 410, 174, 26), QStringLiteral("MACH %1").arg(mach), 22, boeing ? boeingGreen : airbusGreen);
    }
    else if (!airbus && (f.mach || !embraer))
        label(p, QRectF(25, 410, 174, 26), f.mach ? QStringLiteral("MACH %1").arg(*f.mach,0,'f',2) : QStringLiteral("MACH N/A"), embraer ? 22 : 18);
    label(p, QRectF(25, 441, 174, 26), f.groundSpeedKnots ? QStringLiteral("GS %1 KT").arg(number(*f.groundSpeedKnots)) : QStringLiteral("GS N/A"), modernReadouts || boeing ? 21 : 17);
}

void primary(QPainter& p, const GlassPfdTelemetry& f, const Appearance& appearance, bool compact)
{
    if (appearance.isAirliner())
    {
        airlinerPrimary(p, f, appearance, compact);
        return;
    }
    static const QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    static const QFont sans = [] {
        QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
        font.setWeight(QFont::DemiBold);
        return font;
    }();
    static const QFont condensed = [] {
        QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
        font.setWeight(QFont::Medium);
        font.setStretch(90);
        return font;
    }();
    p.setFont(appearance.bezel == Appearance::Bezel::Recessed ? condensed
        : appearance.bezel == Appearance::Bezel::Rectangular ? sans : fixed);
    const QString unavailable = QStringLiteral("N/A");
    const QRectF attitudeBox(120, 70, 514, 280);
    const QRectF speedBox(26, 70, 90, 280);
    const QRectF altitudeBox(638, 70, 106, 280);
    frame(p, QRectF(10, 10, 750, 492), appearance);
    label(p, QRectF(30, 17, 710, 26), appearance.title, 17, muted);
    label(p, QRectF(26, 43, 90, 24), f.usesGroundSpeed ? QStringLiteral("GS KT") : QStringLiteral("IAS KT"), 17, cyan);
    label(p, QRectF(altitudeBox.x(), 43, 106, 24), QStringLiteral("ALT FT"), 17, cyan);
    if (f.pitchDegrees && f.bankDegrees)
        attitude(p, attitudeBox, *f.pitchDegrees, *f.bankDegrees, appearance);
    else
        label(p, attitudeBox, QStringLiteral("ATT N/A"), 26, amber);
    label(p, QRectF(attitudeBox.x(), 44, attitudeBox.width(), 22), QStringLiteral("ESTIMATED ATTITUDE"), 15, muted);

    if (f.speedKnots)
        tape(p, speedBox, *f.speedKnots, true, appearance);
    else
        label(p, speedBox, unavailable, 20, amber);
    if (f.altitudeFeet)
        tape(p, altitudeBox, *f.altitudeFeet, false, appearance);
    else
        label(p, altitudeBox, unavailable, 20, amber);

    QString directionLabel = QStringLiteral("HDG");
    if (f.directionDegrees)
    {
        compass(p, QPointF(377, 424), 69, *f.directionDegrees);
        switch (f.direction)
        {
        case GlassPfdTelemetry::Direction::TrueHeading: directionLabel = QStringLiteral("HDG TRUE"); break;
        case GlassPfdTelemetry::Direction::MagneticHeading: directionLabel = QStringLiteral("HDG MAG"); break;
        case GlassPfdTelemetry::Direction::Track: directionLabel = QStringLiteral("TRACK"); break;
        }
    }
    label(p, QRectF(28, 369, 205, 24), directionLabel, 16, muted);
    label(p, QRectF(28, 393, 205, 46), f.directionDegrees ? bearing(*f.directionDegrees) + QChar(0x00b0) : unavailable, 33, cyan);
    label(p, QRectF(28, 445, 205, 24), f.groundSpeedKnots
        ? QStringLiteral("GS %1 KT").arg(number(*f.groundSpeedKnots)) : QStringLiteral("GS N/A"), 18);
    label(p, QRectF(524, 369, 215, 24), QStringLiteral("VERT SPEED"), 16, muted);
    const QString vsi = f.verticalSpeedFeetPerMinute
        ? (*f.verticalSpeedFeetPerMinute > 0 ? QStringLiteral("+") : QString()) + number(*f.verticalSpeedFeetPerMinute)
        : unavailable;
    label(p, QRectF(524, 393, 215, 46), vsi, 30, cyan);
    label(p, QRectF(524, 445, 215, 24), QStringLiteral("FT/MIN"), 17, muted);
}
}

void drawReportedNavigationModes(QPainter& p, const QRectF& viewport, const QStringList& modes)
{
    if (viewport.isEmpty())
        return;

    QStringList verticalModes;
    QStringList lateralModes;
    QStringList statusModes;
    for (const QString& reportedMode : modes)
    {
        QString mode = reportedMode.trimmed().toUpper();
        if (mode == QStringLiteral("AUTOPILOT"))
            mode = QStringLiteral("AP");
        else if (mode == QStringLiteral("ALTHOLD"))
            mode = QStringLiteral("ALT HOLD");
        else if (mode == QStringLiteral("APPROACH"))
            mode = QStringLiteral("APP");
        QStringList& group = mode == QStringLiteral("VNAV") || mode == QStringLiteral("ALT HOLD")
            ? verticalModes : mode == QStringLiteral("LNAV") ? lateralModes : statusModes;
        if (!mode.isEmpty() && !group.contains(mode))
            group.append(mode);
    }
    p.save();
    p.translate(viewport.topLeft());
    const qreal scale = viewport.height() / 22;
    p.scale(scale, scale);
    const qreal width = viewport.width() / scale;
    const QRectF modeStrip(0, 0, width, 22);
    QFont font = p.font();
    font.setPixelSize(11);
    p.setFont(font);
    p.setPen(QPen(QColor("#344955"), 1));
    p.setBrush(QColor("#131f28"));
    p.drawRoundedRect(modeStrip, 2, 2);
    if (verticalModes.isEmpty() && lateralModes.isEmpty() && statusModes.isEmpty())
    {
        p.setPen(QColor("#9bafbb"));
        p.drawText(modeStrip, Qt::AlignCenter, QStringLiteral("NO NAV MODES REPORTED"));
    }
    else
    {
        const qreal lateralStart = width * (112.0 / 310.0);
        const qreal statusStart = width * (192.0 / 310.0);
        for (const qreal divider : {lateralStart, statusStart})
            p.drawLine(QPointF(divider, 2), QPointF(divider, 20));

        const auto drawModeColumn = [&](const QRectF& rect, const QStringList& group, const QColor& ink) {
            const QString text = group.join(QLatin1Char(' '));
            QFont modeFont = font;
            if (QFontMetrics(modeFont).horizontalAdvance(text) > rect.width())
                modeFont.setPixelSize(9);
            p.setFont(modeFont);
            p.setPen(ink);
            p.drawText(rect, Qt::AlignCenter,
                       QFontMetrics(modeFont).elidedText(text, Qt::ElideRight, rect.width()));
        };
        const QColor activeMode("#8ee8ad");
        drawModeColumn(QRectF(3, 0, lateralStart - 6, 22), verticalModes, activeMode);
        drawModeColumn(QRectF(lateralStart + 3, 0, statusStart - lateralStart - 6, 22), lateralModes, activeMode);
        drawModeColumn(QRectF(statusStart + 3, 0, width - statusStart - 6, 22), statusModes, QColor(232, 240, 245));
    }
    p.restore();
}

bool GlassPfdTelemetry::operator==(const GlassPfdTelemetry& other) const
{
    return std::tie(pitchDegrees, bankDegrees, speedKnots, usesGroundSpeed, altitudeFeet, directionDegrees,
                    direction, groundSpeedKnots, verticalSpeedFeetPerMinute, mach, reportedNavigationModes)
        == std::tie(other.pitchDegrees, other.bankDegrees, other.speedKnots, other.usesGroundSpeed,
                    other.altitudeFeet, other.directionDegrees, other.direction, other.groundSpeedKnots,
                    other.verticalSpeedFeetPerMinute, other.mach, other.reportedNavigationModes);
}

void GlassPfdRenderer::render(QPainter& painter, const QRectF& viewport, GlassPfdTelemetry telemetry, Style style)
{
    if (viewport.isEmpty())
        return;
    const auto quantize = [](std::optional<double>& value, double precision) {
        if (value && std::isfinite(*value))
            *value = std::round(*value * precision) / precision;
        else
            value.reset();
    };
    if (telemetry.mach && *telemetry.mach <= 0)
        telemetry.mach.reset();
    quantize(telemetry.mach, style == Style::Airbus || style == Style::Boeing ? 1000 : 100);
    quantize(telemetry.pitchDegrees, 10);
    quantize(telemetry.bankDegrees, 10);
    quantize(telemetry.speedKnots, 10);
    quantize(telemetry.altitudeFeet, 1);
    quantize(telemetry.directionDegrees, 1);
    quantize(telemetry.groundSpeedKnots, 1);
    quantize(telemetry.verticalSpeedFeetPerMinute, 1);
    if (telemetry.directionDegrees)
        *telemetry.directionDegrees = std::fmod(std::remainder(*telemetry.directionDegrees, 360.0) + 360.0, 360.0);
    if (telemetry.speedKnots && *telemetry.speedKnots < 0)
        telemetry.speedKnots.reset();
    if (telemetry.groundSpeedKnots && *telemetry.groundSpeedKnots < 0)
        telemetry.groundSpeedKnots.reset();

    if (_frame.isNull())
        _frame = QImage(designWidth, designHeight, QImage::Format_RGB32);
    if (_frame.isNull())
        return;
    constexpr qint64 refreshIntervalNs = (1'000'000'000LL + 30 - 1) / 30;
    const bool compact = style == Style::Boeing && viewport.width() < 240;
    if (!_refresh.isValid() || style != _style
        || ((compact != _compact || !(telemetry == _previous)) && _refresh.nsecsElapsed() >= refreshIntervalNs))
    {
        _frame.fill(background);
        QPainter buffer(&_frame);
        buffer.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        primary(buffer, telemetry, appearanceFor(style), compact);
        _compact = compact;
        _previous = telemetry;
        _style = style;
        _refresh.start();
    }

    QSizeF size(designWidth, designHeight);
    size.scale(viewport.size(), Qt::KeepAspectRatio);
    QRectF target(QPointF(), size);
    target.moveCenter(viewport.center());
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, _frame);
    painter.restore();
}
}
