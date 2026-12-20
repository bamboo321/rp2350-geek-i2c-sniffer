#!/usr/bin/env python3
"""i2c_sniff.pio / scl_period.pio を PC 上で検証するテスト。

pioasm が出す 16 ビット命令をそのままエミュレートし(1 命令 1 サイクル、
GPIO 入力は 2 サイクルの同期遅延つき)、I2C の波形を流して出力ワードを比べる。

    python3 tests/pio_sim.py <pioasm のパス>
"""
import random
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
START, STOP = 0xFFFFFFFF, 0xFFFFFFFE
M32 = 0xFFFFFFFF


def assemble(pioasm, name):
    out = subprocess.run([pioasm, "-o", "hex", str(ROOT / "src" / name)],
                         check=True, capture_output=True, text=True).stdout
    return [int(l, 16) for l in out.split()]


def label_offset(pioasm, name, label):
    """public ラベルの位置を pioasm の C 出力から読む"""
    out = subprocess.run([pioasm, "-o", "c-sdk", str(ROOT / "src" / name)],
                         check=True, capture_output=True, text=True).stdout
    prog = name.split(".")[0]
    for line in out.splitlines():
        if line.startswith(f"#define {prog}_offset_{label} "):
            return int(line.split()[2].rstrip("u"))
    raise KeyError(label)


ENTRY = 0


class SM:
    """使う命令だけを実装した PIO ステートマシン(RP2040)"""

    def __init__(self, prog, jmp_pin_bit, autopush=None, in_shift_left=True,
                 out_shift_right=True, sync_delay=2, entry=0):
        self.prog = prog
        self.pc = entry
        self.x = self.y = 0
        self.isr = self.isr_cnt = 0
        self.osr = 0
        self.osr_cnt = 32
        self.autopush = autopush
        self.in_left = in_shift_left
        self.out_right = out_shift_right
        self.jmp_pin_bit = jmp_pin_bit   # IN ピン列の何ビット目が JMP ピンか
        self.sync = sync_delay
        self.rx = []

    def _push(self):
        self.rx.append(self.isr & M32)
        self.isr = self.isr_cnt = 0

    def _in(self, val, n):
        n = 32 if n == 0 else n
        mask = (1 << n) - 1 if n < 32 else M32
        if self.in_left:
            self.isr = ((self.isr << n) | (val & mask)) & M32 if n < 32 else val & M32
        else:
            self.isr = ((self.isr >> n) | ((val & mask) << (32 - n))) & M32 if n < 32 else val & M32
        self.isr_cnt = min(32, self.isr_cnt + n)
        if self.autopush and self.isr_cnt >= self.autopush:
            self._push()

    def step(self, pins):
        """1 サイクル進める。pins は同期遅延を経た IN ピン列(int)。"""
        ins = self.prog[self.pc]
        op = ins >> 13
        delay = (ins >> 8) & 0x1F
        assert delay == 0, "delay/side-set は未対応"
        nxt = (self.pc + 1) % len(self.prog)
        if op == 0:  # JMP
            cond = (ins >> 5) & 7
            addr = ins & 0x1F
            if cond == 0:
                take = True
            elif cond == 1:
                take = self.x == 0
            elif cond == 2:
                take = self.x != 0
                self.x = (self.x - 1) & M32
            elif cond == 6:
                take = bool((pins >> self.jmp_pin_bit) & 1)
            else:
                raise NotImplementedError(f"jmp cond {cond}")
            self.pc = addr if take else nxt
        elif op == 1:  # WAIT
            pol = (ins >> 7) & 1
            src = (ins >> 5) & 3
            idx = ins & 0x1F
            assert src == 1, "wait pin 以外は未対応"
            if ((pins >> idx) & 1) == pol:
                self.pc = nxt
        elif op == 2:  # IN
            src = (ins >> 5) & 7
            n = ins & 0x1F
            val = {0: pins, 1: self.x, 2: self.y, 3: 0}[src]
            self._in(val, n)
            self.pc = nxt
        elif op == 3:  # OUT
            dst = (ins >> 5) & 7
            n = ins & 0x1F or 32
            assert self.out_right
            val = self.osr & ((1 << n) - 1)
            self.osr >>= n
            self.osr_cnt = min(32, self.osr_cnt + n)
            if dst == 1:
                self.x = val
            elif dst == 2:
                self.y = val
            elif dst != 3:
                raise NotImplementedError(f"out dst {dst}")
            self.pc = nxt
        elif op == 4:  # PUSH/PULL
            assert not (ins >> 7) & 1, "pull は未対応"
            if_full = (ins >> 6) & 1
            if not if_full or (self.autopush and self.isr_cnt >= self.autopush):
                self._push()   # FIFO は無限とみなす(block/noblock とも止まらない)
            self.pc = nxt
        elif op == 5:  # MOV
            dst = (ins >> 5) & 7
            mop = (ins >> 3) & 3
            src = ins & 7
            val = {0: pins, 1: self.x, 2: self.y, 3: 0, 6: self.isr, 7: self.osr}[src]
            if mop == 1:
                val = ~val & M32
            elif mop != 0:
                raise NotImplementedError("bit-reverse")
            if dst == 1:
                self.x = val
            elif dst == 2:
                self.y = val
            elif dst == 6:
                self.isr, self.isr_cnt = val, 0
            elif dst == 7:
                self.osr, self.osr_cnt = val, 0
            else:
                raise NotImplementedError(f"mov dst {dst}")
            self.pc = nxt
        else:
            raise NotImplementedError(f"op {op}")


class Bus:
    """I2C の波形をサイクル単位で作る。各サンプルは (sda, scl)。"""

    def __init__(self, t_low, t_high, t_hd=30, t_su=20, t_buf=None, jitter=0, rng=None):
        self.t_low, self.t_high, self.t_hd, self.t_su = t_low, t_high, t_hd, t_su
        self.t_buf = t_buf if t_buf is not None else t_high
        self.jitter = jitter
        self.rng = rng or random.Random(0)
        self.sda = self.scl = 1
        self.samples = []
        self.expect = []

    def _j(self, t):
        return max(0, t + (self.rng.randint(-self.jitter, self.jitter) if self.jitter else 0))

    def hold(self, n):
        self.samples.extend([(self.sda, self.scl)] * n)

    def _low_phase(self, sda, stretch=0):
        # SCL Low の区間: ホールド時間のあと SDA を変え、残りを待つ
        hd = self._j(self.t_hd)
        self.hold(hd)
        self.sda = sda
        self.hold(max(1, self._j(self.t_low) - hd + stretch))
        self.scl = 1

    def start(self):
        if self.scl == 0:              # Repeated START
            self._low_phase(1)
            self.hold(self._j(self.t_high))
        else:
            self.hold(self._j(self.t_buf))
        self.sda = 0
        self.hold(self._j(self.t_high))
        self.scl = 0
        self.expect.append(START)

    def stop(self):
        self._low_phase(0)
        self.hold(self._j(self.t_high))
        self.sda = 1
        self.hold(self._j(self.t_buf))
        self.expect.append(STOP)

    def bit(self, b, stretch=0):
        self._low_phase(b, stretch)
        self.hold(self._j(self.t_high))
        self.scl = 0

    def byte(self, v, nack=0, stretch=0):
        for i in range(7, -1, -1):
            self.bit((v >> i) & 1, stretch if i == 7 else 0)
        self.bit(nack)
        self.expect.append((v << 1) | nack)

    def idle(self, n):
        self.hold(n)


def run_sniffer(prog, samples, noise=True, seed=1):
    sm = SM(prog, jmp_pin_bit=0, autopush=9, entry=ENTRY)
    rng = random.Random(seed)
    delay = [(1, 1)] * sm.sync
    stream = delay + samples + [(1, 1)] * 200
    for sda, scl in stream:
        hi = (rng.getrandbits(30) << 2) if noise else 0   # 他の GPIO はでたらめ
        sm.step(hi | (scl << 1) | sda)
    return sm.rx


def fmt(words):
    out = []
    for w in words:
        out.append("S" if w == START else "P" if w == STOP else f"{w >> 1:02X}{'-' if w & 1 else '+'}")
    return " ".join(out)


def transaction_set(bus, rng):
    # 書き込み、Sr 付きの読み出し、アドレス NACK、長い書き込み
    bus.start(); bus.byte(0x50 << 1); bus.byte(0x10); bus.byte(0xA5); bus.byte(0x5A); bus.stop()
    bus.start(); bus.byte(0x50 << 1); bus.byte(0x10)
    bus.start(); bus.byte((0x50 << 1) | 1); bus.byte(0xA5); bus.byte(0x5A, nack=1); bus.stop()
    bus.start(); bus.byte(0x3C << 1, nack=1); bus.stop()
    bus.start(); bus.byte(0x76 << 1)
    for _ in range(20):
        bus.byte(rng.randrange(256))
    bus.stop()
    # STOP の直後に START (SCL は High のまま)
    bus.start(); bus.byte(0x00); bus.stop()
    bus.start(); bus.byte(0xFF, nack=1); bus.stop()


CASES = {
    # 名前: (t_low, t_high, t_hd, t_su, t_buf, jitter)  単位は 125MHz のサイクル
    "100kHz":            (625, 625, 38, 32, 600, 0),
    "400kHz":            (163, 150, 38, 13, 163, 0),
    "1MHz (Fm+)":        (63, 62, 15, 7, 63, 0),
    "ホールド時間 0":    (163, 150, 0, 13, 163, 0),
    "ホールド時間 1":    (163, 150, 1, 13, 163, 0),
    "STOP直後のSTART":   (163, 150, 38, 13, 2, 0),
    "揺らぎあり 400kHz": (163, 150, 20, 13, 100, 15),
}


def main():
    pioasm = sys.argv[1] if len(sys.argv) > 1 else "pioasm"
    global ENTRY
    sniff = assemble(pioasm, "i2c_sniff.pio")
    ENTRY = label_offset(pioasm, "i2c_sniff.pio", "entry")
    period = assemble(pioasm, "scl_period.pio")
    assert len(sniff) <= 32 and len(period) <= 32
    fails = 0

    def check(name, got, exp):
        nonlocal fails
        ok = got == exp
        fails += not ok
        print(f"[{'OK ' if ok else 'NG '}] {name}")
        if not ok:
            print("   期待:", fmt(exp))
            print("   実際:", fmt(got))

    for name, (tl, th, thd, tsu, tbuf, jit) in CASES.items():
        rng = random.Random(name)
        bus = Bus(tl, th, thd, tsu, tbuf, jit, rng)
        bus.idle(50)
        transaction_set(bus, rng)
        check(name, run_sniffer(sniff, bus.samples), bus.expect)

    # クロックストレッチ(SCL Low を長く伸ばす)
    bus = Bus(163, 150)
    bus.idle(50)
    bus.start(); bus.byte(0x50 << 1); bus.byte(0x12, stretch=5000); bus.byte(0x34, stretch=20000); bus.stop()
    check("クロックストレッチ", run_sniffer(sniff, bus.samples), bus.expect)

    # 途中から観測を始めた場合: 最初の START より後が一致すればよい
    bus = Bus(163, 150)
    bus.idle(50)
    bus.start(); bus.byte(0x50 << 1); bus.byte(0xAA); bus.byte(0x55); bus.stop()
    first = bus.expect[:]
    bus.start(); bus.byte(0x20 << 1); bus.byte(0x01); bus.stop()
    cut = len(bus.samples) // 0x3 + 777          # 1 つ目のトランザクションの途中
    got = run_sniffer(sniff, bus.samples[cut:])
    tail = bus.expect[len(first):]
    got_tail = got[got.index(START):] if START in got else got
    check("途中から観測", got_tail, tail)

    # ランダムなトランザクションを大量に(速度もばらばら)
    rng = random.Random(1234)
    ok_all = True
    for i in range(40):
        tl = rng.randint(40, 700)
        bus = Bus(tl, rng.randint(40, 700), rng.randint(0, 40), rng.randint(5, 30),
                  rng.randint(2, 300), rng.randint(0, 10), rng)
        bus.idle(20)
        for _ in range(rng.randint(1, 4)):
            bus.start(); bus.byte(rng.randrange(256), nack=rng.random() < 0.2)
            for _ in range(rng.randint(0, 6)):
                if rng.random() < 0.15:
                    bus.start(); bus.byte(rng.randrange(256))
                bus.byte(rng.randrange(256), nack=rng.random() < 0.1)
            bus.stop()
        got = run_sniffer(sniff, bus.samples, seed=i)
        if got != bus.expect:
            ok_all = False
            check(f"ランダム #{i}", got, bus.expect)
            break
    if ok_all:
        print("[OK ] ランダム 40 パターン")
    fails += not ok_all

    # SCL 周期の測定: 周期 ≒ 2n + 4 サイクル
    for tl, th in [(625, 625), (163, 150), (63, 62)]:
        sm = SM(period, jmp_pin_bit=0)
        wave = [1] * 10
        for _ in range(6):
            wave += [0] * tl + [1] * th
        for s in [1, 1] + wave:
            sm.step(s)
        est = [2 * n + 4 for n in sm.rx][1:]   # 最初の 1 回は起点がずれるので捨てる
        ok = len(est) >= 4 and all(abs(e - (tl + th)) <= 2 for e in est)
        fails += not ok
        print(f"[{'OK ' if ok else 'NG '}] SCL 周期 {tl + th} サイクル -> 推定 {est}")

    print("失敗:", fails)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
