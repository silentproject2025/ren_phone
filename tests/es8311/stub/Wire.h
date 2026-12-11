// Stub Wire: ES8311 palsu dgn file register 256 byte.
#pragma once
#include <stdint.h>
struct StubWire {
  uint8_t regs[256]; int curReg = 0; int pendingAddr = 0; bool failWrites = false; int writesDone = 0; int nbyte = 0; int rdLeft = 0;
  uint8_t rdReg = 0;
  void beginTransmission(uint8_t a) { pendingAddr = a; nbyte = 0; }
  size_t write(uint8_t b) { if (nbyte == 0) curReg = b; else regs[curReg & 0xFF] = b; nbyte++; return 1; }
  uint8_t endTransmission(bool stop = true) { if (pendingAddr != 0x18) return 2; if (failWrites) return 4; if (nbyte >= 2) writesDone++; (void)stop; rdReg = (uint8_t)curReg; return 0; }
  int requestFrom(int a, int n) { if (a != 0x18) return 0; rdLeft = n; return n; }
  int available() { return rdLeft; }
  int read() { if (rdLeft <= 0) return -1; rdLeft--; return regs[rdReg]; }
};
extern StubWire Wire;
