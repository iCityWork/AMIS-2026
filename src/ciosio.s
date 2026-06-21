;
; src/ciosio.s - Atari OS CIO and SIO kernel wrappers
;
; Provides two C-callable routines:
;   ciocall(unsigned char ch_off) -> unsigned char
;   siocall(void)                 -> unsigned char
;
; CC65 prepends one underscore to every C name when
; generating assembly references, so C name 'ciocall'
; becomes the assembly label '_ciocall' here.
;
; Build: ca65 -t atari [-g] -o obj/.../ciosio-asm.o src/ciosio.s
;

        .export _ciocall
        .export _siocall

CIOV    = $E456     ; Atari OS CIO vector — call with X = IOCB offset
SIOV    = $E459     ; Atari OS SIO vector — DCB must be at $0300

;--------------------------------------------------------------
; _ciocall  (C name: ciocall)
;
;   CC65 __fastcall__ convention: the single parameter ch_off
;   arrives in the 6502 A register.
;
;   Input  : A = IOCB byte offset (channel number * 16)
;   Output : A = CIO status byte  ($01 = OK, $8x = error)
;--------------------------------------------------------------
.proc   _ciocall
        tax             ; move IOCB offset from A into X (CIOV needs it in X)
        jsr  CIOV       ; execute the CIO operation
        tya             ; CIOV returns status in Y — move to A for CC65 return
        rts
.endproc

;--------------------------------------------------------------
; _siocall  (C name: siocall)
;
;   No parameters. Caller must fill the SIO DCB at $0300
;   before calling this routine.
;
;   Input  : SIO DCB at $0300 fully initialised by caller
;   Output : A = SIO status byte  ($01 = OK, $8x = error)
;--------------------------------------------------------------
.proc   _siocall
        jsr  SIOV       ; execute the SIO operation
        tya             ; SIOV returns status in Y — move to A for CC65 return
        rts
.endproc