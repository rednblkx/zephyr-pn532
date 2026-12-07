#pragma once

#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>

#include <array>

#include "pn532_cxx/transport.hpp"

class ZephyrPn532SpiTransport final : public pn532::Transport {
public:
  explicit ZephyrPn532SpiTransport(const spi_dt_spec &spi) : _spi(spi) {}

  void swReset() override;
  void abort() override;
  pn532::Transaction begin() override;

protected:
  pn532::Status writeChunk(pn532::span<const uint8_t> data) override;
  bool waitReady(uint32_t timeout_ms) override;
  pn532::Status prepareRead() override;
  pn532::Status readChunk(pn532::span<uint8_t> buffer) override;
  void endTransaction() override;

private:
  static constexpr size_t BUFFER_SIZE = 265;
  static constexpr uint8_t CMD_DATA_WRITE = 0x01;
  static constexpr uint8_t CMD_STATUS_READ = 0x02;
  static constexpr uint8_t CMD_DATA_READ = 0x03;

  spi_dt_spec _spi;
  std::array<uint8_t, BUFFER_SIZE> _buffer{};
  bool _bus_locked = false;
  bool _config_logged = false;

  static uint8_t reverseBits(uint8_t value);
  int writeBytes(const uint8_t *data, size_t length);
  void releaseBus();
};
