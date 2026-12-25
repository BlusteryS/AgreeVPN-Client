#include <windows.h>
#include <sddl.h>
#include <QCoreApplication>
#include <QLocalSocket>
#include <QWinEventNotifier>
#include <string>

DWORD configureService(bool install);
int runSession(QCoreApplication &app, QLocalSocket *pipe);
namespace {
wchar_t serviceName[] = L"AgreeVPN";
SERVICE_STATUS_HANDLE handle;
HANDLE stopEvent;
const wchar_t *ownerSid;

void report(DWORD state, DWORD code = NO_ERROR) {
    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = state;
    status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    status.dwWin32ExitCode = code;
    SetServiceStatus(handle, &status);
}
void WINAPI control(DWORD command) {
    if (command == SERVICE_CONTROL_STOP || command == SERVICE_CONTROL_SHUTDOWN) {
        report(SERVICE_STOP_PENDING);
        SetEvent(stopEvent);
    }
}

DWORD serve(QCoreApplication &app) {
    // Limit the pipe to this installation's interactive user and the service.
    PSID sid = nullptr;
    if (!ConvertStringSidToSidW(ownerSid, &sid))
        return ERROR_INVALID_SID;
    LocalFree(sid);
    const auto acl = std::wstring(L"D:P(A;;GA;;;SY)(A;;GRGW;;;") + ownerSid + L")";
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE};
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(), SDDL_REVISION_1,
                                                              &security.lpSecurityDescriptor, nullptr))
        return GetLastError();
    QWinEventNotifier halt(stopEvent);
    QObject::connect(&halt, &QWinEventNotifier::activated, &app, &QCoreApplication::quit);
    DWORD result = NO_ERROR;
    while (WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0) {
        HANDLE channel = CreateNamedPipeW(LR"(\\.\pipe\AgreeVPN.Control)",
            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1, 65536, 65536, 0, &security);
        if (channel == INVALID_HANDLE_VALUE) {
            result = GetLastError();
            break;
        }
        OVERLAPPED op{};
        op.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!op.hEvent) {
            result = GetLastError();
            CloseHandle(channel);
            break;
        }
        report(SERVICE_RUNNING);
        bool connected = ConnectNamedPipe(channel, &op);
        if (!connected) {
            DWORD error = GetLastError();
            if (error == ERROR_PIPE_CONNECTED)
                connected = true;
            else if (error == ERROR_IO_PENDING) {
                HANDLE events[]{stopEvent, op.hEvent};
                auto event = WaitForMultipleObjects(2, events, FALSE, INFINITE);
                if (event != WAIT_OBJECT_0 + 1)
                    CancelIoEx(channel, &op);
                DWORD count = 0;
                connected = GetOverlappedResult(channel, &op, &count, TRUE) && event == WAIT_OBJECT_0 + 1;
            }
        }
        CloseHandle(op.hEvent);
        QLocalSocket pipe;
        if (!connected || !pipe.setSocketDescriptor(reinterpret_cast<qintptr>(channel))) {
            CloseHandle(channel);
            continue;
        }
        runSession(app, &pipe);
        pipe.abort();
    }
    LocalFree(security.lpSecurityDescriptor);
    return result;
}

void WINAPI serviceMain(DWORD, LPWSTR *) {
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    handle = RegisterServiceCtrlHandlerW(serviceName, control);
    if (!handle || !stopEvent)
        return;
    report(SERVICE_START_PENDING);
    char executable[] = "agreevpn-helper";
    char *args[]{executable, nullptr};
    int count = 1;
    QCoreApplication app(count, args);
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION policy{};
    policy.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &policy, sizeof(policy)) ||
        !AssignProcessToJobObject(job, GetCurrentProcess())) {
        report(SERVICE_STOPPED, GetLastError());
        return;
    }
    const auto result = serve(app);
    report(SERVICE_STOPPED, result);
    CloseHandle(stopEvent);
}
}
int main(int argc, char **argv) {
    if (argc != 2)
        return 1;
    if (qstrcmp(argv[1], "--install") == 0) return configureService(true);
    if (qstrcmp(argv[1], "--stop") == 0) return configureService(false);
    const auto sid = QString::fromLatin1(argv[1]).toStdWString();
    ownerSid = sid.c_str();
    SERVICE_TABLE_ENTRYW services[]{{serviceName, serviceMain}, {nullptr, nullptr}};
    return StartServiceCtrlDispatcherW(services) ? 0 : 1;
}
