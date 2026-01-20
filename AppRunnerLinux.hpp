#pragma once

#include "IAppRunner.hpp"
#include <vector>
#include <string>

class AppRunner: public IAppRunner {
public:
    AppRunner() = delete;
    AppRunner(AppRunner&) = delete;
    AppRunner(const std::string app, std::vector<std::string> args, std::function<void (Events, int64_t)> callback);
    ~AppRunner();

    void Run();
    void Signal(Signals sig);
    void KillWait();

    bool IsAlive();
    bool IsExited();
    bool IsTerminated();
    bool WasRunned();
    int GetExitCode();
    int GetTerminationCode();

    size_t ReadStdout(void* buffer, size_t size);
    size_t ReadStderr(void* buffer, size_t size);
    size_t WriteStdin(const void* buffer, size_t size);

    void PurgeStdout();
    void PurgeStderr();
    void CloseStdin();

private:
    void cleanup();
    void exec();
    intptr_t monitor();
    static void monitor_entry(void *arg);
    

    std::string app_;
    std::vector<std::string> args_;
    std::function<void (Events, int64_t)> callback_;
    
    int stdin_write_fd_;
    int stdin_read_fd_;
    
    int stdout_write_fd_;
    int stdout_read_fd_;
    
    int stderr_write_fd_;
    int stderr_read_fd_;
    
    int pid_;
    int pidfd_;
    pthread_t monitor_pth_;
    int monitor_stop_ev_;
    bool monitor_completed_;
    bool launched_;
    bool exited_;
    bool terminated_;
    char **params_c_;
    int params_count_;
    int exit_code_;
    int term_code_;
};