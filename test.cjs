/* Запуск из каталога с прошивками: npm install --no-save avr8js@0.21.1
   node test.cjs
   Загружаем реальный Intel HEX. Момент вывода — запись байта в UDR. */
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const { CPU, avrInstruction, AVRTimer, timer1Config, AVRUSART, usart0Config } = require('avr8js');

function loadHex(name) {
  const rom = Buffer.alloc(8192, 0xff);
  let end = false;
  const lines = fs.readFileSync(path.join(__dirname, name + '.hex'), 'ascii').trim().split(/\r?\n/);
  for (const line of lines) {
    const row = Buffer.from(line.slice(1), 'hex');
    assert.equal(line[0], ':');
    assert.equal(row.length, row[0] + 5);
    assert.equal(row.reduce((a,b) => a+b, 0) % 256, 0);
    const addr = row.readUInt16BE(1);
    if (row[3] === 0) {
      assert(addr + row[0] <= rom.length);
      row.copy(rom, addr, 4, 4 + row[0]);
    } else if (row[3] === 1) end = true;
    else assert([2,4].includes(row[3]) && row.readUInt16BE(4) === 0);
  }
  assert(end);
  return new Uint16Array(rom.buffer, rom.byteOffset, 4096);
}

function machine(name) {
  const cpu = new CPU(loadHex(name), 1024);
  // Адреса в пространстве данных ATmega8 равны адресам IN/OUT плюс 0x20.
  new AVRTimer(cpu, {...timer1Config, TIFR:0x58, TIMSK:0x59, TCCRA:0x4f,
    TCCRB:0x4e, TCCRC:0, TCNT:0x4c, OCRA:0x4a, OCRB:0x48, ICR:0x46,
    compAInterrupt:6, compBInterrupt:7, ovfInterrupt:8, captureInterrupt:5,
    OCFA:16, OCFB:8, TOV:4, OCIEA:16, OCIEB:8, TOIE:4});
  // В модели разделяем совмещённые UCSRC / UBRRH по биту URSEL.
  const uart = new AVRUSART(cpu, {...usart0Config, UCSRA:0x2b, UCSRB:0x2a,
    UBRRL:0x29, UDR:0x2c, UCSRC:0x54, UBRRH:0x55,
    rxCompleteInterrupt:11, dataRegisterEmptyInterrupt:12, txCompleteInterrupt:13}, 8000000);
  cpu.writeHooks[0x40] = v => {
    cpu.writeData((v & 128) ? 0x54 : 0x55, v & 127);
    return true;
  };
  const lines = [];
  let started = 0, pending = '', previous = -Infinity, bytes = 0, marker = 0;
  uart.onByteTransmit = v => {
    assert.equal(uart.cyclesPerChar, 8320);
    assert(cpu.cycles - previous >= 8320, 'байты пересекаются');
    if (!pending) {
      started = cpu.cycles;
      marker = cpu.data[0x38];
    } else assert.equal(cpu.cycles - previous, 8320);
    previous = cpu.cycles;
    ++bytes;
    pending += String.fromCharCode(v);
    if (v === 10) {
      assert(pending.endsWith('\r\n'));
      lines.push({text:pending.slice(0,-2), cycle:started, marker});
      pending = '';
    }
  };
  function run(n) {
    const until = cpu.cycles + n;
    while (cpu.cycles < until) {
      avrInstruction(cpu);
      cpu.tick();
    }
  }
  function cmd(text, expected='OK', ending='\r') {
    const start = lines.length;
    for (const ch of text+ending) {
      assert(uart.writeByte(ch.charCodeAt(0)));
      run(8400);
    }
    for (let i=0; i<128; ++i) {
      run(8320);
      const ack = lines.slice(start).find(l => l.marker === 1);
      if (ack) {
        assert.equal(ack.text, expected, text);
        return ack.cycle;
      }
    }
    assert.fail('Нет ответа на ' + text);
  }
  run(3000);
  assert.equal(cpu.data[0x4e],9);
  return {run, cmd, lines, get bytes(){return bytes;}};
}

function period(lines, text, cycles, count) {
  const entries = lines.filter(l => l.text === text);
  assert(entries.length >= count, 'мало строк ' + text);
  for (let k=1; k<entries.length; k++)
    assert.equal(entries[k].cycle - entries[k-1].cycle, cycles, text);
}

const basic = machine('level1');
basic.run(16800000);
assert.deepEqual(basic.lines.map(l=>l.text), ['ping','ping','pong','ping','ping','pong']);
period(basic.lines,'ping',4160000,4);
period(basic.lines,'pong',8320000,2);
assert.deepEqual(basic.lines.map(l=>l.marker),[3,3,5,3,3,5]);
console.log('1. Обычный режим, периоды 4 160 000 и 8 320 000 тактов.');

const fast = machine('level2');
fast.run(10200000);
period(fast.lines,'ping',99840,100);
period(fast.lines,'pong',99840,100);
for (let i=0; i<fast.lines.length; ++i) {
  assert.equal(fast.lines[i].text, i%2 ? 'pong':'ping');
  assert.equal(fast.lines[i].cycle-fast.lines[0].cycle, i*49920);
}
console.log('2. Граница, ' + fast.lines.length + ' полных строк. Обе повторяются через 99 840 тактов.');

const m = machine('main');
m.run(8500000);
assert.deepEqual(m.lines.map(l=>l.text), ['ping','ping','pong']);
m.cmd('T1 520000');
m.cmd('T2 1040000');
m.cmd('S1 red');
m.cmd('S2 blue sky','OK','\r\n');
const restart = m.cmd('R');
m.run(8650000);
const changed = m.lines.filter(l=>l.cycle>restart);
period(changed,'red',2080000,4);
period(changed,'blue sky',4160000,2);
assert.equal(changed[0].cycle-restart,2080000-8320);
assert.equal(changed[2].cycle-changed[1].cycle,5*8320);
console.log('3. T1, T2, S1, S2, R, пробел в строке, CRLF и фазовый сдвиг.');

const ctl = machine('main');
ctl.cmd('P 35360 35360');
ctl.run(500000);
for (const s of ['P 35359 35359','T1 35361','T2 0','T1 -1','T2 10000000',
  'T1 12x','S1 ','S1 12345','S2 12345678901234567','R ?','P 99999','?']) {
  ctl.cmd(s,'ERR');
}
ctl.run(500000);
period(ctl.lines,'ping',141440,10);
period(ctl.lines,'pong',141440,10);
assert.equal(ctl.lines.filter(l=>l.text==='ERR').length,12);
console.log('4. После 12 ошибок оба периода сохранились, пауз и обрывов строк нет.');

const exact = machine('main');
for (const t of [35360,35361,35362,37439,37440,37441,65536]) {
  const start = exact.cmd('P '+t+' '+t);
  exact.run(1600000);
  const rows = exact.lines.filter(l=>l.cycle>start);
  period(rows,'ping',4*t,5);
  period(rows,'pong',4*t,5);
}
console.log('5. Шаг 4 такта, в том числе 141 440, 141 444 и 141 448 тактов.');

const wide = machine('main');
wide.cmd('P 100000 200000', 'OK', '\n');
wide.cmd('S1 1234567890123456');
wide.cmd('S2 ABCDEFGHIJKLMNOP');
wide.run(2000000);
period(wide.lines,'1234567890123456',400000,4);
period(wide.lines,'ABCDEFGHIJKLMNOP',800000,2);
wide.cmd('P 9999999 9999999');
wide.cmd('P 0000000 9999999','ERR');
console.log('6. По 16 символов, LF и границы числового ввода.');

// 36 и 54 кадра имеют НОД 18. При длине строки 5+2 байта и
// второй строке 4+2 байта помещаются ровно 7+6+5=18 кадров.
const mixed = machine('main');
mixed.cmd('P 74880 112320');
const origin = mixed.cmd('S1 start');
mixed.run(1200000);
mixed.cmd('S1 longer','ERR');
mixed.cmd('P 1000000 1000001','ERR');
mixed.run(1600000);
const trace = mixed.lines.filter(l => l.cycle>origin);
period(trace, 'start', 299520, 9);
period(trace, 'pong', 449280, 6);
assert.equal(trace.find(l=>l.text==='pong').cycle - origin, 449280 + 6*8320);
console.log('7. Периоды в отношении 2 к 3, изменение длины и проверка НОД.');
