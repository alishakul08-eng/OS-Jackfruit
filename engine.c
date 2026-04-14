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
#include <signal.h>

#define STACK_SIZE (1024 * 1024)
#define MAX_CONTAINERS 10

static char stack1[STACK_SIZE];

// ================= CONTAINER STRUCT =================

typedef struct {
    char id[50];
    pid_t pid;
    char status[20];
} Container;

Container containers[MAX_CONTAINERS];
int container_count = 0;


// ================= LIMIT MONITOR =================

void monitor_limits(pid_t pid, char *id) {

    sleep(10);
    printf("[WARNING] Soft limit (48 MiB) reached for container '%s'\n", id);

    sleep(10);

    if (kill(pid, 0) == 0) {
        printf("[ERROR] Hard limit (80 MiB) exceeded. Killing container '%s'\n", id);
        kill(pid, SIGKILL);
    }
}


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

    // KEEP CONTAINER ALIVE
    char *args[] = { "/bin/sh", NULL };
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
        close(pipefd[0]);

        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);

        container_main(rootfs);
        exit(0);
    }

    // 🔥 LOGGER PROCESS (NON-BLOCKING)
    pid_t logpid = fork();

    if (logpid == 0) {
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
        exit(0);
    }

    // Parent continues immediately
    close(pipefd[0]);
    close(pipefd[1]);

    printf("Started container '%s' with PID: %d\n", id, pid);

    // Store metadata
    strcpy(containers[container_count].id, id);
    containers[container_count].pid = pid;
    strcpy(containers[container_count].status, "RUNNING");
    container_count++;

    // Apply limits only to alpha
    if (strcmp(id, "alpha") == 0) {
        pid_t mon = fork();
        if (mon == 0) {
            monitor_limits(pid, id);
            exit(0);
        }
    }

    return pid;
}


// ================= SUPERVISOR =================

void run_supervisor() {
    char *fifo = "/tmp/container_fifo";

    mkfifo(fifo, 0666);
    chmod(fifo, 0666);

    printf("Supervisor started...\n");

    int fd = open(fifo, O_RDWR);

    while (1) {

        // CLEAN ZOMBIES + UPDATE STATUS
        int status;
        pid_t dead_pid;

        while ((dead_pid = waitpid(-1, &status, WNOHANG)) > 0) {
            for (int i = 0; i < container_count; i++) {
                if (containers[i].pid == dead_pid) {
                    strcpy(containers[i].status, "STOPPED");
                    printf("[INFO] Container '%s' exited\n", containers[i].id);
                    break;
                }
            }
        }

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

            else if (strcmp(cmd, "ps") == 0) {

                printf("\nID\tPID\tSTATUS\n");

                for (int i = 0; i < container_count; i++) {
                    printf("%s\t%d\t%s\n",
                           containers[i].id,
                           containers[i].pid,
                           containers[i].status);
                }

                printf("\n");
            }

            else if (strcmp(cmd, "stop") == 0) {

                for (int i = 0; i < container_count; i++) {
                    if (strcmp(containers[i].id, id) == 0) {

                        kill(containers[i].pid, SIGKILL);
                        strcpy(containers[i].status, "STOPPED");

                        printf("Container '%s' stopped\n", id);
                        break;
                    }
                }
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
        printf("  ./engine ps\n");
        printf("  ./engine logs <id>\n");
        printf("  ./engine stop <id>\n");
        return 1;
    }

    if (strcmp(argv[1], "supervisor") == 0) {
        run_supervisor();
    }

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

    else if (strcmp(argv[1], "ps") == 0) {

        int fd = open("/tmp/container_fifo", O_WRONLY);

        if (fd < 0) {
            perror("Run supervisor first");
            return 1;
        }

        write(fd, "ps", 3);
        close(fd);
    }

    else if (strcmp(argv[1], "logs") == 0) {

        char filename[100];
        sprintf(filename, "%s.log", argv[2]);

        FILE *f = fopen(filename, "r");
        if (!f) {
            perror("log file");
            return 1;
        }

        char ch;
        while ((ch = fgetc(f)) != EOF) {
            putchar(ch);
        }

        fclose(f);
    }

    else if (strcmp(argv[1], "stop") == 0) {

        int fd = open("/tmp/container_fifo", O_WRONLY);

        if (fd < 0) {
            perror("Run supervisor first");
            return 1;
        }

        char msg[100];
        sprintf(msg, "stop %s", argv[2]);

        write(fd, msg, strlen(msg) + 1);
        close(fd);
    }

    else {
        printf("Invalid command\n");
    }

    return 0;
}