#ifndef INCLUDE_SYSCALL_H_
#define INCLUDE_SYSCALL_H_

/* int 0x80 ABI: EAX number/result, EBX/ECX/EDX arguments. */
#define SYS_WRITE 1
#define SYS_EXIT 2
#define STDOUT_FD 1

#endif
