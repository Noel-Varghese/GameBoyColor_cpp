#pragma once
#include <cstdint>

class MemoryBus;

class SerialPeer {
public:
  virtual ~SerialPeer() = default;
  virtual void send(uint8_t out) = 0;
  virtual bool receive(uint8_t &in) = 0;
  virtual void service(MemoryBus &, uint64_t) {}
};
