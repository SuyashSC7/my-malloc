#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h> // used for uint32_t
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

struct block_header {
    struct block_header *prev; //8
    struct block_header *next; //8

    uint32_t length; // 4

    uint8_t marker; //1
    bool in_use; //1

    //0-7 8-15 16-19 20 21 22
    //+2 padding for allignment so 24

    // if uneven no padding then 2 cpu cycle require for getting the data

    // cause then the next structures content would be missalgined so it would need head padding instead of tail that why it should be divisble by the largest

};

struct stats {
    int START; // 4 , identify the start
    uint32_t amount_blocks; //4, no block in use;

    uint16_t amount_pages; //2, the number of pages (4096B)

    bool lock; //1 , thread safety dont want 2 threads calling the same block at the same time which could relate to ambigious behaviour
    //0-3, 4-7, 8-9, 10, 11 padding size 12
};

typedef struct stats my_stats;
typedef struct block_header area;

const int magical_bytes = 0x55; // at the start of the heap to let it know whether the allocator has
                                // been set up yet in my_stats->start.

const int block_marker = 0xDD;  // in the block which are there in the heap to check if they are
                                // from this and not any other.

const int first_block_offset = sizeof(my_stats); // struct : heap start -> stats -> area so offset is sizeof(my_stats).
const int page_size = 4096;

char *heap_start = NULL; //char is 1 byte thats why the data type is char, so heap_start +1 would at start+1
                        // if it was int which is 4 bytes then, heap_start + 1 would be start + 4.
/*
Think of a street address written on a piece of paper.

The paper is the variable heap_start. It always holds one address, and on a 64-bit machine that takes 8 bytes, whatever type the pointer is.
The type (char) is a note on the paper saying "the thing at this address is 1 byte wide."
*/

area *find_last_block(); // pre-declaration so the compiler know its there and can be used in functions above where the function is defined.

my_stats *get_malloc_header() {
    assert(heap_start != NULL);

    my_stats *malloc_header = (my_stats *)heap_start;
    //both point to the same address but due to the fact char is 1 byte it uses less storage and is good for point to the start and then we can get the whole block by defining a block of that size and hence more efficient.

    assert(malloc_header -> START == magical_bytes);
    return malloc_header;
}

area *find_prev_used_block(area *ptr) {
    area *mov_ptr = ptr;
    while (mov_ptr-> prev != NULL){
        mov_ptr = mov_ptr -> prev;
        if (mov_ptr -> in_use == true)
            return mov_ptr;
    }
    return NULL;
}

area *find_first_block() {
    my_stats *malloc_header = get_malloc_header();
    return (area *)((char *)malloc_header + first_block_offset);
}

void reduce_heap_size_if_possible() {
    area *last_block = find_last_block();
    area *prev_used_block = find_prev_used_block(last_block);

    // so basically
    // we tack the last used block and if it is null means we can say that the all block are empty
    if (prev_used_block == NULL){

        if (last_block->length > page_size){
            last_block->length == page_size;
        }

        prev_used_block = last_block;

    }

    // reset the prev_used blcok to last block the min heap size is 1 page.

    void *new_end = (void *)prev_used_block + sizeof(area) + prev_used_block->length;
    // start + area + lenght of block

    void *heap_end = srbk(0); // current end

    while (new_end < heap_end -page_size){ //release based on page, heap_end - new_end > page_size
        sbrk(-page_size);
        heap_end = sbrk(0);
        my_stats *malloc_header = get_malloc_header();
        malloc_header->amount_pages -= 1;
    }
    // shifting the new end backwards till
    // if space remains add a block
    if (heap_end - new_end > sizeof(area) + 1) { //heap end is the end of the end thats why
        area *new_not_used_block = (area *)new_end;
        new_not_used_block->marker = block_marker;
        new_not_used_block->in_use = false;
        new_not_used_block->next = NULL;
        new_not_used_block->prev = prev_used_block;
        new_not_used_block->length = heap_end - new_end - sizeof(area);
        prev_used_block->next = new_not_used_block;
    }
}


bool an_free(void *ptr) {
    my_stats *malloc_header = get_malloc_header();
    while (malloc_header->lock){
        sleep(1);
    }

    malloc_header->lock = true;

    area *block = ptr - sizeof(area);

    if (block->marker != block_marker) {
        return false;
    }

    else{
        block->in_use = false;
        memset(ptr, 0, block->length);
        if (block->next != NULL && (block->next)->in_use == false) {
            area *not_used_next_block = block->next;

            block->next = not_used_next_block->next;

            if (not_used_next_block->next != NULL) {
                not_used_next_block->next->prev = block;
            }
                    //skipped the empty block
            block->length += sizeof(area) + not_used_next_block->length;

            memset((void *)not_used_next_block, 0, sizeof(area) + not_used_next_block->length);
            malloc_header->amount_blocks -= 1;
        }
        if (block->prev != NULL && (block->prev)->in_use == false) {
            area *to_delete_block = block;
            block = block->prev;

            block->length += sizeof(area) + to_delete_block->length;

            block->next = to_delete_block->next;

            if (block->next != NULL) {
                block->next->prev = block;
            }
            malloc_header->amount_blocks -=1;
        }
        reduce_heap_size_if_possible();

    }

    malloc_header->lock = false;
    return true;
}

area *find_last_block() {
    my_stats *malloc_header = get_malloc_header();
    area *block = (area *)((char *)malloc_header + sizeof(my_stats));
    while (block->next != NULL){
        block = block->next;
    }

    return block;
}

int *add_used_block(ssize_t size) {
    //long int *heap_start = &end;
    // format the heap_start with the shape of stats

    my_stats *malloc_header = get_malloc_header();
    while (malloc_header->lock) {
        sleep(1);
    }

    malloc_header->lock = true;
    //find smallest area in the free block and add there.
    area *block = (area *)((char *)heap_start + sizeof(my_stats));
    area *smallest_block = NULL;
    area *last_block = block;

    //best fit
    while (block != NULL) {
        assert(block->marker == block_marker);
        if ((block->length + sizeof(area)) >= size && block->in_use == false) {
            if (smallest_block == NULL || smallest_block->length > block->length) {
                smallest_block = block;
            }
        }
        last_block = block;
        block = block->next;
    }

    // no big enough block.
    if (smallest_block == NULL) {
        area *last_block = find_first_block();
        while (last_block->length < size) {
            sbrk(4096);
            last_block->length += 4096;
            malloc_header->amount_pages += 1;
        }
        smallest_block = last_block;
    }

    // found a block
    smallest_block->in_use = true;

    int must_have_size = smallest_block->length - size - sizeof(area) - 1;

    if (must_have_size <= 0) {
        sbrk(4096);
        malloc_header->amount_pages += 1;
        last_block->length += 4096;
        must_have_size = smallest_block->length - size - sizeof(area) - 1;
    }

    int remaining_size = must_have_size + 1;
    malloc_header->amount_blocks += 1;
    area *new_block = (area *)((char *)smallest_block + sizeof(area) + size);
    new_block->marker = block_marker;
    new_block->prev = smallest_block;
    new_block->next = smallest_block->next;
    if (new_block->next != NULL) {
        (new_block->next)->prev = new_block;
    }
    smallest_block->next = new_block;
    new_block->length = remaining_size;
    smallest_block->length = size;
    malloc_header->lock = false;
    return(int *)((char *)smallest_block + sizeof(area));
}

int *an_malloc(ssize_t size) {
    if (heap_start == NULL) {
        heap_start = sbrk(0);
        sbrk(4096);
    }
    char *heap_end = sbrk(0);
    long int length = heap_end - heap_start;
    // check if magical bytes at the beginig;
    if ((*heap_start) != magical_bytes) {
        *(heap_start) = magical_bytes;
        my_stats *malloc_header = (my_stats *)heap_start;
        malloc_header->amount_blocks = 1;
        malloc_header->amount_pages = 1;
        area *first_block = (area *)((char *)heap_start + sizeof(my_stats));
        first_block->marker = block_marker;
        first_block->in_use = false;
        first_block->length = length - sizeof(my_stats) - sizeof(area);
        first_block->next = NULL;
        first_block->prev = NULL;
    }

    return add_used_block(size);
}
