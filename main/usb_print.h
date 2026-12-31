#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    uint8_t address, interface, endpoint;
} printer_port_t;

bool printer_port(const uint8_t *config,size_t size,uint16_t vid,uint16_t pid,printer_port_t *port);

// Only the IPP worker owns spool data. Do not retain it after a job.
enum { SPOOL_LIMIT = 12*1024*1024 };
typedef struct packet packet_t;
typedef struct {
    printer_port_t target;
    unsigned generation,sample;
    size_t size;
    bool too_large,no_memory,simulate,storage_error,observe_in;
    struct ampv_reply *ampv; // Only for the dedicated fixed read, no spool.
    struct spill *spill;
    packet_t *head, *tail;
    // The IPP owner closes the cancellation window just before USB output.
    bool (*allow_send)(bool commit);
} spool_t;

void output_detected(printer_port_t target);
typedef enum { PAPER_PAUSED, PAPER_ONCE, PAPER_AUTO, PAPER_SAMPLE } paper_mode_t;
bool output_arm(bool enable);
bool output_recent(void);
void output_network_lost(bool physical);
bool output_wake(const spool_t *job);
bool usb_prepare(const spool_t *job);
enum { SAMPLE_ABC=5, SAMPLE_BDC=6, SAMPLE_DED=7, SAMPLE_PAIR=12, SAMPLE_OBSERVE=13 };
bool output_sample(unsigned id);
bool output_mode_set(paper_mode_t mode);
paper_mode_t output_mode(void);
void output_status(char *label,size_t size,bool *present,bool *armed,bool *sample_pair);
void output_begin(spool_t *s);
bool output_bytes(void *s,const uint8_t *src,size_t len);
bool output_prefix(spool_t *s,const char *prefix,uint32_t *crc);
bool output_finish(spool_t *s,bool valid);

typedef bool (*packet_writer_t)(void *,const uint8_t *,size_t,bool);
bool spool_write(spool_t *s,packet_writer_t write_chunk,void *arg);
bool usb_print(spool_t *s);
bool usb_writer_start(void);
unsigned printer_claims(void);
unsigned printer_sends(void);
