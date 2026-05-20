#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include "structs.h"

int main(int argc, char *argv[])
{

    if (argc != 3)
    {
        fprintf(stderr, "Usage: %s <server-ip> <server-port>\n", argv[0]);
        exit(1);
    }

    int sock;
    struct sockaddr_in server_addr;

    MESSAGE msg;
    RESPONSE res;
    int choice;
    ORDER_STATUS status[MAX_ITEMS]; // holds order book data for all 5 items

    // creating a TCP socket
    sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock < 0)
    {
        perror("socket");
        exit(1);
    }

    // setting up server address from command line arguments
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons((uint16_t)atoi(argv[2]));

    // convert IP string to binary form
    if (inet_pton(AF_INET, argv[1], &server_addr.sin_addr) <= 0)
    {
        fprintf(stderr, "Invalid server IP address: %s\n", argv[1]);
        exit(1);
    }

    // connect to the server socket (part of the 3 way TCP hadshake)
    if (connect(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
    {
        perror("connect");
        exit(1);
    }

    printf("Connected to server successfully.\n");

    // LOGIN
    // first the client sends the login request, without it 
    // the trader cannot access the menu.
    int trader_id;
    printf("Enter Trader ID (1-5): ");
    scanf("%d", &trader_id);

    // build and send login request
    memset(&msg, 0, sizeof(msg));
    msg.type = LOGIN;
    msg.trader_id = trader_id;

    if (send(sock, &msg, sizeof(msg), 0) < 0)
    {
        perror("send");
        exit(1);
    }

    // wait for server's login acknowledgement
    if (recv(sock, &res, sizeof(res), 0) <= 0)
    {
        perror("recv");
        exit(1);
    }

    // if login fails, then close the socket and exit program.
    if (res.status == FAILURE)
    {
        printf("Login failed: %s\n", res.message);
        close(sock);
        exit(1);
    }
    // login success.

    printf("%s\n", res.message);

    // Main Menu Loop 
    // infinite loop --> allows client so send multiple requests.
    while (1)
    {
        // options presented to a trader. 
        // A trader can only choose to do one of these
        printf("\n─────────────────────────────\n");
        printf("  1. Buy\n");
        printf("  2. Sell\n");
        printf("  3. View Order Book\n");
        printf("  4. View My Trades\n");
        printf("  5. Exit\n");
        printf("─────────────────────────────\n");
        printf("Enter your choice: ");
        scanf("%d", &choice);

        // reset message and set trader_id before every request.
        memset(&msg, 0, sizeof(msg));
        msg.trader_id = trader_id;

        switch (choice)
        {

        case 1:
        {
            // ── BUY ───────────────────────
            msg.type = BUY;

            printf("Enter Item code (1-5): ");
            scanf("%d", &msg.item_code);

            printf("Enter Quantity: ");
            scanf("%d", &msg.quantity);

            printf("Enter Price: ");
            scanf("%lf", &msg.price);

            if (send(sock, &msg, sizeof(msg), 0) < 0)
            {
                perror("send");
                break;
            }

            // wait for server confirmation
            if (recv(sock, &res, sizeof(res), 0) <= 0)
            {
                perror("recv");
                break;
            }

            printf("[BUY] %s\n", res.message);
            break;
        }

        case 2:
        {
            // ── SELL ──────────────────────
            msg.type = SELL;

            printf("Enter Item code (1-5): ");
            scanf("%d", &msg.item_code);

            printf("Enter Quantity: ");
            scanf("%d", &msg.quantity);

            printf("Enter Price: ");
            scanf("%lf", &msg.price);

            if (send(sock, &msg, sizeof(msg), 0) < 0)
            {
                perror("send");
                break;
            }

            // wait for server confirmation
            if (recv(sock, &res, sizeof(res), 0) <= 0)
            {
                perror("recv");
                break;
            }

            printf("[SELL] %s\n", res.message);
            break;
        }

        case 3:
        {
            // VIEW ORDER BOOK 
            msg.type = VIEW_ORDER;

            // send the VIEW_ORDER request
            if (send(sock, &msg, sizeof(msg), 0) < 0)
            {
                perror("send");
                break;
            }

            // server sends one order status per item - receive them separately
            for (int i = 0; i < MAX_ITEMS; i++)
            {
                if (recv(sock, &status[i], sizeof(ORDER_STATUS), 0) <= 0)
                {
                    perror("recv");
                    break;
                }
            }
            
            // pretty print the table
            printf("\n._________________________________________________.\n");
            printf("|                   ORDER BOOK                    |\n");
            printf("|__________._______________________.______________|\n");
            printf("|   Item   |      Best Buy         |  Best Sell   |\n");
            printf("|__________|_______________________|______________|\n");

            for (int i = 0; i < MAX_ITEMS; i++)
            {
                // format best buy column — show None if no buy orders exist
                char buy_buf[32];
                if (status[i].best_buy_qty == -1)
                    snprintf(buy_buf, sizeof(buy_buf), "None"); // format safely
                else
                    snprintf(buy_buf, sizeof(buy_buf), "Qty:%-3d @ %.2lf",
                             status[i].best_buy_qty,
                             status[i].best_buy_price);

                // format best sell column — show None if no buy orders exist
                char sell_buf[32];
                if (status[i].best_sell_qty == -1)
                    snprintf(sell_buf, sizeof(sell_buf), "None");
                else
                    snprintf(sell_buf, sizeof(sell_buf), "Qty:%-3d @ %.2lf",
                             status[i].best_sell_qty,
                             status[i].best_sell_price);

                printf("|  Item %d  | %-21s | %-12s |\n",
                       status[i].item_code, buy_buf, sell_buf);
            }

            printf("|__________|_______________________|______________|\n");
            break;
        }

        case 4:
        {
            // VIEW_TRADE request
            msg.type = VIEW_TRADE;

            if (send(sock, &msg, sizeof(msg), 0) < 0)
            {
                perror("send");
                break;
            }

            // server sends count first so that we know how many trades to read.
            int count = 0;
            if (recv(sock, &count, sizeof(int), 0) <= 0)
            {
                perror("recv");
                break;
            }

            printf("DEBUG: count = %d\n", count); 

            if (count == 0)
            {
                printf("\nNo trades yet.\n");
                break;
            }
            
            // dynamically allocating trades.
            // saves space by allocating only a many trades as required.
            TRADE *trades = malloc(count * sizeof(TRADE));
            if (trades == NULL)
            {
                perror("malloc");
                break;
            }
            
            // receive each trade record individually
            for (int i = 0; i < count; i++)
            {
                if (recv(sock, &trades[i], sizeof(TRADE), 0) <= 0)
                {
                    perror("recv");
                    free(trades);
                    break;
                }
            }

            // pretty print the table.
            printf("\n.________________________________________________________.\n");
            printf("|                      MY TRADES                          |\n");
            printf("|________._____.________.________.__________._____________|\n");
            printf("|  Item  | Qty |  Price |  Role  | Counter  |    Time     |\n");
            printf("|________|_____|________|________|__________|_____________|\n");

            for (int i = 0; i < count; i++)
            {
                // determine if this trader was the buyer or seller
                char role[8];
                int counterparty;

                if (trades[i].buyer_id == trader_id)
                {
                    strcpy(role, "BUYER");
                    counterparty = trades[i].seller_id;
                }
                else
                {
                    // must be the seller
                    strcpy(role, "SELLER");
                    counterparty = trades[i].buyer_id;
                }

                // format timestamp safely
                char timebuf[16] = "N/A";
                if (trades[i].timestamp > 0)
                {
                    // convert unix timestamp into calendar format.
                    struct tm *tm_info = localtime(&trades[i].timestamp);
                    if (tm_info != NULL)
                        strftime(timebuf, sizeof(timebuf), "%H:%M:%S", tm_info);
                }

                printf("|  Item%d | %-3d | %6.2lf | %-6s | Trader %-2d | %s  |\n",
                       trades[i].item_code,
                       trades[i].item_qty,
                       trades[i].price,
                       role,
                       counterparty,
                       timebuf);
            }

            printf("|________|_____|________|________|__________|_____________|\n");

            free(trades); // release heap memory after display
            break;
        }

        case 5:
        {
            // EXIT
            printf("Goodbye, Trader %d!\n", trader_id);
            close(sock);
            exit(0);
        }

        default:
            printf("Invalid choice. Please enter 1-5.\n");
        }
    }

    close(sock); // close socket.
    return 0;
}