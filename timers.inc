; РВС. Два таймера с выводом в USART на ATmega8, частота 8 МГц.
; Если собираем main.asm, получаем сразу все три уровня.
.include "mega8.inc"

; 8 млн тактов в секунду. Берём за единицу 4 такта, т.е. 0,5 мкс.
; Например, 1 040 000 единиц * 0,5 мкс = 520 мс.
.equ BAUD_DIV = 51
.equ FRAME = 10*16*(BAUD_DIV+1)/4     ; 1 старт + 8 данных + 1 стоп
.if MODE == 2
    .equ TIMER1_INTERVAL = 12*FRAME
    .equ TIMER2_INTERVAL = 12*FRAME
.else
    .equ TIMER1_INTERVAL = 1040000
    .equ TIMER2_INTERVAL = 2080000
.endif
.if MODE == 3
    .equ RESERVE = 5                  ; место под ERR и перенос строки
.else
    .equ RESERVE = 0
.endif
.equ TEXT_MAX = 16
.equ RECORD = TEXT_MAX+2
.equ CFG_SIZE = 8+2*RECORD
.equ CMD_MAX = 3+TEXT_MAX
.equ ACCEPT = 1
.equ REJECT = 2

; В SRAM лежат два одинаковых набора. Один сейчас читают таймеры,
; во втором разбираем команду. Если ошиблись, рабочие данные целы.
.dseg
.org 0x60
live:      .byte CFG_SIZE
draft:     .byte CFG_SIZE
mail:      .byte 1
command:   .byte CMD_MAX+1
ok_line:   .byte 4
err_line:  .byte 5

; Смещения внутри набора. У периода 3 байта, младший идёт первым.
.equ P1 = 0
.equ P2 = 3
.equ N1 = 6
.equ N2 = 7
.equ S1 = 8
.equ S2 = 8+RECORD

.cseg
.org 0
    rjmp start
.org OC1Aaddr
    rjmp tick
.org 0x13

; r1 всегда ноль. r2..r15 и X принадлежат обработчику.
; r5:r6:r7 и r8:r9:r10 хранят остатки времени до двух строк.
; r11 показывает, сколько ещё байтов взять из строки по адресу X.
; Главная программа пользуется r16..r25, Y и Z.

tick:
    in r2, SREG
    movw r14, ZL

    ; Прерывание может застать процессор на длинной инструкции.
    ; Пока входим сюда, Timer1 уже считает новый интервал с нуля.
    ; Если пришли на 2 такта позже, пропускаем ещё 2 команды nop.
    ; У IJMP адрес в словах. Вся дорожка nop в одной странице.
    in ZL, TCNT1L
    andi ZL, 31
    subi ZL, -low(pad)
    ldi ZH, high(pad)
    ijmp
pad:
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
send_now:
    ; Байту уже назначено время на предыдущем шаге.
    ; PB1 отмечает начало первой строки, PB2 второй. PB0 отмечает байт.
    out PORTB, r3
    sbrc r3, 0                 ; если бит 0 сброшен, сейчас пауза
    out UDR, r4
    push r16
    push r17
    push r18
    push r19
    push r20
    push r21
    push r22
    push r23
    push YL
    push YH
    rcall plan
    pop YH
    pop YL
    pop r23
    pop r22
    pop r21
    pop r20
    pop r19
    pop r18
    pop r17
    pop r16
    movw ZL, r14
    out SREG, r2
    reti

; При старте и после принятой команды отсчитываем время заново.
; Второй таймер запускаем со сдвигом на длину первой строки.
; Если периоды совпадут, за последним LF сразу сможет уйти буква p.
restart:
    lds r5, live+P1
    lds r6, live+P1+1
    lds r7, live+P1+2
    lds r8, live+P2
    lds r9, live+P2+1
    lds r10, live+P2+2
    lds r16, live+N1
    ldi r17, low(FRAME)
    ldi r18, high(FRAME)
phase:
    add r8, r17
    adc r9, r18
    adc r10, r1
    dec r16
    brne phase
    ret

; Считаем, когда снова зайти в прерывание и что в этот момент отправить.
plan:
    clr r3
    ldi r16, low(FRAME)
    ldi r17, high(FRAME)
    tst r11
    breq between_lines
    rjmp next_byte             ; начатую строку обязательно дописываем
between_lines:
.if MODE == 3
    lds r22, mail
    cpi r22, ACCEPT
    brne find_nearest
    ldi YL, low(draft)
    ldi YH, high(draft)
    ldi ZL, low(live)
    ldi ZH, high(live)
    rcall copy_config
    rcall restart
    sts mail, r1
    ldi XL, low(ok_line)
    ldi XH, high(ok_line)
    ldi r18, 4
    mov r11, r18
    ldi r16, low(FRAME)
    ldi r17, high(FRAME)
    rjmp next_byte
.endif

find_nearest:
    ; r18..r20 = меньший остаток. r21 = номер таймера.
    mov r18, r5
    mov r19, r6
    mov r20, r7
    ldi r21, 1
    cp r5, r8
    cpc r6, r9
    cpc r7, r10
    brlo nearest_ready
    mov r18, r8
    mov r19, r9
    mov r20, r10
    ldi r21, 2
nearest_ready:
.if MODE == 3
    ; С этого момента нужен кадр до E и ещё 5 кадров до таймера.
    ; При ошибке оба счётчика идут дальше по старому расписанию.
    cpi r22, REJECT
    brne no_answer
    ldi r23, low(6*FRAME)
    cp r18, r23
    ldi r23, high(6*FRAME)
    cpc r19, r23
    cpc r20, r1
    brlo no_answer
    sts mail, r1
    ldi XL, low(err_line)
    ldi XH, high(err_line)
    ldi r23, 5
    mov r11, r23
    rjmp next_byte
.endif
no_answer:
    ; Обычно шаг равен времени байта. Если осталось меньше двух
    ; кадров, берём весь остаток. Так при 2081 не делаем два шага
    ; 2080 и 1, ведь за 4 такта процессор не успеет обработать второй.
    ldi r23, low(2*FRAME)
    cp r18, r23
    ldi r23, high(2*FRAME)
    cpc r19, r23
    cpc r20, r1
    brsh advance
    movw r16, r18
    cpi r21, 2
    breq pick_second
    ldi XL, low(live+S1)
    ldi XH, high(live+S1)
    lds r11, live+N1
    ldi r23, 3
    rjmp mark_start
pick_second:
    ldi XL, low(live+S2)
    ldi XH, high(live+S2)
    lds r11, live+N2
    ldi r23, 5
mark_start:
    mov r3, r23
next_byte:
    ldi r23, 1
    or r3, r23
    ld r4, X+                  ; берём один байт и двигаем указатель
    dec r11

advance:
    ; Вычитаем один и тот же шаг из ОБОИХ остатков.
    ; Если первый обнулился, второй продолжает с того же места.
    sub r5, r16
    sbc r6, r17
    sbc r7, r1
    brne first_running
    lds r5, live+P1
    lds r6, live+P1+1
    lds r7, live+P1+2
first_running:
    sub r8, r16
    sbc r9, r17
    sbc r10, r1
    brne second_running
    lds r8, live+P2
    lds r9, live+P2+1
    lds r10, live+P2+2
second_running:
    ; Шаг в единицах по 4 такта. Счётчик идёт от 0 до TOP включительно.
    lsl r16
    rol r17
    lsl r16
    rol r17
    subi r16, 1
    sbci r17, 0
    out OCR1AH, r17
    out OCR1AL, r16
    ret

start:
    ldi r16, high(RAMEND)      ; стек нужен для rcall, push и прерываний
    out SPH, r16
    ldi r16, low(RAMEND)
    out SPL, r16
    clr r1
    clr r3
    clr r11
    sts mail, r1
    ldi r16, 7
    out DDRB, r16

    ; UBRRH и UCSRC у ATmega8 делят один адрес. Старший бит выбирает,
    ; куда пишем. При 8 МГц и UBRR=51 выходит примерно 9615 бит/с.
    out UBRRH, r1
    ldi r16, BAUD_DIV
    out UBRRL, r16
    ldi r16, (1<<URSEL)|(1<<UCSZ1)|(1<<UCSZ0)
    out UCSRC, r16
    ldi r16, (1<<TXEN)|(1<<RXEN)
    out UCSRB, r16

    ldi ZL, low(2*defaults)
    ldi ZH, high(2*defaults)
    ldi YL, low(draft)
    ldi YH, high(draft)
    ldi r16, 6
load_periods:
    lpm r17, Z+
    st Y+, r17
    dec r16
    brne load_periods
    ldi YL, low(draft+S1)
    ldi YH, high(draft+S1)
    rcall copy_flash
    sts draft+N1, r16
    ldi ZL, low(2*TIMER2_STR)
    ldi ZH, high(2*TIMER2_STR)
    ldi YL, low(draft+S2)
    ldi YH, high(draft+S2)
    rcall copy_flash
    sts draft+N2, r16
    ldi ZL, low(2*responses)
    ldi ZH, high(2*responses)
    ldi YL, low(ok_line)
    ldi YH, high(ok_line)
    rcall copy_flash
    ldi YL, low(err_line)
    ldi YH, high(err_line)
    rcall copy_flash

    rcall validate
    brcc boot_ok
    ; Неверные константы в исходнике. Рабочего расписания ещё нет.
    ldi YL, low(err_line)
    ldi YH, high(err_line)
    ldi r16, 5
boot_err:
    sbis UCSRA, 5
    rjmp boot_err
    ld r17, Y+
    out UDR, r17
    dec r16
    brne boot_err
halt:
    rjmp halt

boot_ok:
    ldi YL, low(draft)
    ldi YH, high(draft)
    ldi ZL, low(live)
    ldi ZH, high(live)
    rcall copy_config
    rcall restart
    rcall plan
    out TCCR1A, r1
    ldi r16, (1<<OCIE1A)
    out TIMSK, r16
    ldi r16, (1<<WGM12)|(1<<CS10) ; CTC, каждый такт частоты МК
    out TCCR1B, r16
    sei
.if MODE == 3
    rjmp new_command
.else
idle:
    rjmp idle
.endif

copy_flash:
    clr r16
read_flash:
    lpm r17, Z+
    tst r17
    breq flash_done
    st Y+, r17
    inc r16
    rjmp read_flash
flash_done:
    ret

copy_config:
    ldi r20, CFG_SIZE
copy_one:
    ld r19, Y+
    st Z+, r19
    dec r20
    brne copy_one
    ret

; Периоды даны тремя байтами. Ноль после строки используется только
; при чтении из памяти программы. Терминал его не получит.
defaults:
    .db low(TIMER1_INTERVAL), high(TIMER1_INTERVAL), byte3(TIMER1_INTERVAL), low(TIMER2_INTERVAL), high(TIMER2_INTERVAL), byte3(TIMER2_INTERVAL)
TIMER1_STR:
    .db "ping", 13, 10, 0, 0
TIMER2_STR:
    .db "pong", 13, 10, 0, 0
responses:
    .db "OK", 13, 10, 0, "ERR", 13, 10, 0, 0

.include "check.inc"
.if MODE == 3
.include "commands.inc"
.endif
