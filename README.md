# Operating System Kernel Development – TINYOS-3

Extended a simulated operating system kernel written in C, implementing core operating system functionality related to multithreading, CPU scheduling, inter-process communication, and system information management.

## TINYOS-3 Kernel Extensions

- **Multithreaded Processes:** Implemented thread management system calls, including thread creation, identification, joining, detaching, and termination.
- **CPU Scheduling:** Replaced the basic Round-Robin scheduling approach with a **Multilevel Feedback Queue (MLFQ)** scheduler, supporting dynamic priority adjustments based on thread execution and waiting behavior.
- **Inter-Process Communication (IPC):** Implemented pipes and local sockets, including the corresponding system calls for creating communication channels, establishing connections, and reading and writing data.
- **System Information:** Implemented the `OpenInfo` system call to expose information about currently running processes through a readable stream.
- **Testing:** Used unit tests and API validation suites to verify system call behavior and test concurrent execution.

## Technologies & Concepts

- **Languages:** C (C11)
- **Operating Systems:** Linux, TINYOS-3 simulator
- **Concurrency:** Multithreading, thread lifecycle management, CPU scheduling, synchronization
- **Scheduling Algorithms:** Round-Robin, Multilevel Feedback Queue (MLFQ)
- **Inter-Process Communication:** Pipes, local sockets, stream-based I/O
- **System Programming:** System calls, process and thread control blocks, kernel-level resource management
- **Development & Testing:** GCC, Make, GDB, unit testing, API testing

## Key Learning Outcomes

- Understanding operating system kernel architecture and system call implementation.
- Managing concurrent processes and threads, including their lifecycle and scheduling.
- Implementing CPU scheduling algorithms and dynamic priority management.
- Designing inter-process communication mechanisms using pipes and sockets.
- Testing and debugging concurrent systems and low-level C code.
