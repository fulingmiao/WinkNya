#pragma once
#include <windows.h>

// The Windows 7 entry point owns the process, icon, manifest and translations.
// The studio has a separate import table. A system without its prerequisites
// can therefore still start the recorder, board and editor.
namespace winknya {
inline constexpr int useClassic=0x5713;
using StartStudio=int (WINAPI*)(HINSTANCE,int);
}
