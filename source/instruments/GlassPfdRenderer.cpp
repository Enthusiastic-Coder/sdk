#include <jibbs/instruments/GlassPfdRenderer.h>

#include <QFontDatabase>
#include <QPainter>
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
const QColor amber(255, 193, 91);

struct Appearance
{
    enum class Bezel { Rounded, Rectangular, Recessed };
    enum class Symbol { Wings, Diamond };
    enum class Airliner { None, Boeing, Embraer };
    QString title;
    QColor sky;
    QColor earth;
    Bezel bezel = Bezel::Rounded;
    qreal speedTickSpacing = 30;
    qreal speedTickKnots = 10;
    Symbol symbol = Symbol::Wings;
    Airliner airliner = Airliner::None;

    bool isAirliner() const { return airliner != Airliner::None; }
    bool isEmbraer() const { return airliner == Airliner::Embraer; }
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
    switch (style)
    {
    case GlassPfdRenderer::Style::SR22: return sr22;
    case GlassPfdRenderer::Style::C172G1000: return c172;
    case GlassPfdRenderer::Style::AW139: return aw139;
    case GlassPfdRenderer::Style::Boeing: return boeing;
    case GlassPfdRenderer::Style::Embraer: return embraer;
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

void attitude(QPainter& p, const QRectF& rect, double pitchDegrees, double bankDegrees, const Appearance& appearance)
{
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
            label(p, QRectF(-83, y - 11, 40, 22), QString::number(std::abs(pitch)), 15);
            label(p, QRectF(43, y - 11, 40, 22), QString::number(std::abs(pitch)), 15);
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
    const QPointF pointer = polar(-std::remainder(bankDegrees, 360.0), radius - 15);
    p.setPen(Qt::NoPen);
    p.setBrush(white);
    p.drawPolygon(QPolygonF{pointer, polar(-bankDegrees - 3, radius - 27),
                            polar(-bankDegrees + 3, radius - 27)});
    const bool diamond = appearance.symbol == Appearance::Symbol::Diamond;
    const auto wings = [&p, diamond] {
        for (const int side : {-1, 1})
        {
            const QPointF points[] = {{side * (diamond ? 79.0 : 92.0), 0}, {side * 28.0, 0},
                                      {side * 28.0, diamond ? 8.0 : 13.0}};
            p.drawPolyline(points, 3);
        }
    };
    p.setPen(QPen(QColor(12, 19, 24), 7, Qt::SolidLine, Qt::RoundCap));
    wings();
    p.setPen(QPen(diamond ? QColor(149, 239, 189) : amber, 3, Qt::SolidLine, Qt::RoundCap));
    wings();
    if (diamond)
    {
        const QPointF center[] = {{-7, 0}, {0, -5}, {7, 0}, {0, 5}};
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(center, 4);
    }
    else
        p.drawEllipse(QPointF(), 3, 3);
    p.restore();
}

void tape(QPainter& p, const QRectF& rect, double value, bool speed, const Appearance& appearance)
{
    p.save();
    p.setClipRect(rect, Qt::IntersectClip);
    const bool recessed = appearance.bezel == Appearance::Bezel::Recessed;
    const bool rectangular = appearance.bezel == Appearance::Bezel::Rectangular;
    p.fillRect(rect, recessed ? QColor(30, 48, 54) : rectangular ? QColor(41, 47, 53) : QColor(23, 38, 46));
    const double step = speed ? appearance.speedTickKnots : 100;
    const double cy = rect.center().y();
    const double spacing = speed ? appearance.speedTickSpacing : 30;
    const double base = std::floor(value / step) * step;
    const int tickCount = std::max(6, qCeil(rect.height() / (2 * spacing)) + 1);
    for (int i = -tickCount; i <= tickCount; ++i)
    {
        const double mark = base + i * step;
        if (speed && mark < 0) continue;
        const double y = cy - (mark - value) * spacing / step;
        const double x = speed ? rect.right() : rect.left();
        p.setPen(QPen(muted, 1.5));
        const bool major = appearance.isAirliner()
            ? std::fmod(mark, speed ? 20.0 : 200.0) == 0
            : !speed || step >= 10 || std::fmod(mark, 10.0) == 0;
        const int tickLength = major ? 10 : 5;
        p.drawLine(QPointF(x, y), QPointF(x + (speed ? -tickLength : tickLength), y));
        if (major)
            label(p, QRectF(rect.x() + (speed ? 0 : 9), y - 12, rect.width() - 9, 24),
                  number(mark), appearance.isEmbraer() ? 20 : speed ? 19 : 18);
    }
    const QRectF readout(rect.x() + 2, cy - 23, rect.width() - 4, 46);
    p.setPen(QPen((rectangular || appearance.airliner == Appearance::Airliner::Boeing) ? white : cyan, 2));
    p.setBrush(background);
    if (recessed)
    {
        const qreal left = readout.left() + (speed ? 0 : 9);
        const qreal right = readout.right() - (speed ? 9 : 0);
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

// Boeing-inspired geometry; all indications use the same tracked telemetry.
void airlinerPrimary(QPainter& p, const GlassPfdTelemetry& f, const Appearance& appearance)
{
    const bool embraer = appearance.isEmbraer();
    const QColor& sourceColour = embraer ? cyan : white;
    QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    font.setStretch(embraer ? 100 : 90);
    p.setFont(font);
    frame(p, QRectF(10, 10, 750, 492), appearance);
    const QRectF horizon(204, 48, 338, 338);
    const QRectF speed(91, 48, 106, 338), altitude(549, 48, 113, 338);
    const QString na = QStringLiteral("N/A");
    Appearance a = appearance;
    if (!embraer)
    {
        a.sky = QColor(35, 103, 166);
        a.earth = QColor(118, 76, 43);
        a.bezel = Appearance::Bezel::Recessed; // pointed tape windows
    }
    label(p, QRectF(204, 19, 338, 25), QStringLiteral("ESTIMATED ATTITUDE"), embraer ? 19 : 15, embraer ? white : muted);
    label(p, QRectF(91, 19, 106, 25), f.usesGroundSpeed ? QStringLiteral("GS KT") : QStringLiteral("IAS KT"), embraer ? 20 : 16, sourceColour);
    label(p, QRectF(549, 19, 113, 25), QStringLiteral("ALT FT"), embraer ? 20 : 16, sourceColour);
    if (f.pitchDegrees && f.bankDegrees)
        attitude(p, horizon, *f.pitchDegrees, *f.bankDegrees, a);
    else label(p, horizon, QStringLiteral("ATT N/A"), 24, amber);
    if (f.speedKnots) tape(p, speed, *f.speedKnots, true, a);
    else label(p, speed, na, 20, amber);
    if (f.altitudeFeet) tape(p, altitude, *f.altitudeFeet, false, a);
    else label(p, altitude, na, 20, amber);

    const QRectF vs(669, 48, 69, 338);
    const auto yFor = [&vs](double rate) {
        const double m = std::abs(rate);
        const double d = m <= 2000 ? m * 0.055 : 110 + std::min(m - 2000, 4000.0) * 0.012;
        return vs.center().y() - std::copysign(d, rate);
    };
    const QColor vsBackground = embraer ? QColor(23, 41, 50) : QColor(32, 39, 44);
    p.fillRect(vs, vsBackground);
    if (f.verticalSpeedFeetPerMinute)
    {
        const double y = yFor(*f.verticalSpeedFeetPerMinute);
        if (embraer)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(cyan);
            p.drawPolygon(QPolygonF{QPointF(709, y), QPointF(729, y - 7), QPointF(729, y + 7)});
        }
        else
        {
            p.setPen(QPen(white, 2.5));
            p.drawLine(QPointF(735, vs.center().y()), QPointF(671, y));
        }
    }
    for (int rate : {-6000, -2000, -1000, 0, 1000, 2000, 6000})
    {
        const double y = yFor(rate);
        p.setPen(QPen(white, 1.5));
        p.drawLine(QPointF(671, y), QPointF(680, y));
        const QRectF tickLabel(682, y - 9, 24, 18);
        p.fillRect(tickLabel, vsBackground);
        label(p, tickLabel, QString::number(std::abs(rate)/1000), 14);
    }
    if (f.verticalSpeedFeetPerMinute)
    {
        const double rate = *f.verticalSpeedFeetPerMinute;
        label(p, QRectF(550, 394, 188, 25), (rate > 0 ? QStringLiteral("+") : QString()) + number(rate) + QStringLiteral(" FPM"), 17);
    }
    else label(p, QRectF(550, 394, 188, 25), QStringLiteral("VS N/A"), 17, amber);
    label(p, QRectF(669, 19, 69, 25), QStringLiteral("VS"), embraer ? 20 : 15, sourceColour);

    // Partial compass rose: no selected-heading bug or invented guidance.
    const QRectF arcBox(204, 391, 338, 101);
    QString source = QStringLiteral("HDG");
    if (f.directionDegrees)
    {
        const double heading = *f.directionDegrees;
        if (f.direction == GlassPfdTelemetry::Direction::TrueHeading) source = QStringLiteral("HDG TRUE");
        else if (f.direction == GlassPfdTelemetry::Direction::MagneticHeading) source = QStringLiteral("HDG MAG");
        else source = QStringLiteral("TRACK");
        p.save();
        p.setClipRect(arcBox, Qt::IntersectClip);
        const QPointF c(373, 573);
        constexpr double r = 151;
        p.setPen(QPen(white, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(c.x()-r,c.y()-r,2*r,2*r), 45*16, 90*16);
        for (int b = 0; b < 360; b += 5)
        {
            const double rel = std::remainder(b-heading, 360.0);
            if (std::abs(rel) > 45) continue;
            p.setPen(QPen(white, 1.5));
            p.drawLine(c+polar(rel,r), c+polar(rel,r-(b%10==0?10:5)));
            if (b%10==0)
            {
                const QPointF pt = c+polar(rel,r-23);
                label(p, QRectF(pt.x()-15,pt.y()-9,30,18), QString::number(b/10), 15);
            }
        }
        p.setPen(QPen(white, 2));
        p.drawLine(QPointF(373, 414), QPointF(373, 425));
        p.restore();
    }
    label(p, QRectF(204, 389, 338, 25), source + QStringLiteral(" ") + (f.directionDegrees ? bearing(*f.directionDegrees) + QChar(0x00b0) : na),
          embraer ? 23 : 19, sourceColour);
    if (f.mach || !embraer)
        label(p, QRectF(25, 410, 174, 26), f.mach ? QStringLiteral("MACH %1").arg(*f.mach,0,'f',2) : QStringLiteral("MACH N/A"), embraer ? 22 : 18);
    label(p, QRectF(25, 441, 174, 26), f.groundSpeedKnots ? QStringLiteral("GS %1 KT").arg(number(*f.groundSpeedKnots)) : QStringLiteral("GS N/A"), embraer ? 21 : 17);
}

void primary(QPainter& p, const GlassPfdTelemetry& f, const Appearance& appearance)
{
    if (appearance.isAirliner())
    {
        airlinerPrimary(p, f, appearance);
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

bool GlassPfdTelemetry::operator==(const GlassPfdTelemetry& other) const
{
    return std::tie(pitchDegrees, bankDegrees, speedKnots, usesGroundSpeed, altitudeFeet, directionDegrees,
                    direction, groundSpeedKnots, verticalSpeedFeetPerMinute, mach)
        == std::tie(other.pitchDegrees, other.bankDegrees, other.speedKnots, other.usesGroundSpeed,
                    other.altitudeFeet, other.directionDegrees, other.direction, other.groundSpeedKnots,
                    other.verticalSpeedFeetPerMinute, other.mach);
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
    quantize(telemetry.mach, 100);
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
    if (!_refresh.isValid() || style != _style
        || (!(telemetry == _previous) && _refresh.nsecsElapsed() >= refreshIntervalNs))
    {
        _frame.fill(background);
        QPainter buffer(&_frame);
        buffer.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        primary(buffer, telemetry, appearanceFor(style));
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
