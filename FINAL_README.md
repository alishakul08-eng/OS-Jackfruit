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
![Logging Pipeline](screenshots/logging_pipeline.png)
![Limits](screenshots/limits_enforcement.png)
![Kernel Status](screenshots/kernel_monitor.png)
![Clean Teardown](screenshots/clean_teardown.png)

------------------------------------------------------------------------

# 🧠 Engineering Analysis

Explain namespaces, supervisor, IPC, logging, kernel module, scheduling.

Namespaces: We utilized clone() with flags CLONE_NEWPID, CLONE_NEWNS, and CLONE_NEWUTS to ensure each container has its own isolated process tree, mount points, and hostname.\

Supervisor: A central daemon manages the container lifecycle and uses waitpid to reap child processes, preventing the creation of zombies.\

IPC: Communication is handled via a FIFO (named pipe) for CLI commands and standard pipes for capturing container output.\

Logging: A bounded-buffer model with producer and consumer threads ensures logs are captured without blocking the main execution flow.\

Kernel Module: The monitor.ko module uses a kernel timer to poll the Resident Set Size (RSS) of registered PIDs every second.\

Scheduling: We applied different nice values to the cloned processes to observe how the Linux CFS handles task priority.\
------------------------------------------------------------------------

# ⚙️ Design Decisions and Tradeoffs

Explain design choices and tradeoffs.

IOCTL Interface: We chose ioctl for the kernel-user bridge because it allows atomic transmission of complex data structures like PID and memory limits in a single call.\

Mutex Protection: A mutex was used in the kernel to protect the shared linked list of processes, as the monitoring logic requires a primitive that allows for sleeping.\

Chroot: We utilized chroot for its simplicity in providing each container with a unique filesystem view from the rootfs-base template.\

Polling Frequency: The 1-second timer frequency balances the need for responsive resource enforcement with the goal of minimizing host CPU overhead.\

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
