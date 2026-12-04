#pragma once
#include <windows.h>
#include <commdlg.h>
#include <filesystem>
#include <stdexcept>

inline std::filesystem::path chooseFile(HWND window, bool save,
                                 const wchar_t* filter = L"WAV (*.wav)\0*.wav\0\0",
                                 const wchar_t* extension = L"wav") {
    wchar_t file[MAX_PATH]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = window;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = file;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrDefExt = extension;
    dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                   (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog)) return file;
    if (CommDlgExtendedError()) throw std::runtime_error("Could not open the file dialog.");
    return {};
}
