// File: src/UI/StudioIcons.cpp
#include "StudioIcons.hpp"

#include <QByteArray>
#include <QPainter>
#include <QSvgRenderer>

namespace SpaceEngine::UI {

namespace {

QString IconSvgBody(IconKind kind) {
    switch (kind) {
        case IconKind::Select:
            return R"(<path d="M4 3l10 7.2-4.6.9 2.3 4.8-1.8.8-2.3-4.8L4 15.2V3z"/>)";
        case IconKind::Move:
            return R"(<path d="M10 2v16M2 10h16M10 2l-2.5 2.5M10 2l2.5 2.5M10 18l-2.5-2.5M10 18l2.5-2.5M2 10l2.5-2.5M2 10l2.5 2.5M18 10l-2.5-2.5M18 10l-2.5 2.5"/>)";
        case IconKind::Scale:
            return R"(<rect x="3" y="11" width="6" height="6"/><rect x="11" y="3" width="6" height="6"/><path d="M9 11l2-2"/>)";
        case IconKind::Rotate:
            return R"(<path d="M16 10a6 6 0 1 1-1.7-4.2"/><path d="M16 3.5v3.3h-3.3"/>)";
        case IconKind::Snap:
            return R"(<path d="M5 4v6a5 5 0 0 0 10 0V4"/><path d="M5 7h3M12 7h3"/>)";
        case IconKind::Cube:
            return R"(<path d="M10 2.5L17 6.3v7.4L10 17.5 3 13.7V6.3L10 2.5z"/><path d="M10 10v7.5M10 10l7-3.7M10 10L3 6.3"/>)";
        case IconKind::Sphere:
            return R"(<circle cx="10" cy="10" r="7"/><ellipse cx="10" cy="10" rx="3.2" ry="7"/><path d="M3.4 10h13.2"/>)";
        case IconKind::Cylinder:
            return R"(<ellipse cx="10" cy="5.2" rx="5.8" ry="2.2"/><path d="M4.2 5.2v9.6c0 1.2 2.6 2.2 5.8 2.2s5.8-1 5.8-2.2V5.2"/>)";
        case IconKind::Wedge:
            return R"(<path d="M3.5 15.5h13V4.5L3.5 15.5z"/><path d="M16.5 4.5l-4 11"/>)";
        case IconKind::Play:
            return R"(<polygon points="6,4 16.5,10 6,16" fill="currentColor" stroke="none"/>)";
        case IconKind::Pause:
            return R"(<rect x="5.5" y="4" width="3" height="12" fill="currentColor" stroke="none"/><rect x="11.5" y="4" width="3" height="12" fill="currentColor" stroke="none"/>)";
        case IconKind::Stop:
            return R"(<rect x="5" y="5" width="10" height="10" fill="currentColor" stroke="none"/>)";
        case IconKind::Hub:
            return R"(<rect x="3" y="3" width="5.5" height="5.5"/><rect x="11.5" y="3" width="5.5" height="5.5"/><rect x="3" y="11.5" width="5.5" height="5.5"/><rect x="11.5" y="11.5" width="5.5" height="5.5"/>)";
        case IconKind::Save:
            return R"(<path d="M4 3h9l3 3v11H4V3z"/><path d="M7 3v5h6V3M7 17v-5h6v5"/>)";
        case IconKind::Camera:
            return R"(<rect x="2.5" y="5.5" width="10.5" height="9"/><polygon points="13,8.5 17.5,6 17.5,14 13,11.5"/>)";
        case IconKind::Grid:
            return R"(<path d="M3 7.5h14M3 12.5h14M7.5 3v14M12.5 3v14"/><rect x="3" y="3" width="14" height="14"/>)";
        case IconKind::SafeZone:
            return R"(<rect x="2.5" y="4" width="15" height="12"/><rect x="5.5" y="6.8" width="9" height="6.4" stroke-dasharray="2 1.5"/>)";
        case IconKind::Orientation:
            return R"(<rect x="4" y="2.5" width="7" height="12.5"/><path d="M13 10h4.5v7H9v-2"/>)";
        case IconKind::Hotkeys:
            return R"(<rect x="2.5" y="5" width="15" height="10"/><path d="M5.5 8.5h1.5M9.2 8.5h1.5M13 8.5h1.5M6.5 12h7"/>)";
        case IconKind::Git:
            return R"(<circle cx="6" cy="5" r="2"/><circle cx="6" cy="15" r="2"/><circle cx="14.5" cy="9" r="2"/><path d="M6 7v6M8 5.5c3.5 0 6.5 1 6.5 1.5"/>)";
        case IconKind::Search:
            return R"(<circle cx="9" cy="9" r="5.5"/><path d="M13.2 13.2L17 17"/>)";
        case IconKind::Folder:
            return R"(<path d="M2.5 5.5h5l1.8 2h8.2v8.5h-15V5.5z"/>)";
        case IconKind::Plus:
            return R"(<path d="M10 4v12M4 10h12"/>)";
        case IconKind::Trash:
            return R"(<path d="M4 6h12M7.5 6V4h5v2M6 6l.8 10.5h6.4L14 6"/>)";
        case IconKind::Settings:
            return R"(<circle cx="10" cy="10" r="3"/><path d="M10 2.5v2.2M10 15.3v2.2M2.5 10h2.2M15.3 10h2.2M4.7 4.7l1.6 1.6M13.7 13.7l1.6 1.6M15.3 4.7l-1.6 1.6M6.3 13.7l-1.6 1.6"/>)";
        case IconKind::Projects:
            return R"(<path d="M3 4.5h14v11H3z"/><path d="M3 8h14M7.5 8v7.5"/>)";
        case IconKind::Templates:
            return R"(<rect x="3" y="3" width="6" height="6"/><rect x="11" y="3" width="6" height="6"/><rect x="3" y="11" width="14" height="6"/>)";
        case IconKind::Workspace:
            return R"(<circle cx="10" cy="10" r="6.8"/><path d="M3.4 10h13.2M10 3.2c2.2 2.1 2.2 11.5 0 13.6M10 3.2c-2.2 2.1-2.2 11.5 0 13.6"/>)";
        case IconKind::Part:
            return R"(<path d="M10 3.2L16.2 6.6v6.8L10 16.8 3.8 13.4V6.6L10 3.2z"/><path d="M10 10v6.8M10 10l6.2-3.4M10 10L3.8 6.6"/>)";
        case IconKind::Lighting:
            return R"(<circle cx="10" cy="10" r="3.4"/><path d="M10 2.8v2.2M10 15v2.2M2.8 10H5M15 10h2.2M4.9 4.9l1.6 1.6M13.5 13.5l1.6 1.6M15.1 4.9l-1.6 1.6M6.5 13.5l-1.6 1.6"/>)";
        case IconKind::Storage:
            return R"(<rect x="3.5" y="4" width="13" height="4"/><rect x="3.5" y="10" width="13" height="6"/><path d="M7 13h6"/>)";
        case IconKind::Players:
            return R"(<circle cx="8" cy="7" r="2.7"/><path d="M3.2 16c.5-2.8 2.4-4.2 4.8-4.2s4.3 1.4 4.8 4.2"/><circle cx="14" cy="8.2" r="2"/><path d="M13.5 12.2c1.8.3 3 1.5 3.4 3.8"/>)";
        case IconKind::Duplicate:
            return R"(<rect x="6.5" y="6.5" width="10" height="10"/><path d="M13.5 6.5V3.5h-10v10h3"/>)";
        case IconKind::Export:
            return R"(<path d="M10 13V3.5M10 3.5L6.5 7M10 3.5L13.5 7"/><path d="M3.5 12.5v4h13v-4"/>)";
        case IconKind::Check:
            return R"(<path d="M4 10.5l4 4 8-8.5"/>)";
        case IconKind::Warning:
            return R"(<path d="M10 3.2L17.2 16H2.8L10 3.2z"/><path d="M10 8v4M10 14h.01"/>)";
        case IconKind::Refresh:
            return R"(<path d="M16 10a6 6 0 1 1-1.6-4.1"/><path d="M16 3.5v3.2h-3.2"/>)";
        case IconKind::Volume:
            return R"(<polygon points="3.5,7.5 7,7.5 11,4.5 11,15.5 7,12.5 3.5,12.5"/><path d="M13.5 7.2a3.6 3.6 0 0 1 0 5.6M15.8 5.2a6.4 6.4 0 0 1 0 9.6"/>)";
        case IconKind::VolumeMute:
            return R"(<polygon points="3.5,7.5 7,7.5 11,4.5 11,15.5 7,12.5 3.5,12.5"/><path d="M13.5 7.5l4 5M17.5 7.5l-4 5"/>)";
        case IconKind::Audio:
            return R"(<path d="M3.5 10v0M6.5 7v6M9.5 4.5v11M12.5 6.5v7M15.5 8.5v3"/>)";
        case IconKind::Code:
            return R"(<path d="M7.2 6L3.2 10l4 4M12.8 6l4 4-4 4M11 4.5l-2 11"/>)";
    }
    return {};
}

QPixmap RenderSvgToPixmap(const QString& svgXml, const QSize& logicalSize, qreal dpr) {
    const int pw = qMax(1, qRound(logicalSize.width() * dpr));
    const int ph = qMax(1, qRound(logicalSize.height() * dpr));
    QPixmap pm(pw, ph);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QSvgRenderer renderer(svgXml.toUtf8());
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&p, QRectF(0, 0, logicalSize.width(), logicalSize.height()));
    return pm;
}

} // namespace

QIcon StudioIcons::Get(IconKind kind, const QColor& color, int logicalSize) {
    const QString hex = color.name(QColor::HexRgb);
    QString body = IconSvgBody(kind);
    body.replace("currentColor", hex);

    const QString svg = QStringLiteral(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20" fill="none" stroke="%1" stroke-width="1.5" stroke-linecap="square" stroke-linejoin="miter">%2</svg>)"
    ).arg(hex, body);

    QIcon icon;
    icon.addPixmap(RenderSvgToPixmap(svg, QSize(logicalSize, logicalSize), 1.0));
    icon.addPixmap(RenderSvgToPixmap(svg, QSize(logicalSize, logicalSize), 2.0));
    return icon;
}

QPixmap StudioIcons::RenderTemplateSketch(SEProjectTemplate tpl, const QSize& logicalSize, qreal dpr) {
    QString content;
    switch (tpl) {
        case SE_TEMPLATE_3D_PC:
            content = R"(
                <rect x="0" y="0" width="240" height="135" fill="#070707"/>
                <g stroke="#1C1C1C" stroke-width="1">
                    <line x1="20" y1="110" x2="220" y2="110"/>
                    <line x1="42" y1="92" x2="198" y2="92"/>
                    <line x1="65" y1="76" x2="175" y2="76"/>
                    <line x1="120" y1="76" x2="120" y2="122"/>
                    <line x1="92" y1="76" x2="55" y2="122"/>
                    <line x1="148" y1="76" x2="185" y2="122"/>
                </g>
                <polygon points="120,88 158,104 128,112 96,98" fill="#131313"/>
                <g stroke="#CFCFCF" stroke-width="1.3" fill="#0C0C0C">
                    <polygon points="120,34 152,50 120,66 88,50"/>
                    <polygon points="88,50 120,66 120,98 88,82" fill="#090909"/>
                    <polygon points="152,50 120,66 120,98 152,82" fill="#111111"/>
                </g>
                <line x1="120" y1="66" x2="146" y2="66" stroke="#C94A4A" stroke-width="1.4"/>
                <line x1="120" y1="66" x2="120" y2="38" stroke="#4FA368" stroke-width="1.4"/>
                <line x1="120" y1="66" x2="100" y2="78" stroke="#4A82C9" stroke-width="1.4"/>
            )";
            break;

        case SE_TEMPLATE_3D_MOBILE:
            content = R"(
                <rect x="0" y="0" width="240" height="135" fill="#070707"/>
                <rect x="86" y="10" width="68" height="115" rx="4" fill="#0B0B0B" stroke="#3A3A3A" stroke-width="1.3"/>
                <rect x="92" y="16" width="56" height="103" fill="none" stroke="#222222" stroke-width="1" stroke-dasharray="3 2"/>
                <rect x="108" y="15" width="24" height="4" rx="2" fill="#2A2A2A"/>
                <line x1="106" y1="118" x2="134" y2="118" stroke="#555555" stroke-width="1.6"/>
                <g stroke="#D4D4D4" stroke-width="1.2" fill="#101010">
                    <polygon points="120,44 138,53 120,62 102,53"/>
                    <polygon points="102,53 120,62 120,82 102,73" fill="#0A0A0A"/>
                    <polygon points="138,53 120,62 120,82 138,73" fill="#141414"/>
                </g>
            )";
            break;

        case SE_TEMPLATE_2D_GAME:
            content = R"(
                <rect x="0" y="0" width="240" height="135" fill="#070707"/>
                <g stroke="#171717" stroke-width="1">
                    <line x1="20" y1="30" x2="220" y2="30"/>
                    <line x1="20" y1="55" x2="220" y2="55"/>
                    <line x1="20" y1="80" x2="220" y2="80"/>
                    <line x1="20" y1="105" x2="220" y2="105"/>
                    <line x1="45" y1="15" x2="45" y2="120"/>
                    <line x1="82" y1="15" x2="82" y2="120"/>
                    <line x1="120" y1="15" x2="120" y2="120"/>
                    <line x1="158" y1="15" x2="158" y2="120"/>
                    <line x1="195" y1="15" x2="195" y2="120"/>
                </g>
                <rect x="28" y="102" width="184" height="10" fill="#161616" stroke="#363636" stroke-width="1.1"/>
                <rect x="46" y="74" width="52" height="8" fill="#181818" stroke="#4A4A4A" stroke-width="1.1"/>
                <rect x="142" y="56" width="52" height="8" fill="#181818" stroke="#4A4A4A" stroke-width="1.1"/>
                <rect x="111" y="76" width="18" height="24" fill="#1E1E1E" stroke="#E6E6E6" stroke-width="1.3"/>
                <circle cx="168" cy="42" r="7" fill="#101A13" stroke="#4FA368" stroke-width="1.3"/>
                <line x1="28" y1="22" x2="54" y2="22" stroke="#C94A4A" stroke-width="1.4"/>
                <line x1="28" y1="22" x2="28" y2="46" stroke="#4FA368" stroke-width="1.4"/>
            )";
            break;

        case SE_TEMPLATE_VIDEO_SIM:
            content = R"(
                <rect x="0" y="0" width="240" height="135" fill="#070707"/>
                <rect x="20" y="16" width="200" height="94" fill="#0A0A0A" stroke="#363636" stroke-width="1.2"/>
                <rect x="34" y="24" width="172" height="78" fill="none" stroke="#232323" stroke-width="1" stroke-dasharray="4 2"/>
                <rect x="52" y="84" width="136" height="12" fill="none" stroke="#2D2D2D" stroke-width="1"/>
                <polygon points="48,78 90,78 90,56" fill="#151515" stroke="#686868" stroke-width="1.1"/>
                <rect x="112" y="58" width="22" height="20" fill="#181818" stroke="#D8D8D8" stroke-width="1.2"/>
                <circle cx="158" cy="52" r="11" fill="#121212" stroke="#888888" stroke-width="1.2"/>
                <line x1="20" y1="122" x2="220" y2="122" stroke="#2A2A2A" stroke-width="1.4"/>
                <line x1="94" y1="116" x2="94" y2="128" stroke="#E6E6E6" stroke-width="1.5"/>
            )";
            break;

        case SE_TEMPLATE_SHOWCASE:
            content = R"(
                <rect x="0" y="0" width="240" height="135" fill="#070707"/>
                <ellipse cx="120" cy="96" rx="76" ry="20" fill="none" stroke="#222222" stroke-width="1" stroke-dasharray="3 3"/>
                <ellipse cx="120" cy="96" rx="46" ry="12" fill="#111111" stroke="#383838" stroke-width="1.2"/>
                <g stroke="#E0E0E0" stroke-width="1.3" fill="#0F0F0F">
                    <polygon points="120,38 148,52 120,66 92,52"/>
                    <polygon points="92,52 120,66 120,94 92,80" fill="#0B0B0B"/>
                    <polygon points="148,52 120,66 120,94 148,80" fill="#161616"/>
                </g>
                <circle cx="120" cy="27" r="9" fill="#181818" stroke="#E6E6E6" stroke-width="1.2"/>
                <line x1="184" y1="22" x2="152" y2="44" stroke="#555555" stroke-width="1"/>
                <circle cx="187" cy="20" r="3" fill="#E6E6E6"/>
            )";
            break;

        case SE_TEMPLATE_WEB_ANIM:
            content = R"(
                <rect x="0" y="0" width="240" height="135" fill="#070707"/>
                <rect x="16" y="10" width="208" height="90" fill="#0A0A0A" stroke="#343434" stroke-width="1.2"/>
                <path d="M18 76 L58 54 L96 72 L148 48 L222 76 L222 98 L18 98 Z" fill="#111111" stroke="#262626" stroke-width="1"/>
                <circle cx="92" cy="48" r="8" fill="#161616" stroke="#E0E0E0" stroke-width="1.2"/>
                <path d="M92 56 L92 78 M92 62 L78 72 M92 62 L108 58 M92 78 L84 94 M92 78 L100 94" stroke="#E0E0E0" stroke-width="1.4"/>
                <circle cx="152" cy="52" r="7.5" fill="#161616" stroke="#A8A8A8" stroke-width="1.2"/>
                <path d="M152 60 L152 80 M152 66 L138 72 M152 66 L164 74 M152 80 L145 94 M152 80 L159 94" stroke="#A8A8A8" stroke-width="1.3"/>
                <rect x="52" y="84" width="136" height="10" fill="#050505" stroke="#2A2A2A" stroke-width="1"/>
                <line x1="68" y1="89" x2="172" y2="89" stroke="#CFCFCF" stroke-width="1.2"/>
                <rect x="16" y="108" width="208" height="18" fill="#0B0B0B" stroke="#222222" stroke-width="1"/>
                <polygon points="26,113 33,117 26,121" fill="#4FA368"/>
                <line x1="42" y1="117" x2="164" y2="117" stroke="#2A2A2A" stroke-width="1.6"/>
                <line x1="42" y1="117" x2="104" y2="117" stroke="#E6E6E6" stroke-width="1.6"/>
                <path d="M174 117v-3M178 119v-5M182 120v-7M186 118v-4M190 119v-5" stroke="#4FA368" stroke-width="1.2"/>
                <rect x="198" y="112" width="20" height="10" fill="#E6E6E6"/>
            )";
            break;
    }

    const QString svg = QStringLiteral(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 240 135">%1</svg>)"
    ).arg(content);
    return RenderSvgToPixmap(svg, logicalSize, dpr);
}

QString StudioIcons::TemplateDisplayName(SEProjectTemplate tpl) {
    switch (tpl) {
        case SE_TEMPLATE_3D_PC:     return QStringLiteral("3D Scene (PC)");
        case SE_TEMPLATE_3D_MOBILE: return QStringLiteral("3D Mobile");
        case SE_TEMPLATE_2D_GAME:   return QStringLiteral("2D Game");
        case SE_TEMPLATE_VIDEO_SIM: return QStringLiteral("2D / 2.5D Video & Sim");
        case SE_TEMPLATE_SHOWCASE:  return QStringLiteral("Scene Showcase / Cutaway");
        case SE_TEMPLATE_WEB_ANIM:  return QStringLiteral("2D/2.5D Web Animation Studio");
    }
    return QStringLiteral("3D Scene (PC)");
}

QString StudioIcons::TemplateShortBadge(SEProjectTemplate tpl) {
    switch (tpl) {
        case SE_TEMPLATE_3D_PC:     return QStringLiteral("3D PC");
        case SE_TEMPLATE_3D_MOBILE: return QStringLiteral("MOBILE");
        case SE_TEMPLATE_2D_GAME:   return QStringLiteral("2D");
        case SE_TEMPLATE_VIDEO_SIM: return QStringLiteral("VIDEO");
        case SE_TEMPLATE_SHOWCASE:  return QStringLiteral("SHOWCASE");
        case SE_TEMPLATE_WEB_ANIM:  return QStringLiteral("WEB ANIM");
    }
    return QStringLiteral("3D");
}

QString StudioIcons::TemplateDescription(SEProjectTemplate tpl) {
    switch (tpl) {
        case SE_TEMPLATE_3D_PC:
            return QStringLiteral("Перспективная камера, полная физика SAT, PCF 5x5 + ACES, полная иерархия.");
        case SE_TEMPLATE_3D_MOBILE:
            return QStringLiteral("Портрет/альбом, оверлей безопасных зон (вырез/жесты), облегчённый пресет PCF 3x3.");
        case SE_TEMPLATE_2D_GAME:
            return QStringLiteral("Ортографическая Z-камера, сортировка слоёв, тайловая сетка, 2D-гизмо.");
        case SE_TEMPLATE_VIDEO_SIM:
            return QStringLiteral("Диорама/разрез, форматы 16:9 / 9:16 / 1:1, рамки субтитров и экспорт FFmpeg.");
        case SE_TEMPLATE_SHOWCASE:
            return QStringLiteral("Презентационная сцена, пресеты орбиты и студийного света без игровой иерархии.");
        case SE_TEMPLATE_WEB_ANIM:
            return QStringLiteral("HTML/Canvas/SVG/WebGL вьюпорт, риги SpaceAnim SDK, озвучка + авто-липсинк, QA-сэмплер и экспорт MP4.");
    }
    return {};
}

} // namespace SpaceEngine::UI
