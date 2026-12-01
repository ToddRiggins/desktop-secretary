#pragma once

#include <string>

// A build running outside the installed folder is treated as a development
// build. Development builds use separate settings and group folders so they
// never touch the installed app's data.
bool IsDevelopmentBuild();
const wchar_t* AppDisplayName();
const wchar_t* StartupRunValue();
std::wstring EnvironmentVariable(const wchar_t* name);
std::wstring AppDataFolder();
std::wstring LocalAppDataFolder();
