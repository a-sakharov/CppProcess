#include "AppRunnerLinux.hpp"
#include <iostream>
#include <unistd.h>

int main() {
    AppRunner *app;
    bool finished = false;

    app = new AppRunner("/usr/bin/cat",
                        std::vector<std::string>({}),
                        [&app, &finished](AppRunner::Events event, int64_t size) {
        //std::cout << "Event: " << static_cast<int>(event) << " Size: " << size << std::endl;
        if(event == AppRunner::Events::StdoutAvailable) {
            uint8_t buffer[size];
            app->ReadStdout(buffer, size);
            fwrite(buffer, size, 1, stdout);
        } else if(event == AppRunner::Events::StderrAvailable) {
            uint8_t buffer[size];
            app->ReadStderr(buffer, size);
            fwrite(buffer, size, 1, stdout);
        } else if(event == AppRunner::Events::Exited) {
            //std::cout << "Exited with code " << app->GetExitCode() << std::endl;
            finished = true;
        }
    });

    app->Run();

    app->WriteStdin((const uint8_t *)"Hello world", 11);
    app->CloseStdin();

    while(!finished) {
        usleep(1000);
    }
    
    delete app;
    app = NULL;
}