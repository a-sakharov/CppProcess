#include "AppRunnerLinux.hpp"
#include <unistd.h>
#include <stdexcept>
#include <signal.h>
#include <wait.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <termios.h>
#include <unistd.h>
#include <sys/stat.h>

#define KILLSLEEP_MS 10

AppRunner::AppRunner(const std::string app, std::vector<std::string> args, std::function<void (Events, int64_t)> callback):
        app_(app), args_(args),
        pid_(0), launched_(false),
        stdin_write_fd_(0), stdin_read_fd_(0), 
        stdout_write_fd_(0), stdout_read_fd_(0), 
        stderr_write_fd_(0), stderr_read_fd_(0),
        params_c_(NULL), params_count_(0),
        monitor_pth_(0), exited_(false), terminated_(false), exit_code_(0),
        pidfd_(0), monitor_completed_(false), monitor_stop_ev_(0), callback_(callback) {
    int pipetmp[2];

    if(pipe(pipetmp) != 0) {
        cleanup();
        throw std::runtime_error("pipe failed");
    }
    stdin_write_fd_ = pipetmp[1];
    stdin_read_fd_ = pipetmp[0];
    
    if(pipe(pipetmp) != 0) {
        cleanup();
        throw std::runtime_error("pipe failed");
    }
    stdout_write_fd_ = pipetmp[1];
    stdout_read_fd_ = pipetmp[0];
    
    if(pipe(pipetmp) != 0) {
        cleanup();
        throw std::runtime_error("pipe failed");
    }
    stderr_write_fd_ = pipetmp[1];
    stderr_read_fd_ = pipetmp[0];

    params_c_ = (char**)malloc(sizeof(char*) * (args_.size() + 2));
    if(params_c_ == NULL) {
        cleanup();
        throw std::runtime_error("malloc failed");
    }

    params_c_[0] = const_cast<char*>(app_.c_str());
    for(int i=0; i<args_.size(); ++i) {
        params_c_[i + 1] = const_cast<char*>(args_[i].c_str());
    }
    params_c_[args_.size() + 1] = NULL;
    params_count_ = args_.size();
}

AppRunner::~AppRunner() {
    cleanup();
}

void AppRunner::Run() {
    launched_ = true;

    pid_ = fork();
    if(pid_ == 0) {
        //child
        exec();
    }
    pidfd_ = syscall(SYS_pidfd_open, pid_, 0);
    monitor_stop_ev_ = eventfd(0, EFD_SEMAPHORE);

    pthread_create(&monitor_pth_, NULL, reinterpret_cast<void *(*)(void *)>(&monitor_entry), this);
}

void AppRunner::Signal(Signals sig) {
    if(!IsAlive()) {
        throw std::runtime_error("process not alive");
    }

    int sigcode;
    switch(sig) {
        case AppRunner::Signals::SigInt:  sigcode = SIGINT;  break;
        case AppRunner::Signals::SigIll:  sigcode = SIGILL;  break;
        case AppRunner::Signals::SigAbrt: sigcode = SIGABRT; break;
        case AppRunner::Signals::SigFpe:  sigcode = SIGFPE;  break;
        case AppRunner::Signals::SigSegv: sigcode = SIGSEGV; break;
        case AppRunner::Signals::SigTerm: sigcode = SIGTERM; break;
        case AppRunner::Signals::SigHup:  sigcode = SIGHUP;  break;
        case AppRunner::Signals::SigQuit: sigcode = SIGQUIT; break;
        case AppRunner::Signals::SigTrap: sigcode = SIGTRAP; break;
        case AppRunner::Signals::SigKill: sigcode = SIGKILL; break;
        case AppRunner::Signals::SigPipe: sigcode = SIGPIPE; break;
        case AppRunner::Signals::SigAlrm: sigcode = SIGALRM; break;
        default: throw std::runtime_error("unknown signal"); break;
    }
    kill(pid_, sigcode);
}

bool AppRunner::IsAlive() {
    if(!launched_) {
        return false;
    }

    if(exited_ || terminated_) {
        return false;
    }

    return kill(pid_, 0) == 0;
}

bool AppRunner::IsExited() {
    return exited_;
}

bool AppRunner::IsTerminated() {
    return terminated_;
}

bool AppRunner::WasRunned() {
    return launched_;
}

int AppRunner::GetExitCode() {
    if(!IsAlive() && exited_) {
        return exit_code_;
    } else {
        throw std::runtime_error("process not exited");
    }
}

int AppRunner::GetTerminationCode() {
    if(!IsAlive() && terminated_) {
        return term_code_;
    } else {
        throw std::runtime_error("process not terminated");
    }    
}

void AppRunner::KillWait() {
    int kindkill_tries = 10;
    while(IsAlive() && kindkill_tries) {
        Signal(AppRunner::Signals::SigTerm);

        usleep(KILLSLEEP_MS * 1000);
        kindkill_tries--;
    }

    while(IsAlive()) {
        Signal(AppRunner::Signals::SigKill);

        usleep(KILLSLEEP_MS * 1000);
    }

    if(!monitor_completed_ && monitor_pth_) {
        uint64_t dummy = 1;
        write(monitor_stop_ev_, &dummy, sizeof(dummy));
        pthread_join(monitor_pth_, NULL);
    }
}

size_t AppRunner::ReadStdout(void* buffer, size_t size) {
    if(!IsAlive()) {
        return 0;
    }

    return read(stdout_read_fd_, buffer, size);
}

size_t AppRunner::ReadStderr(void* buffer, size_t size) {
    if(!IsAlive()) {
        return 0;
    }

    return read(stderr_read_fd_, buffer, size);
}

size_t AppRunner::WriteStdin(const void* buffer, size_t size) {
    if(!IsAlive()) {
        return 0;
    }

    return write(stdin_write_fd_, buffer, size);
}

void AppRunner::PurgeStdout() {
    tcflush(stdout_read_fd_, TCIFLUSH);
}

void AppRunner::PurgeStderr() {
    tcflush(stderr_read_fd_, TCIFLUSH);
}

void AppRunner::CloseStdin() {
    close(stdin_write_fd_);
    stdin_write_fd_ = 0;
}

void AppRunner::cleanup() {
    KillWait();

    if(pidfd_) { close(pidfd_); }

    if(stdin_write_fd_) { close(stdin_write_fd_); }
    if(stdin_read_fd_) { close(stdin_read_fd_); }

    if(stdout_write_fd_) { close(stdout_write_fd_); }
    if(stdout_read_fd_) { close(stdout_read_fd_); }

    if(stderr_write_fd_) { close(stderr_write_fd_); }
    if(stderr_read_fd_) { close(stderr_read_fd_); }

    if(params_c_) { free(params_c_); }

    if(monitor_stop_ev_) { close(monitor_stop_ev_); }

    //to be shure no zombies left
    waitpid(pid_, NULL, WNOHANG);
}

void AppRunner::exec() {
    dup2(stdin_read_fd_, STDIN_FILENO);
    dup2(stdout_write_fd_, STDOUT_FILENO);
    dup2(stderr_write_fd_, STDERR_FILENO);

    close(stdin_write_fd_);
    close(stdout_read_fd_);
    close(stderr_read_fd_);

    //should I close both ends of pipes after I used dup2 for them?
    //is there any sense to close those descriptors, while leaving all others running?

    execv(app_.c_str(), params_c_);

    //deal with error?
    exit(-1);
}

void AppRunner::monitor_entry(void *arg) {
    intptr_t ret = reinterpret_cast<AppRunner*>(arg)->monitor();
    reinterpret_cast<AppRunner*>(arg)->monitor_completed_ = true;
    pthread_exit(reinterpret_cast<void*>(ret));
}

intptr_t AppRunner::monitor() {
    const size_t monitor_stop_i = 0;
    const size_t child_stdout_i = 1;
    const size_t child_stderr_i = 2;
    const size_t child_stdin_i = 3;
    const size_t child_event_i = 4;//should be last one!
    const size_t poll_items = 5;
    struct pollfd polls[poll_items];
        
    polls[monitor_stop_i].fd = monitor_stop_ev_;
    polls[monitor_stop_i].events = POLLIN;
    polls[monitor_stop_i].revents = 0;
    
    polls[child_stdout_i].fd = stdout_read_fd_;
    polls[child_stdout_i].events = POLLIN;
    polls[child_stdout_i].revents = 0;
    
    polls[child_stderr_i].fd = stderr_read_fd_;
    polls[child_stderr_i].events = POLLIN;
    polls[child_stderr_i].revents = 0;
    
    polls[child_stdin_i].fd = -1;//stdin_write_fd_;
    polls[child_stdin_i].events = POLLOUT;
    polls[child_stdin_i].revents = 0;
    
    polls[child_event_i].fd = pidfd_; 
    polls[child_event_i].events = POLLIN;
    polls[child_event_i].revents = 0;

    while(1) {
        int ev_count;
        ev_count = poll(polls, sizeof(polls)/sizeof(*polls), -1);

        if(ev_count < 0) {
            return -1;
        }

        int iosize;
        int i=0;
        for(i=0; i<poll_items && ev_count; ++i) {
            if(polls[i].revents == 0) {
                continue;
            }
            
            ev_count--;

            switch(i) {
                case monitor_stop_i:
                return 0;
                break;

                case child_stdout_i:
                if(ioctl(stdout_read_fd_, FIONREAD, &iosize) == 0 && iosize) {
                    callback_(Events::StdoutAvailable, iosize);
                    //clean pipe if something left
                    //PurgeStdout();
                }
                break;
                
                case child_stderr_i:
                if(ioctl(stderr_read_fd_, FIONREAD, &iosize) == 0 && iosize) {
                    callback_(Events::StderrAvailable, iosize);
                    //clean pipe if something left
                    //PurgeStderr();
                }
                break;
                
                case child_stdin_i:
                //callback_(Events::StdinRequested, 0);
                break;

                case child_event_i:
                int wstatus;
                if(waitpid(pid_, &wstatus, WNOHANG) == pid_) {
#if 0
                    //make shure nothing stuck in pipes
                    if(ioctl(stdout_read_fd_, FIONREAD, &iosize) == 0 && iosize) {
                        callback_(Events::StdoutAvailable, iosize);
                    }
                    if(ioctl(stderr_read_fd_, FIONREAD, &iosize) == 0 && iosize) {
                        callback_(Events::StderrAvailable, iosize);
                    }
#endif

                    if(WTERMSIG(wstatus)) {
                        terminated_ = true;
                        term_code_ = WTERMSIG(wstatus);
                        callback_(Events::Terminated, term_code_);
                    }

                    if(WIFEXITED(wstatus)) {
                        exited_ = true;
                        exit_code_ = WEXITSTATUS(wstatus);
                        callback_(Events::Exited, exit_code_);
                    }

                    return 0;
                }
                break;

                default:
                //wtf??
                break;
            }

        }

    }
}