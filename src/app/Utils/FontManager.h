//
// Font Manager for loading and managing custom fonts
//

#ifndef FONTMANAGER_H
#define FONTMANAGER_H

#include <QFont>
#include <QString>

class FontManager {
public:
    static FontManager &instance();

    // Apply a global interface font. Passing an empty family restores the
    // platform-default UI font. Hot-swappable at runtime (no restart).
    void applyInterfaceFont(const QString &family);

    // Get the music UI font (Sarasa-UI-Music-Regular) with fallback
    QFont musicUIFont(int pixelSize = 13) const;

private:
    FontManager();
    ~FontManager() = default;

    FontManager(const FontManager &) = delete;
    FontManager &operator=(const FontManager &) = delete;

    void loadMusicFont();

    QString m_musicFontFamily;
    QString m_fallbackFontFamily;
};

#endif // FONTMANAGER_H
