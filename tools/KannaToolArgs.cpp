// KannaHost and KannaUiShot, Windows only: the command line as Unicode. main()'s argv is in the system code page, which cannot
// hold every path (a plug-in in a folder with a Hangul name was not found that way); this reads the UTF-16
// command line and hands each argument back as UTF-8. Kept apart from the tools so that windows.h does not
// meet JUCE's names there.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

#pragma comment (lib, "shell32.lib")

std::vector<std::string> kannaToolArguments()
{
    std::vector<std::string> out;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW (GetCommandLineW(), &argc))
    {
        for (int i = 0; i < argc; ++i)
        {
            const int n = WideCharToMultiByte (CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
            std::string s ((size_t) (n > 0 ? n - 1 : 0), '\0');
            if (n > 1)
                WideCharToMultiByte (CP_UTF8, 0, argv[i], -1, &s[0], n, nullptr, nullptr);
            out.push_back (s);
        }
        LocalFree (argv);
    }
    return out;
}

// KannaUiShot: a file held open so that nobody else can open it, as a backup or a virus scanner may do for a moment.
void* kannaLockFile (const char* utf8Path)
{
    std::vector<wchar_t> path ((size_t) MultiByteToWideChar (CP_UTF8, 0, utf8Path, -1, nullptr, 0) + 1);
    MultiByteToWideChar (CP_UTF8, 0, utf8Path, -1, path.data(), (int) path.size());
    const HANDLE file = CreateFileW (path.data(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    return file == INVALID_HANDLE_VALUE ? nullptr : file;
}

void kannaUnlockFile (void* file)
{
    if (file != nullptr)
        CloseHandle (file);
}
