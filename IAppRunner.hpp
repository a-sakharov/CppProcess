#pragma once 

#include <cstdlib>
#include <functional>
#include <cstdint>

class IAppRunner {
public:
    enum class Events: int {
        Exited = 0,
        StdoutAvailable = 1,
        StderrAvailable = 2,
        //StdinRequested = 3,
    };
    enum class Signals: int {
        SigInt = 2,
        SigIll = 4,
        SigAbrt = 6,
        SigFpe = 8,
        SigSegv = 11,
        SigTerm = 15,
        SigHup = 1,
        SigQuit = 3,
        SigTrap = 5,
        SigKill = 9,
        SigPipe = 13,
        SigAlrm = 14,
    };

    virtual ~IAppRunner(){}

    virtual void Run() = 0;
    virtual void Signal(Signals sig) = 0;
    virtual void KillWait() = 0;

    virtual bool IsAlive() = 0;
    virtual bool WasRunned() = 0;
    virtual int GetExitCode() = 0;

    virtual size_t ReadStdout(void* buffer, size_t size) = 0;
    virtual size_t ReadStderr(void* buffer, size_t size) = 0;
    virtual size_t WriteStdin(const void* buffer, size_t size) = 0;

    virtual void PurgeStdout() = 0;
    virtual void PurgeStderr() = 0;
    virtual void CloseStdin() = 0;
};