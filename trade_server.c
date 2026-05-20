// main server program. 

#include <stdio.h>          // standard input/output functions (printf, scanf, perror)
#include <stdlib.h>         // general utilities (malloc, free, atoi, exit)
#include <string.h>         // string and memory functions (memset, strcpy, strlen)
#include <unistd.h>         // POSIX system calls (read, write, close, fork, sleep)
#include <sys/types.h>      // system data types used in sockets/processes
#include <sys/socket.h>     // socket APIs (socket, bind, listen, accept)
#include <netdb.h>          // network database operations (getaddrinfo)
#include <netinet/in.h>     // internet address structures (sockaddr_in, htons)
#include <arpa/inet.h>      // IP address conversion functions (inet_ntoa, inet_pton)
#include <time.h>           // time-related functions
#include <errno.h>          // error codes and errno variable
#include <sys/wait.h>       // process waiting functions (wait, waitpid)
#include <signal.h>         // signal handling (signal, SIGCHLD)
#include <sys/mman.h>       // memory mapping APIs (mmap, munmap)
#include "structs.h"        // user-defined structures/constants

int main(int argc, char *argv[])
{
    // check if number of arguments is valid
    if (argc != 2)
    {
        // invalid...
        fprintf(stdout, "\nInvalid Usage!\nExpected: %s <server-port>\n", argv[0]);
        return 0;
    } 

    // initializing the shared memory
    SHARED_DATA *shared = mmap(NULL,
                               sizeof(SHARED_DATA),
                               PROT_READ | PROT_WRITE,
                               MAP_SHARED | MAP_ANONYMOUS,
                               -1,
                               0);

    // check for mmap failure
    if (shared == MAP_FAILED)
    {
        perror("mmap failed");
        exit(EXIT_FAILURE);
    }

    // initialize shared memory items to 0;
    memset(shared, 0, sizeof(SHARED_DATA));

    // setting all queue heads and tails to -1;
    for (int i = 0; i < MAX_ITEMS; i++)
    {
        shared->buy_head[i] = -1;
        shared->buy_tail[i] = -1;
        shared->sell_head[i] = -1;
        shared->sell_tail[i] = -1;
    }

    // initializing all semaphores:
    // for the order item locks:
    for (int i = 0; i < MAX_ITEMS; i++)
    {
        sem_init(&shared->item_lock[i], 1, 1);
    }

    sem_init(&shared->trade_lock, 1, 1); // trade lock
    sem_init(&shared->login_lock, 1, 1); // login lock
    // finished initializing

    // internet address structure for server and client.
    struct sockaddr_in serv_addr, cli_addr;
    memset(&serv_addr, 0, sizeof(serv_addr)); // clearing the server struct.

    int serv_port = atoi(argv[1]);

    // filling the struct with IP, port and address family.
    // INADDR_ANY --> bind to all IPs available on the local device
    serv_addr.sin_addr.s_addr = htonl(INADDR_ANY); 
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons((uint16_t)serv_port);

    int sd;

    if ((sd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) < 0)
    {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int opt = 1;
    // enable reuse of port immediately after server shuts down.
    if (setsockopt(sd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    // bind the socket to the specified port.
    if (bind(sd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0)
    {
        perror("bind");
        exit(EXIT_FAILURE);
    }
    
    // marks sd as a passive socket ( or listening socket)
    if (listen(sd, MAX_TRADERS) < 0)
    {
        perror("listen");
        exit(EXIT_FAILURE);
    }

    printf("\nServer listening on port: %d\n", atoi(argv[1]));

    // Calling signal(SIGCHLD, SIG_IGN) tells the operating system 
    // to automatically "reap" child processes when they finish, 
    // preventing them from becoming zombie processes
    signal(SIGCHLD, SIG_IGN);

    // server loop;
    int new_sd;
    socklen_t cli_len = sizeof(cli_addr);

    while (1)
    {
        // accept connections from the client
        // accept() returns a new active socket.
        if ((new_sd = accept(sd, (struct sockaddr *)&cli_addr, &cli_len)) < 0)
        {
            printf("\nCouldnot establish connection to client");
            continue;
        }

        pid_t fork_id;
        
        // create child process, it will be responsible for handling the requests.
        // there will be one client process for each new client.
        fork_id = fork();

        if (fork_id < 0)
        {
            // fork error
            close(new_sd);
            perror("fork");
            exit(EXIT_FAILURE);
        }
        else if (fork_id == 0)
        {
            // child process
            close(sd); // child does not need the listening socket.

            // main handler function (defined in helpers.c)
            handle_client(new_sd, shared);

            // exit the child process after handling the client.
            exit(EXIT_SUCCESS);
        }
        else
        {
            // parent process:
            // parent doesnot need the active socket. It only has to listen for 
            // incoming connections
            close(new_sd); 
        }
    }

    // close the socket
    close(sd);
    return 0;
}