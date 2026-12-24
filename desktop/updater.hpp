#pragma once
#include <windows.h>
#include <array>
#include <filesystem>
#include <string>
namespace updates {
using Version=std::array<unsigned,3>;
inline constexpr Version Current{1,2,0};
struct Release {Version version{};std::wstring tag;};
struct Staged {Release release;std::filesystem::path folder;std::wstring sha;};
struct Result {enum Kind {CurrentVersion,Available,Ready,Error} kind=Error;Release release;Staged staged;std::wstring error;};
std::wstring Format(const Version&);
Result Check();
Result Stage(const Release&,const std::filesystem::path& root);
bool LaunchHelper(const Staged&,bool restart);
int ApplyHelper(int argc,wchar_t** argv);
int SelfTest();
void CleanOldSessions(const std::filesystem::path& root);
}
