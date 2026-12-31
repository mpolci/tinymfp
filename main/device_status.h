#pragma once
#include "ui_language.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// USB Printer Class 1.1, table 3. This byte does not confirm paper delivery.
// CLP-365 only. 0x98 occurred while idle with Power blue, just after
// a transfer and with the toner door open (red). 0x90 lacks bit 3.
// Neither is a positive indication of standby or of a specific fault.
enum { PORT_STANDBY_OR_FAULT=0x90, PORT_AMBIGUOUS=0x98, PORT_READY=0x18 };
static inline bool port_wake_candidate(int status)
{
    return status==PORT_STANDBY_OR_FAULT || status==PORT_AMBIGUOUS;
}
enum { PORT_MISSING=-1, PORT_UNKNOWN=-2, PORT_WAITING=-3 };
static inline const char *port_label(int status)
{
    if (status==PORT_MISSING) return UI("Samsung disconnected", "Samsung scollegata");
    if (status==PORT_WAITING) return UI("Reading status", "Lettura in corso");
    if (status<0) return UI("Status unavailable", "Stato non disponibile");
    if (status==PORT_STANDBY_OR_FAULT) return UI("Standby or fault", "Standby o errore");
    if (status==PORT_AMBIGUOUS) return UI("Uncertain, check lights", "Stato incerto, controlla spie");
    if (status==PORT_READY) return UI("USB ready", "USB disponibile");
    if (status&0xc7) return UI("Nonstandard USB status", "Stato USB non standard");
    if (status&32) return UI("Out of paper", "Carta esaurita");
    if (!(status&8)) return UI("Printer error", "Errore stampante");
    if (!(status&16)) return UI("Printer offline", "Stampante non in linea");
    return UI("No error reported", "Nessun errore segnalato");
}
static inline bool port_fault(int status)
{
    return status>=0 && !(status&0xc7) && (status&56)!=24;
}
int printer_port_status(void);
void request_port_status(void);
