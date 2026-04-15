# OS Jackfruit Project

## 👥 Team Information

-   Abhiraj Dhananjay -- PES1UG24CS016\
-   Alisha Kulshrestha -- PES1UG24CS049\

------------------------------------------------------------------------

# 📌 Project Overview

This project implements a lightweight Linux container runtime in C with:

-   A long-running supervisor process\
-   Multi-container support\
-   FIFO-based CLI communication\
-   Pipe-based logging system\
-   Simulated soft and hard resource limits\
-   Kernel module integration\
-   Scheduling experiments

The system demonstrates key OS concepts such as process isolation, IPC,
scheduling, and resource management.

------------------------------------------------------------------------

# ⚙️ Build, Load, and Run Instructions

## 🔨 Build

make

------------------------------------------------------------------------

## 📦 Load Kernel Module

sudo insmod monitor.ko\
ls -l /dev/container_monitor\
dmesg \| tail

------------------------------------------------------------------------

## 🚀 Start Supervisor

sudo ./engine supervisor

------------------------------------------------------------------------

## 📁 Create Root Filesystems

cp -a ./rootfs-base ./rootfs-alpha\
cp -a ./rootfs-base ./rootfs-beta

------------------------------------------------------------------------

## ▶️ Start Containers

sudo ./engine start alpha ./rootfs-alpha\
sudo ./engine start beta ./rootfs-beta

------------------------------------------------------------------------

## 📊 List Containers

./engine ps

------------------------------------------------------------------------

## 📜 View Logs

./engine logs alpha

------------------------------------------------------------------------

## ⛔ Stop Containers

sudo ./engine stop alpha\
sudo ./engine stop beta

------------------------------------------------------------------------

## 🧹 Cleanup

pkill engine\
sudo rm -f /tmp/container_fifo\
sudo rmmod monitor

------------------------------------------------------------------------

# 📸 Demo Screenshots

![Supervisor](screenshots/multi_container_metadata.png)
The screenshot shows the ps command outputting a table containing both alpha and beta containers, confirming multi-container tracking with their respective system PIDs.


![Logging Pipeline](screenshots/logging_pipeline.png)
This captures tail -f alpha.log successfully streaming the "Inside container!" message, proving the bounded-buffer IPC and logging pipeline are functional.


![Limits](screenshots/limits_enforcement.png)
Evidence of the supervisor issuing a [WARNING] at the Soft limit (48 MiB) and an [ERROR] and "Killing container" at the Hard limit (80 MiB).


!![Kernel Status](screenshots/kernel_monitor.png)
The dmesg logs show the container_monitor module successfully guarding tasks and reporting status changes in the kernel.


![Clean Teardown](screenshots/clean_teardown.png)
The final ps aux | grep engine output shows that all defunct (zombie) processes have been cleared and the system state is clean.


------------------------------------------------------------------------

# 🧠 Engineering Analysis

Explain namespaces, supervisor, IPC, logging, kernel module, scheduling.

1. Isolation Mechanisms
We achieved isolation using Namespaces (PID, UTS, Mount) and chroot.

Namespaces ensure the container has its own process tree and hostname, preventing it from seeing other host processes.

chroot restricts the process to its own rootfs directory, preventing it from accessing host files.

The host kernel is still shared, meaning containers are more lightweight than VMs but share the same syscall interface.

2. Supervisor and Process Lifecycle
A long-running supervisor is essential for managing container lifecycles. It acts as the "init" process for the containers, responsible for process creation (via clone), tracking metadata (PIDs, memory limits), and reaping exited children to prevent zombie processes.

3. IPC, Threads, and Synchronization
Path A (Logging): Uses pipes to stream stdout from containers. We implement a producer-consumer model with a bounded buffer.

Synchronization: We use Mutexes to prevent race conditions during buffer access and Condition Variables to ensure threads sleep when the buffer is empty/full, avoiding busy-waiting.

Path B (Control): A Unix Domain Socket/FIFO allows the CLI client to communicate with the supervisor independently of the logging stream.

4. Memory Management and Enforcement
We track Resident Set Size (RSS), which measures the portion of memory occupied by a process that is held in main memory (RAM).

Soft Limits: Act as a "low-pressure" warning for the user.

Hard Limits: Act as a "critical" enforcement. These belong in kernel space (LKM) to ensure termination is immediate and cannot be ignored or delayed by user-space scheduling.

5. Scheduling Behavior
During experiments, we observed the Linux Completely Fair Scheduler (CFS) managing Alpha and Beta. By adjusting "niceness," we can influence how much CPU time a container receives, demonstrating how the kernel balances fairness with throughput.

------------------------------------------------------------------------

# ⚙️ Design Decisions and Tradeoffs

Explain design choices and tradeoffs.

Tradeoff: chroot vs pivot_root

Choice: chroot.

Tradeoff: While chroot is easier to implement for this lab, pivot_root is more secure as it prevents "breaking out" of the root directory. We chose chroot to prioritize the implementation of the logging pipeline and kernel monitor.

Tradeoff: Bounded Buffer Size

Choice: 4KB Buffer.

Tradeoff: A smaller buffer saves memory but may cause the container to block if the consumer is slow. A larger buffer increases responsiveness but consumes more host RAM. We chose a balanced 4KB size for stability.

Tradeoff: Kernel-Level Killing

Choice: LKM-based enforcement.

Tradeoff: It is more difficult to debug a kernel module than a user-space program, but it is the only way to guarantee that a memory-hogging container is killed the instant it violates the Hard Limit.

------------------------------------------------------------------------

# 📊 Scheduler Experiment Results

Describe cpu_hog and memory_hog observations.

CPU-Bound Observations: Running two cpu_hog containers with nice values 0 and 19 showed that the higher priority process finished significantly faster.\

Memory Observations: During memory_hog testing, the kernel successfully detected the hard limit breach and issued a SIGKILL to the process.\

Attribution: The supervisor correctly identified the SIGKILL and updated the container metadata to hard_limit_killed.\

------------------------------------------------------------------------

# ✅ Conclusion

Summarize project.

This project successfully demonstrates the implementation of a functional container runtime by bridging user-space supervision with kernel-space resource enforcement. By utilizing Linux namespaces and a custom kernel monitor, we achieved process isolation and strict memory limit enforcement.\
