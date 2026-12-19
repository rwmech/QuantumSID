; File: demo_player.asm
; Description: Play routine of the built-in demo tune. Called 50 times a second.
;   make_demo.py assembles it and adds the song data.
; Status: complete
; Required libraries: none
;
; Copyright (C) 2026 Robert Mech
; SPDX-License-Identifier: GPL-3.0-or-later

ptr = $fb               ; and $fc, the only zero page used

; The script defines: SPEED frames per row, ROWS per pattern, SONG_LENGTH and
; SONG_LOOP in positions.

        jmp init
        jmp play

; ---------------------------------------------------------------- start
init:
        ldx #0
        txa
init1:  sta vars,x
        inx
        cpx #VARS_SIZE
        bne init1
        ldx #$18
init2:  sta $d400,x
        dex
        bpl init2
        lda #1
        sta tick
        ldx #2
init3:  sta length,x
        dex
        bpl init3
        rts

; ---------------------------------------------------------------- every frame
play:
        dec tick
        bne between
        lda #SPEED
        sta tick
        dec rows
        bpl row
        jsr position
row:    ldx #2
row1:   dec length,x
        bne row2
        jsr event
row2:   dex
        bpl row1
        jmp effects

; Two frames before a note ends, its envelope is shut, so that the next one
; starts on time on a real SID as well.
between:
        lda tick
        cmp #2
        bne effects
        ldx #2
shut1:  lda length,x
        cmp #1
        bne shut2
        lda #$fe
        sta gate,x
        ldy sidoff,x
        lda #0
        sta $d405,y
        sta $d406,y
shut2:  dex
        bpl shut1

effects:
        ldx #2
effect1:
        jsr voice
        dex
        bpl effect1

; ---------------------------------------------------------------- filter sweep
        lda fdown
        bne sink
        lda fclo
        clc
        adc fstep
        sta fclo
        lda fchi
        adc fstep+1
        sta fchi
        cmp ftop
        bcc sweep
        inc fdown
        bne sweep
sink:   lda fclo
        sec
        sbc fstep
        sta fclo
        lda fchi
        sbc fstep+1
        sta fchi
        cmp fbottom
        bcs sweep
        dec fdown
sweep:  lda fclo
        lsr a
        lsr a
        lsr a
        lsr a
        lsr a
        sta $d415
        lda fchi
        sta $d416
        rts

; ---------------------------------------------------------------- next position
position:
        lda #ROWS-1
        sta rows
        ldy songpos
        lda order1,y
        ldx #0
        jsr pattern
        ldy songpos
        lda order2,y
        ldx #1
        jsr pattern
        ldy songpos
        lda order3,y
        ldx #2
        jsr pattern
        ldx songpos
        ldy orderf,x
        lda fmode,y
        sta $d418
        lda froute,y
        sta $d417
        lda fsteplo,y
        sta fstep
        lda fstephi,y
        sta fstep+1
        lda fmin,y
        sta fbottom
        lda fmax,y
        sta ftop
        lda fstart,y
        beq keep
        sta fchi
        lda #0
        sta fdown
keep:   inx
        cpx #SONG_LENGTH
        bne keep1
        ldx #SONG_LOOP
keep1:  stx songpos
        rts

pattern:
        tay
        lda patternlo,y
        sta streamlo,x
        lda patternhi,y
        sta streamhi,x
        rts

; ---------------------------------------------------------------- next event
; Stream: $80+n sets the length in rows, $60+n the instrument, 0 is a rest and
; 1 to $5f a note. The last two take up time.
event:
        lda streamlo,x
        sta ptr
        lda streamhi,x
        sta ptr+1
        ldy #0
event1: lda (ptr),y
        iny
        cmp #$80
        bcc event2
        and #$7f
        sta duration,x
        bpl event1
event2: cmp #$60
        bcc event3
        and #$1f
        sta instr,x
        bpl event1
event3: sta temp
        tya
        clc
        adc streamlo,x
        sta streamlo,x
        bcc event4
        inc streamhi,x
event4: lda duration,x
        sta length,x
        lda temp
        bne start
        lda #$fe
        sta gate,x
        rts

start:  sta note,x
        lda #$ff
        sta gate,x
        lda #0
        sta vibtime,x
        ldy instr,x
        lda iwave,y
        sta wavepos,x
        lda ivib,y
        sta vib,x
        lda istep,y
        sta pstep,x
        lda ipulse,y
        beq start1
        sta pulsehi,x
        lda #0
        sta pulselo,x
        sta pdown,x
start1: lda iad,y
        sta temp
        lda isr,y
        ldy sidoff,x
        sta $d406,y
        lda temp
        sta $d405,y
        rts

; ---------------------------------------------------------------- one voice
voice:
        ldy wavepos,x
        lda wavetab,y
        cmp #$ff
        bne voice1
        lda notetab,y           ; $ff: go to another line of the table
        sta wavepos,x
        tay
        lda wavetab,y
voice1: sta wave
        inc wavepos,x
        lda notetab,y
        bmi voice2
        clc
        adc note,x
voice2: and #$7f                ; bit 7 set: a fixed note, for drums
        tay
        lda freqlo,y
        sta flo
        lda freqhi,y
        sta fhi

        lda vib,x
        beq voice5
        lda vibtime,x
        inc vibtime,x
        bne voice3
        ldy #16
        pha
        tya
        sta vibtime,x
        pla
voice3: cmp #14
        bcc voice5
        and #7
        tay
        lda vibtab,y
        bpl voice4
        dec fhi
voice4: clc
        adc flo
        sta flo
        bcc voice5
        inc fhi

voice5: lda pdown,x
        bne narrow
        lda pulselo,x
        clc
        adc pstep,x
        sta pulselo,x
        lda pulsehi,x
        adc #0
        sta pulsehi,x
        cmp #$0d
        bcc voice6
        inc pdown,x
        bne voice6
narrow: lda pulselo,x
        sec
        sbc pstep,x
        sta pulselo,x
        lda pulsehi,x
        sbc #0
        sta pulsehi,x
        cmp #$03
        bcs voice6
        dec pdown,x

voice6: ldy sidoff,x
        lda flo
        sta $d400,y
        lda fhi
        sta $d401,y
        lda pulselo,x
        sta $d402,y
        lda pulsehi,x
        sta $d403,y
        lda wave
        and gate,x
        sta $d404,y
        rts

sidoff: .byte 0, 7, 14
vibtab: .byte 0, 55, 80, 55, 0, 201, 176, 201
