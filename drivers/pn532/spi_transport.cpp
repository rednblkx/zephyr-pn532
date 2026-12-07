#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(pn532_spi_transport,
                    CONFIG_PN532_SPI_TRANSPORT_LOG_LEVEL);

#include <pn532_zephyr/spi_transport.hpp>

#include <errno.h>

/* PL022 lacks LSB-first support, so reverse bytes before and after each transfer. */
uint8_t ZephyrPn532SpiTransport::reverseBits(uint8_t value) {
  value = static_cast<uint8_t>((value >> 4) | (value << 4));
  value = static_cast<uint8_t>(((value & 0xCC) >> 2) | ((value & 0x33) << 2));
  return static_cast<uint8_t>(((value & 0xAA) >> 1) | ((value & 0x55) << 1));
}

int ZephyrPn532SpiTransport::writeBytes(const uint8_t *data, size_t length) {
  if (length > _buffer.size()) {
    return -EINVAL;
  }

  LOG_HEXDUMP_DBG(data, length, "PN532 SPI TX logical");
  for (size_t i = 0; i < length; ++i) {
    _buffer[i] = reverseBits(data[i]);
  }
  LOG_HEXDUMP_DBG(_buffer.data(), length, "PN532 SPI TX wire-order bytes");

  spi_buf tx_buffer{_buffer.data(), length};
  spi_buf_set tx_buffers{&tx_buffer, 1};
  const int ret = spi_write_dt(&_spi, &tx_buffers);
  LOG_DBG("spi_write len=%u ret=%d cs_hold=%u bus_lock=%u",
          static_cast<unsigned int>(length), ret,
          (_spi.config.operation & SPI_HOLD_ON_CS) != 0,
          (_spi.config.operation & SPI_LOCK_ON) != 0);
  return ret;
}

void ZephyrPn532SpiTransport::releaseBus() {
  if (_bus_locked) {
    const int ret = spi_release_dt(&_spi);
    if (ret < 0) {
      LOG_ERR("Failed to release SPI bus (%d)", ret);
    } else {
      LOG_DBG("SPI bus released; chip select deasserted");
    }
    _bus_locked = false;
  }
}

void ZephyrPn532SpiTransport::swReset() {
  abort();
}

void ZephyrPn532SpiTransport::abort() {
  releaseBus();
  LOG_INF("Sending PN532 SPI abort frame");

  const uint8_t abort_frame[] = {CMD_DATA_WRITE, 0x00, 0x00, 0xFF,
                                 0x00, 0xFF, 0x00};
  _bus_locked = true;
  const int ret = writeBytes(abort_frame, sizeof(abort_frame));
  releaseBus();
  if (ret < 0) {
    LOG_ERR("Failed to abort PN532 SPI transaction (%d)", ret);
  }
}

pn532::Transaction ZephyrPn532SpiTransport::begin() {
  if (!spi_is_ready_dt(&_spi)) {
    LOG_ERR("PN532 SPI bus is not ready");
    return pn532::Transaction(*this, false);
  }

  if (!_config_logged) {
    LOG_INF("PN532 SPI config: bus=%s freq=%uHz operation=0x%x CS=GPIO%u flags=0x%x",
            _spi.bus->name, static_cast<unsigned int>(_spi.config.frequency),
            static_cast<unsigned int>(_spi.config.operation),
            static_cast<unsigned int>(_spi.config.cs.gpio.pin),
            static_cast<unsigned int>(_spi.config.cs.gpio.dt_flags));
    _config_logged = true;
  }

  const uint8_t command = CMD_DATA_WRITE;
  _bus_locked = true;
  const int ret = writeBytes(&command, sizeof(command));
  if (ret < 0) {
    LOG_ERR("Failed to begin PN532 SPI transaction (%d)", ret);
    releaseBus();
    return pn532::Transaction(*this, false);
  }

  return pn532::Transaction(*this, true);
}

pn532::Status
ZephyrPn532SpiTransport::writeChunk(pn532::span<const uint8_t> data) {
  if (!_bus_locked || data.size() > _buffer.size()) {
    return pn532::Status::TRANSPORT_ERROR;
  }

  LOG_HEXDUMP_DBG(data.data(), data.size(), "PN532 SPI TX logical frame");
  const int ret = writeBytes(data.data(), data.size());
  if (ret < 0) {
    LOG_ERR("PN532 SPI write failed (%d)", ret);
    return pn532::Status::TRANSPORT_ERROR;
  }

  return pn532::Status::SUCCESS;
}

bool ZephyrPn532SpiTransport::waitReady(uint32_t timeout_ms) {
  const uint32_t start = k_uptime_get_32();

  do {
    uint8_t tx_data[] = {reverseBits(CMD_STATUS_READ), 0x00};
    uint8_t rx_data[sizeof(tx_data)] = {};
    spi_buf tx_buffer{tx_data, sizeof(tx_data)};
    spi_buf rx_buffer{rx_data, sizeof(rx_data)};
    spi_buf_set tx_buffers{&tx_buffer, 1};
    spi_buf_set rx_buffers{&rx_buffer, 1};

    _bus_locked = true;
    const int ret = spi_transceive_dt(&_spi, &tx_buffers, &rx_buffers);
    const uint8_t status = reverseBits(rx_data[1]);
    LOG_DBG("status poll tx=[%02x %02x] rx-raw=[%02x %02x] rx-logical=[%02x %02x] ret=%d",
            tx_data[0], tx_data[1], rx_data[0], rx_data[1],
            reverseBits(rx_data[0]), status, ret);
    releaseBus();

    if (ret < 0) {
      LOG_ERR("PN532 SPI status read failed (%d)", ret);
      return false;
    }

    if (status == 0x01) {
      LOG_DBG("PN532 SPI ready status: raw=0x%02x logical=0x%02x",
              rx_data[1], status);
      return true;
    }
    if (status != 0x00) {
      LOG_ERR("Invalid PN532 SPI status 0x%02x; check SPI mode, CSN, and MISO",
              static_cast<unsigned int>(status));
      return false;
    }

    k_sleep(K_MSEC(1));
  } while ((k_uptime_get_32() - start) < timeout_ms);

  return false;
}

pn532::Status ZephyrPn532SpiTransport::prepareRead() {
  const uint8_t command = CMD_DATA_READ;
  LOG_DBG("Preparing PN532 SPI data read");
  _bus_locked = true;
  const int ret = writeBytes(&command, sizeof(command));
  if (ret < 0) {
    LOG_ERR("Failed to prepare PN532 SPI read (%d)", ret);
    releaseBus();
    return pn532::Status::TRANSPORT_ERROR;
  }

  return pn532::Status::SUCCESS;
}

pn532::Status ZephyrPn532SpiTransport::readChunk(pn532::span<uint8_t> buffer) {
  if (!_bus_locked || buffer.size() > _buffer.size()) {
    return pn532::Status::TRANSPORT_ERROR;
  }

  spi_buf rx_buffer{_buffer.data(), buffer.size()};
  spi_buf_set rx_buffers{&rx_buffer, 1};
  const int ret = spi_read_dt(&_spi, &rx_buffers);
  if (ret < 0) {
    LOG_ERR("PN532 SPI read failed (%d)", ret);
    return pn532::Status::TRANSPORT_ERROR;
  }

  if (buffer.size() == 6) {
    LOG_HEXDUMP_DBG(_buffer.data(), buffer.size(),
                    "PN532 SPI six-byte RX wire-order");
  }

  LOG_HEXDUMP_DBG(_buffer.data(), buffer.size(), "PN532 SPI RX wire-order bytes");
  for (size_t i = 0; i < buffer.size(); ++i) {
    buffer[i] = reverseBits(_buffer[i]);
  }
  LOG_HEXDUMP_DBG(buffer.data(), buffer.size(), "PN532 SPI RX logical bytes");

  return pn532::Status::SUCCESS;
}

void ZephyrPn532SpiTransport::endTransaction() {
  releaseBus();
}
