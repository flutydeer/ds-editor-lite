//
// Font Manager for loading and managing custom fonts
//

#include "FontManager.h"
#include <lite/Support/Log.h>

#include <QGuiApplication>
#include <QFile>
#include <QFontDatabase>

FontManager &FontManager::instance() {
    static FontManager instance;
    return instance;
}

FontManager::FontManager() {
    // Use the system default font family as fallback; Microsoft Yahei UI is
    // absent on non-Chinese systems and must not be hard-coded here.
    m_fallbackFontFamily = QGuiApplication::font().family();

    loadMusicFont();
}

void FontManager::loadMusicFont() {
    // Try to load the Sarasa-UI-Music-Regular font from Qt resources
    const QString fontPath = ":/fonts/Sarasa-UI-Music-Regular.ttf";

    if (!QFile::exists(fontPath)) {
        qWarning() << "FontManager: Music font file not found in resources at" << fontPath;
        qWarning() << "FontManager: Falling back to default font:" << m_fallbackFontFamily;
        return;
    }

    const int fontId = QFontDatabase::addApplicationFont(fontPath);

    if (fontId == -1) {
        qWarning() << "FontManager: Failed to load music font from" << fontPath;
        qWarning() << "FontManager: Falling back to default font:" << m_fallbackFontFamily;
        return;
    }

    const QStringList fontFamilies = QFontDatabase::applicationFontFamilies(fontId);

    if (fontFamilies.isEmpty()) {
        qWarning() << "FontManager: No font families found in" << fontPath;
        qWarning() << "FontManager: Falling back to default font:" << m_fallbackFontFamily;
        return;
    }

    m_musicFontFamily = fontFamilies.first();
    qInfo() << "FontManager: Successfully loaded music font:" << m_musicFontFamily;
}

void FontManager::applyInterfaceFont(const QString &family) {
    const auto trimmedFamily = family.trimmed();
    QFont font = trimmedFamily.isEmpty() ? QFont(m_fallbackFontFamily) : QFont(trimmedFamily);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setPixelSize(13);
    QGuiApplication::setFont(font);
}

QFont FontManager::musicUIFont(int pixelSize) const {
    QFont font;
    font.setFamily(m_musicFontFamily.isEmpty() ? m_fallbackFontFamily : m_musicFontFamily);
    font.setPixelSize(pixelSize);
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}
