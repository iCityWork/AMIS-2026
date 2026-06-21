#ifndef CIOSIO_H
#define CIOSIO_H

/* CC65-specific calling convention — invisible to other tools */
#ifndef __CC65__
#  define __fastcall__
#endif

/*
 * ciocall
 * Execute a CIO command on the IOCB whose byte offset is ch_off.
 * Caller must fill the IOCB fields before calling.
 * Returns the CIO status byte ($01 = OK, $8x = error).
 *
 * CC65 looks for assembly label '_ciocall' (adds one underscore).
 */
extern unsigned char __fastcall__ ciocall(unsigned char ch_off);

/*
 * siocall
 * Execute an SIO command. Caller must fill the SIO DCB
 * at $0300 before calling.
 * Returns the SIO status byte ($01 = OK, $8x = error).
 *
 * CC65 looks for assembly label '_siocall' (adds one underscore).
 */
extern unsigned char siocall(void);

#endif /* CIOSIO_H */