#pragma once

#include <QString>

#ifdef Q_OS_WIN
#  include <qt_windows.h>

// Block deletion and atomic replacement, optionally denying reads and writes as well.
class ReplacementBlocker final {
public:
    explicit ReplacementBlocker(const QString &path,
                                DWORD sharing = FILE_SHARE_READ | FILE_SHARE_WRITE)
        : m_handle(CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ, sharing,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {
    }

    ~ReplacementBlocker() {
        if (valid())
            CloseHandle(m_handle);
    }

    Q_DISABLE_COPY_MOVE(ReplacementBlocker)

    [[nodiscard]] bool valid() const {
        return m_handle != INVALID_HANDLE_VALUE;
    }

private:
    HANDLE m_handle;
};
#endif
