; Как понять, поместятся ли строки в один USART?
; Пусть периоды 60 и 90. Через каждые НОД(60,90)=30 единиц
; начинается очередной участок, в котором может оказаться любая
; из двух строк. Первая идёт от начала участка, вторая со сдвигом.
; Поэтому считаем длину обеих строк вместе с CR и LF и добавляем
; место под ответ об ошибке, если включён приём команд.
; Возвращаем C=0, когда всё помещается, C=1 при ошибке.

validate:
    lds r16, draft+N1
    lds r17, draft+N2
    add r16, r17
    subi r16, -RESERVE
    clr r22
    clr r23
    clr r24
    ldi r17, low(FRAME)
    ldi r18, high(FRAME)
sum_time:
    add r22, r17
    adc r23, r18
    adc r24, r1
    dec r16
    brne sum_time

    ; В r18:r17:r16 и r21:r20:r19 два числа по 24 бита.
    ; Если при вычитании хотя бы одно меньше требуемой длины,
    ; их общий делитель уже точно не подойдёт.
    lds r16, draft+P1
    lds r17, draft+P1+1
    lds r18, draft+P1+2
    lds r19, draft+P2
    lds r20, draft+P2+1
    lds r21, draft+P2+2
euclid:
    cp r16, r22
    cpc r17, r23
    cpc r18, r24
    brlo impossible
    cp r19, r22
    cpc r20, r23
    cpc r21, r24
    brlo impossible
    cp r16, r19
    cpc r17, r20
    cpc r18, r21
    breq possible
    brlo second_larger
    sub r16, r19
    sbc r17, r20
    sbc r18, r21
    rjmp euclid
second_larger:
    sub r19, r16
    sbc r20, r17
    sbc r21, r18
    rjmp euclid
impossible:
    sec
    ret
possible:
    clc
    ret
