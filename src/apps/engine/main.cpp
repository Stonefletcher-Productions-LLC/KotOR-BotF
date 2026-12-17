/*
 * Copyright (c) 2020-2023 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifdef _WIN32
#include <windows.h>
#undef max
#undef min
#endif

#include "reone/system/crashreport.h"
#include "reone/system/logger.h"
#include "reone/system/logutil.h"
#include "reone/system/threadutil.h"

#include "engine.h"
#include "optionsparser.h"

#include <filesystem>
#include <cwchar>

#include "reone/game/cooplogshare.h"
#include "reone/graphics/surfacedetail.h"
#include "reone/net/fingerprint.h"
#include "reone/resource/savesroot.h"

using namespace reone;
using namespace reone::graphics;

static constexpr char kLogFilename[] = "engine.log";
static constexpr char kEngineStartupMessage[] = "reone smoke signal: engine startup";

#ifdef _WIN32
// The installer and launcher keep this same kernel object open until the
// next process inherits it. Validate the handle, then retain our own
// non-inheritable reference so unrelated child processes cannot keep it alive.
using PlayerInstance = std::unique_ptr<void, decltype(&CloseHandle)>;

static PlayerInstance openPlayerInstance() {
    HANDLE instance = CreateMutexW(nullptr, FALSE, L"Local\\Stonefletcher.BondsOfTheForce");
    const DWORD status = GetLastError();
    PlayerInstance guard(instance, CloseHandle);
    if (!instance) {
        throw std::runtime_error("Could not check for another running copy of Bonds of the Force.");
    }
    wchar_t value[32] {};
    DWORD size = GetEnvironmentVariableW(L"BOTF_INSTANCE_HANDLE", value, 32);
    SetEnvironmentVariableW(L"BOTF_INSTANCE_HANDLE", nullptr);
    if (status == ERROR_ALREADY_EXISTS) {
        HANDLE inherited = size && size < 32 ? reinterpret_cast<HANDLE>(std::wcstoull(value, nullptr, 10)) : nullptr;
        using CompareHandles = BOOL(WINAPI *)(HANDLE, HANDLE);
        auto compare = reinterpret_cast<CompareHandles>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "CompareObjectHandles"));
        if (!inherited || inherited == instance || !compare || !compare(inherited, instance)) {
            guard.reset();
        } else {
            CloseHandle(inherited);
        }
    }
    return guard;
}

// The engine is started with its console hidden, so a startup failure must be
// shown in a window or the game seems to do nothing.
static void showStartupError(const std::string &what) {
    bool graphics = what.find("SDL_GL_CreateContext") != std::string::npos ||
                    what.find("gladLoadGL") != std::string::npos ||
                    what.find("OpenGL") != std::string::npos ||
                    what.find("WGL") != std::string::npos;
    std::string text;
    if (graphics) {
        text = "Bonds of the Force needs a graphics card and driver with OpenGL 4.0. "
               "Update your graphics driver; Remote Desktop, virtual machines and very old "
               "Intel graphics are not supported.\n\n";
    } else {
        text = "Bonds of the Force stopped because of an error.\n\n";
    }
    text += what;
    text += "\n\nDetails are in engine.log beside engine.exe.";
    int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (length <= 0) {
        MessageBoxA(nullptr, text.c_str(), "Bonds of the Force", MB_OK | MB_ICONERROR);
        return;
    }
    std::wstring wide(static_cast<size_t>(length), L' ');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &wide[0], length);
    MessageBoxW(nullptr, wide.c_str(), L"Bonds of the Force", MB_OK | MB_ICONERROR);
}
#endif

int main(int argc, char **argv) {
#ifdef _WIN32
    SetProcessDPIAware();
#endif
    markMainThread();

    // Saves live beside the executable, never in the game install.
    std::filesystem::path exe;
    {
#ifdef _WIN32
        wchar_t buffer[MAX_PATH];
        DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        if (length > 0 && length < MAX_PATH) {
            exe = std::filesystem::path(std::wstring(buffer, length));
        }
#endif
        if (exe.empty() && argc > 0) {
            std::error_code ec;
            exe = std::filesystem::absolute(argv[0], ec);
        }
        if (!exe.empty()) {
            resource::savesRootOverride() = exe.parent_path() / "saves";
        }
    }

    // engine.exe --coop-prewarm <game folder>: the installer builds the co-op
    // file check's digest cache when setup finishes, so the player's first
    // Co-op does not read the whole game. It writes the same cache beside
    // engine.exe that Co-op uses and opens no window.
    if (argc == 3 && std::string(argv[1]) == "--coop-prewarm") {
        if (exe.empty()) {
            return 4;
        }
        try {
            auto fingerprint = net::fingerprintInstall(std::filesystem::path(argv[2]), {},
                                                       exe.parent_path() / "coop-fingerprint-k1.cache");
            return fingerprint.present ? 0 : 5;
        } catch (const std::exception &ex) {
            std::cerr << "Co-op prewarm failed: " << ex.what() << std::endl;
            return 6;
        }
    }

    std::unique_ptr<Options> options;
    OptionsParser optionsParser {argc, argv};
    try {
        options = optionsParser.parse();
    } catch (const HelpRequested &) {
        return 0;
    } catch (const std::exception &ex) {
        std::cerr << "Error parsing options: " << ex.what() << std::endl;
        return 1;
    }
#ifdef _WIN32
    PlayerInstance playerInstance(nullptr, CloseHandle);
    if (!options->graphics.headless) {
        try {
            playerInstance = openPlayerInstance();
            if (!playerInstance) {
                MessageBoxW(nullptr, L"Bonds of the Force is already open. Switch to the existing installer, launcher or game.",
                            L"Bonds of the Force", MB_OK | MB_ICONINFORMATION);
                return 2;
            }
        } catch (const std::exception &ex) {
            MessageBoxA(nullptr, ex.what(), "Bonds of the Force", MB_OK | MB_ICONERROR);
            return 1;
        }
    }
#endif
    options->executablePath = exe;
    if (options->graphics.normalMapFolder.empty()) {
        // Generated surface maps live beside the executable, never in the game install.
        options->graphics.normalMapFolder = graphics::surfacedetail::defaultFolder(exe).string();
    }
    try {
        // Last run's log is kept as engine.prev.log: a crash's log survives the
        // restart, and a guest that shares its log sends it too (cooplogshare.h).
        game::keepPreviousLog(kLogFilename);
        Logger::instance.init(options->logging.spec, kLogFilename);
        installCrashReport(Logger::instance);
        info(kEngineStartupMessage);
        // A spec quieter than warn on the global channel would hide these, so
        // they go to the error stream as well.
        for (const auto &warning : options->logging.warnings) {
            auto line = "Skipped in logsev: " + warning;
            std::cerr << line << std::endl;
            warn(line);
        }
    } catch (const std::exception &ex) {
        std::cerr << "Error initializing logging: " << ex.what() << std::endl;
        return 2;
    }
    Engine engine {*options};
    try {
        engine.init();
        int exitCode = engine.run();
        return exitCode;
    } catch (const std::exception &ex) {
        auto message = str(boost::format("Engine failure: %1%") % ex.what());
        auto thrownFrom = thrownFromBacktrace();
        if (!thrownFrom.empty()) {
            message += "\nThrown from:\n" + thrownFrom;
        }
        try {
            error(message);
        } catch (...) {
            std::cerr << message << std::endl;
        }
#ifdef _WIN32
        if (!options->graphics.headless) {
            showStartupError(ex.what());
        }
#endif
        return 3;
    }
}
