#ifndef NET_H
#define NET_H

#define DEFAULT_PORT 5000

int run_server(int port);

int run_client(const char *host, int port);

#endif