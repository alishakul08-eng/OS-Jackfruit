#define _GNU_SOURCE
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/mount.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>

#define STACK_SIZE (1024 * 1024)

static char stack1[STACK_SIZE];


// ================= CONTAINER =================

int container_main(void *arg) {
    char *rootfs = (char *)arg;

    sethostname("container", strlen("container"));

    if (chroot(rootfs) != 0) {
        perror("chroot");
        exit(1);
    }

    chdir("/");

    mkdir("/proc", 0755);

    if (mount("proc", "/proc", "proc", 0, NULL) != 0) {
        perror("mount /proc");
        exit(1);
    }

    printf("Inside container!\n");
    fflush(stdout);

    // Non-interactive command for logging
    char *args[] = {
        "/bin/sh",
        "-c",
        "echo Hello from container; ls /; exit",
        NULL
    };

    execvp(args[0], args);

    perror("execvp");
    return 1;
}


// ================= START CONTAINER =================

int start_container(char *id, char *rootfs) {

    int pipefd[2];
    pipe(pipefd);

    pid_t pid = fork();

    if (pid == 0) {
        // CHILD → container

        close(pipefd[0]);

        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);

        // Direct call (instead of clone)
        container_main(rootfs);

        exit(0);
    }

    // PARENT → logging
    close(pipefd[1]);

    char filename[100];
    sprintf(filename, "%s.log", id);

    int logfd = open(filename, O_CREAT | O_WRONLY | O_APPEND, 0644);

    char buffer[1024];
    int n;

    while ((n = read(pipefd[0], buffer, sizeof(buffer))) > 0) {
        write(logfd, buffer, n);
    }

    close(pipefd[0]);
    close(logfd);

    printf("Started container '%s' with PID: %d\n", id, pid);

    return pid;
}

// ================= SUPERVISOR =================

void run_supervisor() {
    char *fifo = "/tmp/container_fifo";

    // Create FIFO (ignore error if already exists)
    mkfifo(fifo, 0666);

    printf("Supervisor started...\n");

    int fd = open(fifo, O_RDWR);

    while (1) {
        char buffer[256];

        int n = read(fd, buffer, sizeof(buffer) - 1);

        if (n > 0) {
            buffer[n] = '\0';

            printf("Command received: %s\n", buffer);

            char cmd[50], id[50], rootfs[100];
            sscanf(buffer, "%s %s %s", cmd, id, rootfs);

            if (strcmp(cmd, "start") == 0) {
                start_container(id, rootfs);
            }

            memset(buffer, 0, sizeof(buffer));
        }
    }
}


// ================= MAIN =================

int main(int argc, char *argv[]) {

    if (argc < 2) {
        printf("Usage:\n");
        printf("  ./engine supervisor\n");
        printf("  ./engine start <id> <rootfs>\n");
        return 1;
    }

    // Run supervisor
    if (strcmp(argv[1], "supervisor") == 0) {
        run_supervisor();
    }

    // Send command to supervisor
    else if (strcmp(argv[1], "start") == 0) {

        int fd = open("/tmp/container_fifo", O_WRONLY);

        if (fd < 0) {
            perror("Run supervisor first");
            return 1;
        }

        char msg[256];
        sprintf(msg, "start %s %s", argv[2], argv[3]);

        write(fd, msg, strlen(msg) + 1);
        close(fd);
    }

    else {
        printf("Invalid command\n");
    }

    return 0;
}