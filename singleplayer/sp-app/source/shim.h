// The app's own network code, compiled so that its "socket" is a pair of buffers to the server in the same program.
#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <errno.h>
int sp_socket(void); int sp_connect(int s); int sp_send(int s, const void* d, int n); int sp_recv(int s, void* d, int n); int sp_wait(int s, int ms); int sp_close(int s);
#define socket(a, b, c) sp_socket()
#define connect(s, a, n) sp_connect(s)
#define send(s, d, n, f) sp_send(s, d, (int)(n))
#define recv(s, d, n, f) sp_recv(s, d, (int)(n))
#define select(n, r, w, e, t) sp_wait((n) - 1, (int)((t)->tv_sec * 1000 + (t)->tv_usec / 1000))
#define getsockopt(s, l, o, p, n) 0
#define fcntl(s, ...) 0
#define setsockopt(...) 0
#define close(s) sp_close(s)
