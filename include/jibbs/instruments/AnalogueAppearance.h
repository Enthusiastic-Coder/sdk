#pragma once

#include <QColor>
#include <QBrush>
#include <QFont>

namespace jibbs
{
enum class AnalogueStyle { Classic, Executive, Military, Modern };

struct AnalogueAppearance
{
    enum class Finish { Solid, Satin, Matte, Textured };
    QColor panel = QColor("#171d21");
    QColor panelEdge = QColor("#48545b");
    Finish finish = Finish::Solid;
    QColor housing = QColor("#28292c");
    QColor dial = QColor("#080a0b");
    QColor bezelHighlight = QColor("#8d918f");
    QColor bezelMid = QColor("#505354");
    QColor bezelShadow = QColor("#1c1d20");
    QColor ink = QColor("#f5f5ee");
    QColor reference = QColor("#ffd45e");
    QColor needle = QColor("#f5f5ee");
    QColor cap = QColor("#f5f5ee");
    qreal housingRadius = 25;
    qreal bezelRadius = 119;
    qreal rimWidth = 3;
    qreal tickWidth = 1.8;
    qreal needleWidth = 1;
    qreal needleShoulder = 12;
    qreal needleTail = 12;
    qreal capRadius = 5;
    QFont::Weight weight = QFont::Normal;

    QColor markingColor(bool night, AnalogueStyle style) const
    {
        return !night ? ink : style == AnalogueStyle::Classic ? QColor("#d0d2cf") : ink.darker(117);
    }
};

inline const AnalogueAppearance& analogueAppearance(AnalogueStyle style)
{
    using Finish = AnalogueAppearance::Finish;
    static const AnalogueAppearance classic;
    static const AnalogueAppearance executive{
        QColor("#303740"), QColor("#687480"), Finish::Satin,
        QColor("#353c44"), QColor("#0e151e"), QColor("#c4d3de"), QColor("#687783"), QColor("#323b44"),
        QColor("#eff7ff"), QColor("#c2e1f1"), QColor("#e0f2ff"), QColor("#94a9b8"),
        18, 117, 2, 1.5, 0.87, 24, 16, 6, QFont::Medium};
    static const AnalogueAppearance military{
        QColor("#373d2f"), QColor("#657056"), Finish::Matte,
        QColor("#3c4334"), QColor("#141911"), QColor("#717865"), QColor("#555e4b"), QColor("#333b2e"),
        QColor("#ecebd9"), QColor("#e9b94f"), QColor("#e5e8d0"), QColor("#3c4532"),
        10, 121, 4, 2.2, 1.18, 8, 8, 7, QFont::DemiBold};
    static const AnalogueAppearance modern{
        QColor("#272b34"), QColor("#637485"), Finish::Textured,
        QColor("#272c35"), QColor("#0a111a"), QColor("#d7e1e9"), QColor("#8b9aa6"), QColor("#505d69"),
        QColor("#edf7ff"), QColor("#a9e5ff"), QColor("#e7f5ff"), QColor("#647a89"),
        20, 106, 1.4, 1.45, 0.80, 29, 15, 4, QFont::Medium};
    switch (style)
    {
    case AnalogueStyle::Executive: return executive;
    case AnalogueStyle::Military: return military;
    case AnalogueStyle::Modern: return modern;
    case AnalogueStyle::Classic: return classic;
    }
    return classic;
}

inline QBrush analogueBezelBrush(AnalogueStyle style, bool night)
{
    const auto& palette = analogueAppearance(style);
    const bool classic = style == AnalogueStyle::Classic;
    const QColor top = !night ? palette.bezelHighlight
        : classic ? QColor("#555951") : palette.bezelHighlight.darker(151);
    const QColor mid = !night ? palette.bezelMid
        : classic ? QColor("#363837") : palette.bezelMid.darker(147);
    QLinearGradient bezel(0, -120, 0, 117);
    bezel.setColorAt(0.0, top);
    bezel.setColorAt(0.35, mid);
    bezel.setColorAt(1.0, palette.bezelShadow);
    if (style == AnalogueStyle::Executive)
    {
        bezel.setColorAt(0.19, mid.lighter(126));
        bezel.setColorAt(0.21, mid.lighter(141));
        bezel.setColorAt(0.24, mid.lighter(122));
    }
    return QBrush(bezel);
}
}
