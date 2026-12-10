#include <cerrno>
#include <cstdio>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const pid_t child = fork();
    if (child < 0) {
        std::perror("fork");
        return 2;
    }
    if (child == 0) {
        execl(argv[1], argv[1], static_cast<char*>(nullptr));
        std::perror("exec");
        _exit(127);
    }

    int status;
    rusage usage{};
    pid_t waited;
    do {
        waited = wait4(child, &status, 0, &usage);
    } while (waited < 0 && errno == EINTR);
    if (waited < 0) {
        std::perror("wait4");
        return 2;
    }
    FILE* metadata = std::fopen(argv[2], "w");
    if (!metadata) {
        std::perror("measurement metadata");
        return 2;
    }
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
    std::fprintf(metadata, "%d %ld\n", code, usage.ru_maxrss);
    return std::fclose(metadata) == 0 ? 0 : 2;
}
