#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <errno.h>
#include <sys/wait.h>
#include <signal.h>
#include <sys/mman.h>
#include "structs.h"

// finding the best matching sell order for a buy request
int find_best_sell(SHARED_DATA *shared, int item_index, double buy_price, int *prev_index)
{
    int best_index = -1;
    int best_prev = -1;
    double best_price = 999999.99; // large number

    int prev = -1; 
    int curr = shared->sell_head[item_index];

    // find matching orders in the sell queue.
    while (curr != -1)
    {
        ORDER *order = &shared->order_pool[curr];

        if (order->price <= buy_price && order->price < best_price)
        {
            // update best price
            best_price = order->price;

            best_index = curr;
            best_prev = prev;
        }

        prev = curr;
        curr = order->next;
    }

    *prev_index = best_prev;
    return best_index;
}

// Finds the best matching buy order for a sell request at price sell_price.
// Returns the pool index of the highest-priced buy order >= sell_price, or -1 if none found.
int find_best_buy(SHARED_DATA *shared, int item_index, double sell_price, int *prev_index)
{
    int best_index = -1;
    int best_prev = -1;
    int best_price = -1.0; // a very low price

    int prev = -1;
    int curr = shared->buy_head[item_index]; // curr -> head of the item in the order pool

    while (curr != -1)
    {
        ORDER *order = &shared->order_pool[curr]; // a pointer to the first buy order for that item

        if (order->price >= sell_price && order->price > best_price)
        {
            // update best price:
            best_price = order->price;

            best_index = curr;
            best_prev = prev;
        }

        prev = curr;
        curr = order->next;
    }

    *prev_index = best_prev;
    return best_index; // index of the best buy order (for that item) in the order pool;
}

// Removes an order at curr_index from its queue (BUY or SELL) for the given item.
// Updates head/tail pointers and frees the pool slot.
void dequeue_order(SHARED_DATA *shared, int type, int item_index, int prev_index, int curr_index)
{
    ORDER *curr = &shared->order_pool[curr_index];

    if (type == SELL)
    {
        // remove from the sell queue;
        if (prev_index == -1)
        {
            // remove head
            shared->sell_head[item_index] = curr->next;
            if (shared->sell_head[item_index] == -1)
            { // if head was the only item in queue
                shared->sell_tail[item_index] = -1;
            }
        }
        else
        {
            shared->order_pool[prev_index].next = curr->next;
            if (curr->next == -1)
            { // if last item is deleted update tail
                shared->sell_tail[item_index] = prev_index;
            }
        }
    }
    else
    {
        // BUY order
        if (prev_index == -1)
        {
            shared->buy_head[item_index] = curr->next;

            if (shared->buy_head[item_index] == -1)
            {
                shared->buy_head[item_index] = -1;
                shared->buy_tail[item_index] = -1;
            }
        }
        else
        {
            shared->order_pool[prev_index].next = curr->next;

            if (curr->next == -1)
            {
                shared->buy_tail[item_index] = prev_index;
            }
        }
    }

    // free slot:
    curr->in_use = 0;
    curr->next = -1;
}

// Inserts a new order at the tail of the appropriate queue (BUY or SELL) for the given item.
// Returns 1 on success, 0 if the order pool is full.
int enqueue_order(SHARED_DATA *shared, int type, ORDER order)
{
    // find free slot:
    int slot = -1;
    for (int i = 0; i < MAX_ORDERS; i++)
    {
        if (shared->order_pool[i].in_use == 0)
        {
            // free slot found;
            slot = i;
            break;
        }
    }

    if (slot == -1)
        return 0; // no free slot (pool full)

    // fill the slot:
    shared->order_pool[slot] = order;
    shared->order_pool[slot].next = -1;
    shared->order_pool[slot].in_use = 1;

    int item_index = order.item_code - 1;

    if (type == BUY)
    {
        if (shared->buy_head[item_index] == -1)
        {
            // buy queue was empty:
            shared->buy_head[item_index] = slot;
            shared->buy_tail[item_index] = slot;
        }
        else
        {
            // queue already had some orders
            shared->order_pool[shared->buy_tail[item_index]].next = slot;
            shared->buy_tail[item_index] = slot;
        }
    }
    else
    {
        // SELL req
        if (shared->sell_head[item_index] == -1)
        {
            // sell queue was empty
            shared->sell_head[item_index] = slot;
            shared->sell_tail[item_index] = slot;
        }
        else
        {
            // sell queue already had some items
            shared->order_pool[shared->sell_tail[item_index]].next = slot;
            shared->sell_tail[item_index] = slot;
        }
    }
    return 1;
}

// Records a completed trade in the traded set with buyer, seller, item, quantity and price.
// Thread-safe: protected by trade_lock semaphore.
void record_trade(SHARED_DATA *shared, int buyer_id, int seller_id,
                  int item_code, int quantity, double price)
{
    sem_wait(&shared->trade_lock); // lock

    if (shared->trade_count < MAX_TRADES)
    {
        // fill the trade variable and insert it into the trades set.
        TRADE t;
        t.buyer_id = buyer_id;
        t.seller_id = seller_id;
        t.item_code = item_code;
        t.price = price;
        t.item_qty = quantity;
        t.timestamp = time(NULL);

        shared->trades_set[shared->trade_count++] = t;
    }

    sem_post(&shared->trade_lock); // unlock
}

// Finds the best buy order for an item (highest price) for display purposes.
// Returns the pool index of the best buy order, or -1 if the buy queue is empty.
int find_best_buy_price(SHARED_DATA *shared, int item_index)
{
    int best_index = -1;
    double best_price = -1.0; // lowest price

    int curr = shared->buy_head[item_index]; // head of the item queue in pool

    while (curr != -1)
    {
        ORDER *order = &shared->order_pool[curr];

        if (order->price > best_price)
        {
            best_price = order->price;
            best_index = curr;
        }

        curr = order->next;
    }

    return best_index;
}

// Finds the best sell order for an item (lowest price) for display purposes.
// Returns the pool index of the best sell order, or -1 if the sell queue is empty.
int find_best_sell_price(SHARED_DATA *shared, int item_index)
{
    int best_index = -1;
    double best_price = 999999.0;

    int curr = shared->sell_head[item_index];

    while (curr != -1)
    {
        ORDER *order = &shared->order_pool[curr];

        if (order->price < best_price)
        {
            best_price = order->price;
            best_index = curr;
        }

        curr = order->next;
    }

    return best_index;
}

// Handles all communication with a connected client in a loop.
// Processes LOGIN, BUY, SELL, VIEW_ORDER and VIEW_TRADE requests until client disconnects.
void handle_client(int new_sd, SHARED_DATA *shared)
{
    MESSAGE request;    // stores the client's request message
    RESPONSE serv_res;  // server response;
    int trader_id = -1; // current trader id;

    int bytes;

    while (1)
    {
        if ((bytes = recv(new_sd, &request, sizeof(request), 0)) < 0)
        {
            // cannot receive from client
            perror("recv");
            return;
        }

        if (bytes == 0 && trader_id != -1)
        {
            // client disconnected.
            // remove from login queue;
            sem_wait(&shared->login_lock);
            shared->logged_in[trader_id - 1] = 0;
            sem_post(&shared->login_lock);
            break;
        }

        switch (request.type)
        {
        case LOGIN:
        {
            // login request
            trader_id = request.trader_id;
            sem_wait(&shared->login_lock); // lock
            if (trader_id < 1 || trader_id > MAX_TRADERS)
            {
                // invalid trader id
                serv_res.status = FAILURE;
                strcpy(serv_res.message, "Max traders limit reached!");
            }
            else if (shared->logged_in[trader_id - 1] != 0)
            {
                // already logged in
                serv_res.status = FAILURE; // success (already logged in)
                strcpy(serv_res.message, "Already logged in");
            }
            else
            {
                // can safely insert to login queue
                shared->logged_in[trader_id - 1] = trader_id;
                serv_res.status = SUCCESS;
                strcpy(serv_res.message, "Login Successful!");
            }
            sem_post(&shared->login_lock); // unlock
            break;
        }
        case BUY:
        {
            int item_index = request.item_code - 1; // item code 1 - 5;
            int remaining = request.quantity;       // remaining quantity to buy

            // validate order:
            if (item_index < 0 || item_index >= MAX_ITEMS ||
                remaining <= 0 || request.price <= 0)
            {
                serv_res.status = FAILURE;
                strcpy(serv_res.message, "Invalid buy request");
                break;
            }

            // order is valid

            sem_wait(&shared->item_lock[item_index]); // lock items

            // while more quantity left to match
            while (remaining > 0)
            {
                int prev_index = -1;
                int best = find_best_sell(shared, item_index, request.price, &prev_index);

                if (best == -1)
                    break; // no match

                ORDER *sell_order = &shared->order_pool[best];

                if (sell_order->item_quantity == remaining)
                {
                    // exact quantity match
                    record_trade(
                        shared,
                        trader_id,
                        sell_order->trader_id,
                        sell_order->item_code,
                        remaining,
                        sell_order->price);

                    dequeue_order(shared, SELL, item_index, prev_index, best);
                    remaining = 0;
                }
                else if (sell_order->item_quantity > remaining)
                {

                    record_trade(
                        shared,
                        trader_id,
                        sell_order->trader_id,
                        sell_order->item_code,
                        remaining,
                        sell_order->price);

                    sell_order->item_quantity -= remaining;
                    remaining = 0; // quantity fulfilled
                }
                else
                {
                    // sell order quantity < remaining.

                    record_trade(
                        shared,
                        trader_id,
                        sell_order->trader_id,
                        sell_order->item_code,
                        sell_order->item_quantity,
                        sell_order->price);

                    remaining -= sell_order->item_quantity;
                    dequeue_order(shared, SELL, item_index, prev_index, best);
                    // try to match remaining qty
                }
            }

            // if buy order not fulfilled, enqueue remainder
            ORDER new_order;

            if (remaining > 0)
            {
                new_order.item_code = request.item_code;
                new_order.item_quantity = remaining;
                new_order.price = request.price;
                new_order.timestamp = time(NULL);
                new_order.trader_id = trader_id;

                new_order.in_use = 1;
                new_order.next = -1;

                int retval = enqueue_order(shared, BUY, new_order);

                if (retval == 0)
                {
                    serv_res.status = FAILURE;
                    strcpy(serv_res.message, "ORDER queue full");
                    sem_post(&shared->item_lock[item_index]);
                    break;
                }
            }

            sem_post(&shared->item_lock[item_index]);
            serv_res.status = SUCCESS;
            strcpy(serv_res.message, "Buy Order processed!");
            break;
        }
        case SELL:
        {
            int item_index = request.item_code - 1;
            int remaining = request.quantity;

            // validate:
            if (item_index < 0 || item_index >= MAX_ITEMS || remaining <= 0 || request.price <= 0)
            {
                serv_res.status = FAILURE;
                strcpy(serv_res.message, "Invalid Request");
                break;
            }

            // request valid
            sem_wait(&shared->item_lock[item_index]); // lock

            while (remaining > 0)
            {
                int prev_index = -1;
                int best = find_best_buy(shared, item_index, request.price, &prev_index);

                if (best == -1)
                    break; // no buy order match

                ORDER *buy_order = &shared->order_pool[best];

                if (buy_order->item_quantity == remaining)
                {
                    // exact match
                    record_trade(
                        shared,
                        buy_order->trader_id,
                        trader_id,
                        buy_order->item_code,
                        remaining,
                        buy_order->price);

                    dequeue_order(shared, BUY, item_index, prev_index, best);
                    remaining = 0;
                }
                else if (buy_order->item_quantity > remaining)
                {
                    // buy order partially filled, sell order fulfilled.
                    record_trade(
                        shared,
                        buy_order->trader_id,
                        trader_id,
                        buy_order->item_code,
                        remaining,
                        buy_order->price);

                    buy_order->item_quantity -= remaining;
                    remaining = 0;
                }
                else
                {
                    // buy order fully filled, sell order still has remainder
                    record_trade(
                        shared,
                        buy_order->trader_id,
                        trader_id,
                        buy_order->item_code,
                        buy_order->item_quantity,
                        buy_order->price);

                    remaining -= buy_order->item_quantity;
                    dequeue_order(shared, BUY, item_index, prev_index, best);
                }
            }
            
            // remianing sell order--> put in the sell order queue.
            if (remaining > 0)
            {
                ORDER new_order;
                new_order.item_code = request.item_code;
                new_order.item_quantity = remaining;
                new_order.price = request.price;
                new_order.trader_id = trader_id;
                new_order.timestamp = time(NULL);
                new_order.in_use = 1;
                new_order.next = -1;

                if (!enqueue_order(shared, SELL, new_order))
                {
                    serv_res.status = FAILURE;
                    strcpy(serv_res.message, "ORDER QUEUE FULL");
                    sem_post(&shared->item_lock[item_index]);
                    break;
                }
            }

            sem_post(&shared->item_lock[item_index]); // unlock

            serv_res.status = SUCCESS;
            strcpy(serv_res.message, "Sell order processed successfully!");
            break;
        }
        case VIEW_ORDER:
        {
            // send order status for each of the 5 items.
            // client should know to read exactly MAX_ITEMS of these.

            for (int i = 0; i < MAX_ITEMS; i++)
            {
                ORDER_STATUS order_status;
                order_status.item_code = i + 1;

                sem_wait(&shared->item_lock[i]); // lock while reading queues

                // finding best buy price (highest) for this item.
                int best_index = find_best_buy_price(shared, i);

                if (best_index < 0)
                {
                    // no match was found
                    order_status.best_buy_price = -1.0; // no buy orders
                    order_status.best_buy_qty = -1;
                }
                else
                {
                    double best_buy_price = shared->order_pool[best_index].price;
                    int best_buy_qty = shared->order_pool[best_index].item_quantity;
                    order_status.best_buy_price = best_buy_price;
                    order_status.best_buy_qty = best_buy_qty;
                }
                
                // finding best sell prices for this item.
                best_index = find_best_sell_price(shared, i);

                if (best_index < 0)
                {
                    order_status.best_sell_price = -1.0; // no sell orders
                    order_status.best_sell_qty = -1;
                }
                else
                {
                    double best_sell_price = shared->order_pool[best_index].price;
                    int best_sell_qty = shared->order_pool[best_index].item_quantity;

                    order_status.best_sell_price = best_sell_price;
                    order_status.best_sell_qty = best_sell_qty;
                }

                sem_post(&shared->item_lock[i]);

                // send the item's status to clients
                send(new_sd, &order_status, sizeof(ORDER_STATUS), 0);
            }

            continue; // continue to next iteration of while loop
        }
        case VIEW_TRADE:
        {
            // count matching trades first
            sem_wait(&shared->trade_lock);
            
            int count = 0;
            for (int i = 0; i < shared->trade_count; i++) {
                TRADE *t = &shared->trades_set[i];
                
                if (t->buyer_id == trader_id || t->seller_id == trader_id) {
                    count ++;
                }
            }

            // send the number of trade matches first so that the client can know 
            // how much to read.
            send(new_sd, &count, sizeof(int), 0);

            // then send the actual trade matches:

            for (int i = 0; i < shared->trade_count; i++) {
                TRADE *t = &shared->trades_set[i];

                if (t->buyer_id == trader_id || t->seller_id == trader_id) {
                    send(new_sd, t, sizeof(TRADE), 0); // sending the matched trade
                }
            }

            sem_post(&shared->trade_lock);

            continue;
        }
        default:
        {
            // invalid request type
            serv_res.status = FAILURE;
            strcpy(serv_res.message, "Invalid request type");
            break;
        }
        }
        send(new_sd, &serv_res, sizeof(serv_res), 0); // send response to client
    }
}


