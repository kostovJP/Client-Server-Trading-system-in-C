#ifndef STRUCTS_H
#define STRUCTS_H

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <semaphore.h>

// all status codes
#define LOGIN 0
#define BUY 1
#define SELL 2
#define VIEW_ORDER 3
#define VIEW_TRADE 4

#define MAX_TRADERS 5
#define MAX_ITEMS 5
#define MAX_ORDERS 50
#define MAX_TRADES 100

// server response
#define SUCCESS 1
#define FAILURE 0

// server response will be in this format..
// MATCH WITH CLIENT
typedef struct {
    int status;
    char message[250];
} RESPONSE;

// An order will be of this format
// It will be stored in the order pool
typedef struct {
    int trader_id;
    int item_code;
    int item_quantity;
    double price;
    time_t timestamp;

    int in_use; // 0 -> free slot, 1 -> occupied
    int next; // index of the next order in the queue.
} ORDER;

// TRADE: a matched ORDER
typedef struct {
    int buyer_id;
    int seller_id;
    int item_code;
    int item_qty;
    double price;
    time_t timestamp;
} TRADE;

// client will send message in this format
// MATCH WITH CLIENT
typedef struct {
    int type; // can be buy, sell, viewOrder, sellOrder, login
    int trader_id;
    int item_code;
    int quantity;
    double price;
} MESSAGE;

// these are data that will be shared by each client / trader
typedef struct {
    ORDER order_pool[MAX_ORDERS];
    int buy_head[5];
    int buy_tail[5];

    int sell_head[5];
    int sell_tail[5];

    // semaphores for item queues
    sem_t item_lock[MAX_ITEMS];
    
    TRADE trades_set[MAX_TRADES];
    int trade_count;

    // semaphore for traded set
    sem_t trade_lock;
    int logged_in[MAX_TRADERS];


    // semaphore for login table:
    sem_t login_lock;
} SHARED_DATA; // for shared memory mmap()

// order status
// used in VIEW_ORDER request.
// MATCH WITH CLIENT
typedef struct {
    int item_code; 

    int best_buy_qty; // -1 if no buy order
    double best_buy_price; // -1 if no buy order

    int best_sell_qty; // -1 if no sell order
    double best_sell_price; // -1 if no sell order
} ORDER_STATUS;

// Functions in helpers.c

// Finds the best matching sell order for a buy request at price buy_price.
// Returns the pool index of the lowest-priced sell order <= buy_price, or -1 if none found.
int find_best_sell(SHARED_DATA *shared, int item_index, double buy_price, int *prev_index);

// Finds the best matching buy order for a sell request at price sell_price.
// Returns the pool index of the highest-priced buy order >= sell_price, or -1 if none found.
int find_best_buy(SHARED_DATA *shared, int item_index, double sell_price, int *prev_index);

// Removes an order at curr_index from its queue (BUY or SELL) for the given item.
// Updates head/tail pointers and frees the pool slot.
void dequeue_order(SHARED_DATA *shared, int type, int item_index, int prev_index, int curr_index);

// Inserts a new order at the tail of the appropriate queue (BUY or SELL) for the given item.
// Returns 1 on success, 0 if the order pool is full.
int enqueue_order(SHARED_DATA *shared, int type, ORDER order);

// Records a completed trade in the traded set with buyer, seller, item, quantity and price.
// Thread-safe: protected by trade_lock semaphore.
void record_trade(SHARED_DATA *shared, int buyer_id, int seller_id,
                  int item_code, int quantity, double price);

// Finds the best buy order for an item (highest price) for display purposes.
// Returns the pool index of the best buy order, or -1 if the buy queue is empty.
int find_best_buy_price(SHARED_DATA *shared, int item_index);

// Finds the best sell order for an item (lowest price) for display purposes.
// Returns the pool index of the best sell order, or -1 if the sell queue is empty.
int find_best_sell_price(SHARED_DATA *shared, int item_index);

// Handles all communication with a connected client in a loop.
// Processes LOGIN, BUY, SELL, VIEW_ORDER and VIEW_TRADE requests until client disconnects.
void handle_client(int new_sd, SHARED_DATA *shared);

#endif