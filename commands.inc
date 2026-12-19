; Примеры для терминала. В конце нажимаем Enter с включённым CR.
; T1 2000000          задать период первой строки
; T2 4000000          задать период второй
; P 2000000 4000000   проверить и сменить сразу оба периода
; S1 hello            заменить ping на hello
; S2 world            заменить pong на world
; R                   запустить заново с текущими настройками

new_command:
    ldi YL, low(command)
    ldi YH, high(command)
    clr r24                     ; сколько символов приняли
    clr r25                     ; если здесь 1, отбрасываем строку до Enter
receive:
    sbis UCSRA, RXC
    rjmp receive
    in r16, UCSRA               ; ошибки надо прочитать до чтения UDR
    in r17, UDR
    andi r16, 0x1c              ; ошибки кадра, переполнения и чётности
    brne broken
    cpi r17, 13
    breq received
    cpi r17, 10
    breq received
    cpi r17, 32
    brlo broken
    cpi r17, 127
    brsh broken
    cpi r24, CMD_MAX
    brsh broken
    st Y+, r17
    inc r24
    rjmp receive
broken:
    ldi r25, 1
    rjmp receive

received:
    ; Если терминал прислал CR и LF подряд, второй знак пропускаем.
    mov r16, r24
    or r16, r25
    breq receive
    st Y, r1
wait_mail:
    lds r16, mail
    tst r16
    brne wait_mail
    tst r25
    brne bad
    ldi YL, low(live)
    ldi YH, high(live)
    ldi ZL, low(draft)
    ldi ZH, high(draft)
    rcall copy_config
    ldi YL, low(command)
    ldi YH, high(command)
    ld r16, Y+
    cpi r16, 'R'
    breq just_restart
    cpi r16, 'P'
    breq both_periods
    cpi r16, 'T'
    breq single
    cpi r16, 'S'
    brne bad

single:
    ld r17, Y+
    cpi r17, '1'
    breq has_channel
    cpi r17, '2'
    brne bad
has_channel:
    ld r18, Y+
    cpi r18, 32
    brne bad
    cpi r16, 'S'
    breq replace_text
    ldi ZL, low(draft+P1)
    ldi ZH, high(draft+P1)
    cpi r17, '1'
    breq last_number
    adiw ZL, 3
    rjmp last_number

both_periods:
    ld r16, Y+
    cpi r16, 32
    brne bad
    ldi ZL, low(draft+P1)
    ldi ZH, high(draft+P1)
    rcall number
    brcs bad
    cpi r16, 32                 ; между числами один пробел
    brne bad
last_number:
    rcall number
    brcs bad
    tst r16
    brne bad
    rjmp check_draft
just_restart:
    ld r16, Y
    tst r16
    brne bad
    rjmp check_draft
bad:
    ldi r16, REJECT
    sts mail, r16
    rjmp new_command

replace_text:
    ldi ZL, low(draft+S1)
    ldi ZH, high(draft+S1)
    cpi r17, '1'
    breq begin_text
    adiw ZL, RECORD
begin_text:
    clr r18
text_loop:
    ld r16, Y+
    tst r16
    breq text_end
    cpi r18, TEXT_MAX
    brsh bad
    st Z+, r16
    inc r18
    rjmp text_loop
text_end:
    tst r18
    breq bad
    ldi r16, 13
    st Z+, r16
    ldi r16, 10
    st Z, r16
    subi r18, -2                ; считаем и оба символа переноса
    cpi r17, '1'
    brne length_two
    sts draft+N1, r18
    rjmp check_draft
length_two:
    sts draft+N2, r18

check_draft:
    ; Прерывания разрешены. Даже пока считаем НОД и копируем
    ; данные, старые интервалы продолжают отрабатываться.
    rcall validate
    brcs bad
    ldi r16, ACCEPT
    sts mail, r16               ; один байт, поэтому не нужен cli
    rjmp new_command

; Читаем 1..7 цифр. Даже 9 999 999 помещается в 24 бита.
; Например, пришла '5', а уже было 12. Получаем 12*10+5 = 125.
; Сдвиги умножают на два. Для умножения на 10 складываем 8x и 2x.
; После возврата r16 хранит разделитель, Y стоит за ним.
number:
    clr r18
    clr r19
    clr r20
    clr r21
digit:
    ld r16, Y+
    cpi r16, 32
    breq number_end
    tst r16
    breq number_end
    subi r16, '0'
    cpi r16, 10
    brsh number_error
    inc r21
    cpi r21, 8
    brsh number_error
    lsl r18
    rol r19
    rol r20
    mov r22, r18
    mov r23, r19
    mov r24, r20
    lsl r18
    rol r19
    rol r20
    lsl r18
    rol r19
    rol r20
    add r18, r22
    adc r19, r23
    adc r20, r24
    add r18, r16
    adc r19, r1
    adc r20, r1
    rjmp digit
number_end:
    tst r21
    breq number_error
    st Z+, r18
    st Z+, r19
    st Z+, r20
    clc
    ret
number_error:
    sec
    ret
