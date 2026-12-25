#include <windows.h>
#include <sddl.h>
#include <type_traits>
#include <QString>
#include <memory>

namespace {
constexpr wchar_t name[] = L"AgreeVPN";
using Service = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, decltype(&CloseServiceHandle)>;

// UAC can run the installer as a different user. Grant access to the desktop
// user in this session, never to all interactive accounts on the machine.
QString desktopSid() {
    DWORD pid = GetCurrentProcessId();
    if (HWND shell = GetShellWindow()) {
        if (!GetWindowThreadProcessId(shell, &pid))
            return {};
    }
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return {};
    HANDLE token = nullptr;
    const bool opened = OpenProcessToken(process, TOKEN_QUERY, &token);
    CloseHandle(process);
    if (!opened)
        return {};
    alignas(TOKEN_USER) BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size);
    CloseHandle(token);
    LPWSTR text = nullptr;
    if (!ok || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buffer)->User.Sid, &text))
        return {};
    const auto sid = QString::fromWCharArray(text);
    LocalFree(text);
    return sid;
}

DWORD awaitState(SC_HANDLE service, DWORD state) {
    SERVICE_STATUS status{};
    for (int attempt = 0; attempt < 150; ++attempt) {
        if (!QueryServiceStatus(service, &status))
            return GetLastError();
        if (status.dwCurrentState == state)
            return ERROR_SUCCESS;
        if (status.dwCurrentState == SERVICE_STOPPED)
            return status.dwWin32ExitCode ? status.dwWin32ExitCode : ERROR_SERVICE_NOT_ACTIVE;
        Sleep(100);
    }
    return ERROR_SERVICE_REQUEST_TIMEOUT;
}
}

DWORD configureService(bool install) {
    Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE), CloseServiceHandle);
    if (!manager)
        return GetLastError();
    constexpr DWORD access = SERVICE_QUERY_STATUS | SERVICE_STOP | SERVICE_START | SERVICE_CHANGE_CONFIG;
    Service service(OpenServiceW(manager.get(), name, access), CloseServiceHandle);
    if (!service && GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST)
        return GetLastError();
    if (service) {
        SERVICE_STATUS status{};
        if (!ControlService(service.get(), SERVICE_CONTROL_STOP, &status)
            && GetLastError() != ERROR_SERVICE_NOT_ACTIVE && GetLastError() != ERROR_SERVICE_CANNOT_ACCEPT_CTRL)
            return GetLastError();
        if (auto result = awaitState(service.get(), SERVICE_STOPPED))
            return result;
    }
    if (!install)
        return ERROR_SUCCESS;
    const auto sid = desktopSid();
    if (sid.isEmpty())
        return ERROR_INVALID_SID;
    wchar_t path[MAX_PATH];
    const auto length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH)
        return ERROR_BAD_PATHNAME;
    const auto command = (QStringLiteral("\"") + QString::fromWCharArray(path) + QStringLiteral("\" ") + sid).toStdWString();
    if (!service) {
        service.reset(CreateServiceW(manager.get(), name, L"AgreeVPN Tunnel", access,
            SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_NORMAL, command.c_str(),
            nullptr, nullptr, nullptr, nullptr, nullptr));
        if (!service)
            return GetLastError();
    } else if (!ChangeServiceConfigW(service.get(), SERVICE_NO_CHANGE, SERVICE_AUTO_START,
                SERVICE_NO_CHANGE, command.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)) {
        return GetLastError();
    }
    if (!StartServiceW(service.get(), 0, nullptr))
        return GetLastError();
    return awaitState(service.get(), SERVICE_RUNNING);
}
