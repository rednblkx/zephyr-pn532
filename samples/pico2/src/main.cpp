#include <zephyr/device.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/logging/log.h>
#include <zephyr/kernel.h>

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "pn532_cxx/pn532.hpp"
#include <pn532_zephyr/spi_transport.hpp>

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

namespace {

class ZephyrLogger final : public pn532::Logger {
public:
  void log(pn532::LogLevel level, std::string_view message) override {
    const int length = static_cast<int>(message.size());
    const char *text = message.empty() ? "" : message.data();

    switch (level) {
    case pn532::LogLevel::Error:
      LOG_ERR("%.*s", length, text);
      break;
    case pn532::LogLevel::Warning:
      LOG_WRN("%.*s", length, text);
      break;
    case pn532::LogLevel::Info:
      LOG_INF("%.*s", length, text);
      break;
    case pn532::LogLevel::Debug:
    case pn532::LogLevel::Verbose:
      LOG_DBG("%.*s", length, text);
      break;
    }
  }
};

const spi_dt_spec pn532_spi =
    SPI_DT_SPEC_GET(DT_NODELABEL(pn532),
                    SPI_WORD_SET(8) | SPI_HOLD_ON_CS | SPI_LOCK_ON);

} // namespace

int main() {
  if (!spi_is_ready_dt(&pn532_spi)) {
    LOG_ERR("PN532 SPI device is not ready");
    return 0;
  }

  ZephyrPn532SpiTransport transport(pn532_spi);
  ZephyrLogger logger;
  pn532::Frontend pn532(transport, logger);

  const pn532::Status begin_status = pn532.begin();
  if (begin_status != pn532::Status::SUCCESS) {
    LOG_ERR("PN532 initialization failed (%u)",
            static_cast<unsigned int>(begin_status));
    return 0;
  }

  const auto firmware = pn532.GetFirmwareVersion();
  if (!firmware) {
    LOG_ERR("Failed to read PN532 firmware version");
    return 0;
  }
  LOG_INF("PN532 firmware version: 0x%08x",
          static_cast<unsigned int>(*firmware));

  std::vector<uint8_t> uid;
  std::array<uint8_t, 2> sens_res{};
  uint8_t sel_res = 0;

  while (true) {
    uid.clear();
    const pn532::Status status =
        pn532.InListPassiveTarget(0x00, uid, sens_res, sel_res, 1000);
    if (status == pn532::Status::SUCCESS) {
      LOG_INF("Found NFC target (UID length: %u)",
              static_cast<unsigned int>(uid.size()));
      LOG_HEXDUMP_INF(uid.data(), uid.size(), "NFC UID");
    } else if (status != pn532::Status::NO_TAGS_FOUND &&
               status != pn532::Status::TIMEOUT) {
      LOG_WRN("PN532 polling failed (%u)", static_cast<unsigned int>(status));
    }

    k_sleep(K_MSEC(250));
  }
}

