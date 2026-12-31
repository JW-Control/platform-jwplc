/*
 SPI.cpp - SPI library for esp8266

 Copyright (c) 2015 Hristo Gochkov. All rights reserved.
 This file is part of the esp8266 core for Arduino environment.

 This library is free software; you can redistribute it and/or
 modify it under the terms of the GNU Lesser General Public
 License as published by the Free Software Foundation; either
 version 2.1 of the License, or (at your option) any later version.

 This library is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 Lesser General Public License for more details.

 You should have received a copy of the GNU Lesser General Public
 License along with this library; if not, write to the Free Software
 Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "SPI.h"
#include "jwplc_pin_guard.h"
#if SOC_GPSPI_SUPPORTED

#include "io_pin_remap.h"
#include "esp32-hal-log.h"

#if CONFIG_IDF_TARGET_ESP32
#include "soc/spi_struct.h"
#endif

#if JWPLC_SPI_PROFILE_FIFO_REUSE_CHUNKS
static JWPLCSpiFifoReuseChunkProfile jwplcFifoReuseChunkProfile;
#endif

#if CONFIG_IDF_TARGET_ESP32
// esp32-hal-spi.h intentionally keeps spi_t opaque. In the matching Arduino
// core used by this package, the first member of spi_t is the SPI device
// register pointer. This prefix mirrors only that stable first member so the
// JWPLC read-only experiment can access the FIFO without changing the core.
struct JWPLCSpiBusPrefix {
  volatile spi_dev_t *dev;
};

static void jwplcSpiReadBytesReuseFifoNL(
  spi_t *spi,
  uint8_t *out,
  uint32_t len
) {
  if (!spi || !out || len == 0) {
    return;
  }

  volatile spi_dev_t *dev =
    reinterpret_cast<JWPLCSpiBusPrefix *>(spi)->dev;

#if JWPLC_SPI_FIFO_REUSE_DLEN_CACHE
  // P4.1: cache only within this helper invocation. No state survives to
  // another SPI transaction or peripheral owner.
  uint32_t programmedLen = 0U;
#endif

  while (len) {
#if JWPLC_SPI_PROFILE_FIFO_REUSE_CHUNKS
    const uint32_t chunkStartedUs = micros();
#endif
    const uint32_t c_len = (len > 64U) ? 64U : len;
    const uint32_t c_longs = (c_len + 3U) >> 2;

#if JWPLC_SPI_FIFO_REUSE_DLEN_CACHE
    if (c_len != programmedLen) {
      dev->mosi_dlen.usr_mosi_dbitlen = (c_len * 8U) - 1U;
      dev->miso_dlen.usr_miso_dbitlen = (c_len * 8U) - 1U;
      programmedLen = c_len;
    }
#else
    dev->mosi_dlen.usr_mosi_dbitlen = (c_len * 8U) - 1U;
    dev->miso_dlen.usr_miso_dbitlen = (c_len * 8U) - 1U;
#endif

#if JWPLC_SPI_PROFILE_FIFO_REUSE_CHUNKS
    const uint32_t setupFinishedUs = micros();
#endif

    // Deliberately do not preload data_buf[].
    // During W5500 read payload clocks, MOSI is don't-care. The FIFO may
    // therefore transmit whatever it already contains while MISO is sampled.
    dev->cmd.usr = 1;
    while (dev->cmd.usr) {
    }

#if JWPLC_SPI_PROFILE_FIFO_REUSE_CHUNKS
    const uint32_t wireWaitFinishedUs = micros();
#endif

    uint32_t *result = reinterpret_cast<uint32_t *>(out);

#if JWPLC_SPI_FIFO_REUSE_COPY_OUT_64
    if (c_len == 64U) {
      result[0] = dev->data_buf[0];
      result[1] = dev->data_buf[1];
      result[2] = dev->data_buf[2];
      result[3] = dev->data_buf[3];
      result[4] = dev->data_buf[4];
      result[5] = dev->data_buf[5];
      result[6] = dev->data_buf[6];
      result[7] = dev->data_buf[7];
      result[8] = dev->data_buf[8];
      result[9] = dev->data_buf[9];
      result[10] = dev->data_buf[10];
      result[11] = dev->data_buf[11];
      result[12] = dev->data_buf[12];
      result[13] = dev->data_buf[13];
      result[14] = dev->data_buf[14];
      result[15] = dev->data_buf[15];
    } else
#endif
    if (c_len & 3U) {
      for (uint32_t i = 0; i + 1U < c_longs; ++i) {
        result[i] = dev->data_buf[i];
      }

      const uint32_t lastData = dev->data_buf[c_longs - 1U];
      uint8_t *lastOut8 =
        reinterpret_cast<uint8_t *>(&result[c_longs - 1U]);
      const uint8_t *lastData8 =
        reinterpret_cast<const uint8_t *>(&lastData);

      for (uint32_t i = 0; i < (c_len & 3U); ++i) {
        lastOut8[i] = lastData8[i];
      }
    } else {
      for (uint32_t i = 0; i < c_longs; ++i) {
        result[i] = dev->data_buf[i];
      }
    }

#if JWPLC_SPI_PROFILE_FIFO_REUSE_CHUNKS
    const uint32_t copyOutFinishedUs = micros();
#endif

    out += c_len;
    len -= c_len;

#if JWPLC_SPI_PROFILE_FIFO_REUSE_CHUNKS
    const uint32_t chunkFinishedUs = micros();
    const uint32_t setupUs = setupFinishedUs - chunkStartedUs;
    const uint32_t wireWaitUs =
      wireWaitFinishedUs - setupFinishedUs;
    const uint32_t copyOutUs =
      copyOutFinishedUs - wireWaitFinishedUs;
    const uint32_t accountedUs = setupUs + wireWaitUs + copyOutUs;
    const uint32_t chunkUs = chunkFinishedUs - chunkStartedUs;

    ++jwplcFifoReuseChunkProfile.chunkCount;
    jwplcFifoReuseChunkProfile.bytes += c_len;
    jwplcFifoReuseChunkProfile.setupTotalUs += setupUs;
    jwplcFifoReuseChunkProfile.wireWaitTotalUs += wireWaitUs;
    jwplcFifoReuseChunkProfile.copyOutTotalUs += copyOutUs;
    jwplcFifoReuseChunkProfile.otherTotalUs +=
      chunkUs > accountedUs ? chunkUs - accountedUs : 0U;
#endif
  }
}
#endif

#if !CONFIG_DISABLE_HAL_LOCKS
#define SPI_PARAM_LOCK() \
  do {                   \
  } while (xSemaphoreTake(paramLock, portMAX_DELAY) != pdPASS)
#define SPI_PARAM_UNLOCK() xSemaphoreGive(paramLock)
#else
#define SPI_PARAM_LOCK()
#define SPI_PARAM_UNLOCK()
#endif

SPIClass::SPIClass(uint8_t spi_bus)
  : _spi_num(spi_bus), _spi(NULL), _use_hw_ss(false), _sck(-1), _miso(-1), _mosi(-1), _ss(-1), _div(0), _freq(1000000), _inTransaction(false)
#if !CONFIG_DISABLE_HAL_LOCKS
    ,
    paramLock(NULL) {
  if (paramLock == NULL) {
    paramLock = xSemaphoreCreateMutex();
    if (paramLock == NULL) {
      log_e("xSemaphoreCreateMutex failed");
      return;
    }
  }
}
#else
{
}
#endif

SPIClass::~SPIClass() {
  end();
#if !CONFIG_DISABLE_HAL_LOCKS
  if (paramLock != NULL) {
    vSemaphoreDelete(paramLock);
    paramLock = NULL;
  }
#endif
}

bool SPIClass::begin(int8_t sck, int8_t miso, int8_t mosi, int8_t ss) {
  if (_spi) {
    return true;
  }

  // JWPLC v3: antes de tocar el bus, que ya usan la pantalla, la FRAM o el W5500.
  JWPLC_BUS_PIN_CHECK(sck, ESP32_BUS_TYPE_SPI_MASTER_SCK, _spi_num, "SPI.begin()", false);
  JWPLC_BUS_PIN_CHECK(miso, ESP32_BUS_TYPE_SPI_MASTER_MISO, _spi_num, "SPI.begin()", false);
  JWPLC_BUS_PIN_CHECK(mosi, ESP32_BUS_TYPE_SPI_MASTER_MOSI, _spi_num, "SPI.begin()", false);

  if (!_div) {
    _div = spiFrequencyToClockDiv(NULL, _freq);
  }

  _spi = spiStartBus(_spi_num, _div, SPI_MODE0, SPI_MSBFIRST);
  if (!_spi) {
    log_e("SPI bus %d start failed.", _spi_num);
    return false;
  }

#if defined(CONFIG_IDF_TARGET_ESP32P4)
  // ESP32P4: Ensure the divider and clock source info are recalculated and stored correctly.
  uint32_t recalculated_div = spiFrequencyToClockDiv(_spi, _freq);
  if (recalculated_div != _div) {
    // Update divider and clock source info if changed
    _div = recalculated_div;
    spiSetClockDiv(_spi, _div);
  } else {
    // Store correct clock source info
    _div = recalculated_div;
  }
#endif

  if (sck == -1 && miso == -1 && mosi == -1 && ss == -1) {
#if CONFIG_IDF_TARGET_ESP32
    _sck = (_spi_num == VSPI) ? SCK : 14;
    _miso = (_spi_num == VSPI) ? MISO : 12;
    _mosi = (_spi_num == VSPI) ? MOSI : 13;
    _ss = (_spi_num == VSPI) ? SS : 15;
#elif CONFIG_IDF_TARGET_ESP32S2 || CONFIG_IDF_TARGET_ESP32S3
    _sck = (_spi_num == FSPI) ? SCK : -1;
    _miso = (_spi_num == FSPI) ? MISO : -1;
    _mosi = (_spi_num == FSPI) ? MOSI : -1;
    _ss = (_spi_num == FSPI) ? SS : -1;
#else
    _sck = SCK;
    _miso = MISO;
    _mosi = MOSI;
    _ss = SS;
#endif
  } else {
    _sck = sck;
    _miso = miso;
    _mosi = mosi;
    _ss = ss;
  }

  if (!spiAttachSCK(_spi, _sck)) {
    goto err;
  }
  if (_miso >= 0 && !spiAttachMISO(_spi, _miso)) {
    goto err;
  }
  if (_mosi >= 0 && !spiAttachMOSI(_spi, _mosi)) {
    goto err;
  }
  return true;

err:
  log_e("Attaching pins to SPI failed.");
  return false;
}

void SPIClass::end() {
  if (!_spi) {
    return;
  }
  spiDetachSCK(_spi);
  spiDetachMISO(_spi);
  spiDetachMOSI(_spi);
  setHwCs(false);
  if (spiGetClockDiv(_spi) != 0) {
    spiStopBus(_spi);
  }
  _spi = NULL;
}

void SPIClass::setHwCs(bool use) {
  if (_ss < 0) {
    return;
  }
  if (use && !_use_hw_ss) {
    spiAttachSS(_spi, 0, _ss);
    spiSSEnable(_spi);
  } else if (!use && _use_hw_ss) {
    spiSSDisable(_spi);
    spiDetachSS(_spi);
  }
  _use_hw_ss = use;
}

void SPIClass::setSSInvert(bool invert) {
  if (_spi) {
    spiSSInvert(_spi, invert);
  }
}

void SPIClass::setFrequency(uint32_t freq) {
  SPI_PARAM_LOCK();
  //check if last freq changed
  uint32_t cdiv = spiGetClockDiv(_spi);
  if (_freq != freq || _div != cdiv) {
    _freq = freq;
    _div = spiFrequencyToClockDiv(_spi, _freq);
    spiSetClockDiv(_spi, _div);
  }
  SPI_PARAM_UNLOCK();
}

void SPIClass::setClockDivider(uint32_t clockDiv) {
  SPI_PARAM_LOCK();
  _div = clockDiv;
  spiSetClockDiv(_spi, _div);
  SPI_PARAM_UNLOCK();
}

uint32_t SPIClass::getClockDivider() {
  return spiGetClockDiv(_spi);
}

void SPIClass::setDataMode(uint8_t dataMode) {
  spiSetDataMode(_spi, dataMode);
}

void SPIClass::setBitOrder(uint8_t bitOrder) {
  spiSetBitOrder(_spi, bitOrder);
}

void SPIClass::beginTransaction(SPISettings settings) {
  SPI_PARAM_LOCK();
  //check if last freq changed
  uint32_t cdiv = spiGetClockDiv(_spi);
  if (_freq != settings._clock || _div != cdiv) {
    _freq = settings._clock;
    _div = spiFrequencyToClockDiv(_spi, _freq);
  }
  spiTransaction(_spi, _div, settings._dataMode, settings._bitOrder);
  _inTransaction = true;
}

void SPIClass::endTransaction() {
  if (_inTransaction) {
    _inTransaction = false;
    spiEndTransaction(_spi);
    SPI_PARAM_UNLOCK();  // <-- Im not sure should it be here or right after spiTransaction()
  }
}

void SPIClass::write(uint8_t data) {
  if (_inTransaction) {
    return spiWriteByteNL(_spi, data);
  }
  spiWriteByte(_spi, data);
}

uint8_t SPIClass::transfer(uint8_t data) {
  if (_inTransaction) {
    return spiTransferByteNL(_spi, data);
  }
  return spiTransferByte(_spi, data);
}

void SPIClass::write16(uint16_t data) {
  if (_inTransaction) {
    return spiWriteShortNL(_spi, data);
  }
  spiWriteWord(_spi, data);
}

uint16_t SPIClass::transfer16(uint16_t data) {
  if (_inTransaction) {
    return spiTransferShortNL(_spi, data);
  }
  return spiTransferWord(_spi, data);
}

void SPIClass::write32(uint32_t data) {
  if (_inTransaction) {
    return spiWriteLongNL(_spi, data);
  }
  spiWriteLong(_spi, data);
}

uint32_t SPIClass::transfer32(uint32_t data) {
  if (_inTransaction) {
    return spiTransferLongNL(_spi, data);
  }
  return spiTransferLong(_spi, data);
}

void SPIClass::transferBits(uint32_t data, uint32_t *out, uint8_t bits) {
  if (_inTransaction) {
    return spiTransferBitsNL(_spi, data, out, bits);
  }
  spiTransferBits(_spi, data, out, bits);
}

/**
 * @param data uint8_t *
 * @param size uint32_t
 */
void SPIClass::writeBytes(const uint8_t *data, uint32_t size) {
  if (_inTransaction) {
    return spiWriteNL(_spi, data, size);
  }
  spiSimpleTransaction(_spi);
  spiWriteNL(_spi, data, size);
  spiEndTransaction(_spi);
}

void SPIClass::transfer(void *data, uint32_t size) {
  transferBytes((const uint8_t *)data, (uint8_t *)data, size);
}

/**
 * @param data void *
 * @param size uint32_t
 */
void SPIClass::writePixels(const void *data, uint32_t size) {
  if (_inTransaction) {
    return spiWritePixelsNL(_spi, data, size);
  }
  spiSimpleTransaction(_spi);
  spiWritePixelsNL(_spi, data, size);
  spiEndTransaction(_spi);
}

/**
 * @param data uint8_t * data buffer. can be NULL for Read Only operation
 * @param out  uint8_t * output buffer. can be NULL for Write Only operation
 * @param size uint32_t
 */
void SPIClass::transferBytes(const uint8_t *data, uint8_t *out, uint32_t size) {
  if (_inTransaction) {
    return spiTransferBytesNL(_spi, data, out, size);
  }
  spiTransferBytes(_spi, data, out, size);
}

void SPIClass::jwplcReadBytesReuseFifo(uint8_t *out, uint32_t size) {
#if CONFIG_IDF_TARGET_ESP32
  if (_inTransaction) {
    return jwplcSpiReadBytesReuseFifoNL(_spi, out, size);
  }

  spiSimpleTransaction(_spi);
  jwplcSpiReadBytesReuseFifoNL(_spi, out, size);
  spiEndTransaction(_spi);
#else
  // Keep the helper source-compatible on future JWPLC targets. The
  // optimization is intentionally classic-ESP32-only until separately
  // qualified on those targets.
  transferBytes(nullptr, out, size);
#endif
}

#if JWPLC_SPI_PROFILE_FIFO_REUSE_CHUNKS
void SPIClass::jwplcResetReadBytesReuseFifoProfile() {
  SPI_PARAM_LOCK();
  jwplcFifoReuseChunkProfile = JWPLCSpiFifoReuseChunkProfile();
  SPI_PARAM_UNLOCK();
}

JWPLCSpiFifoReuseChunkProfile
SPIClass::jwplcGetReadBytesReuseFifoProfile() {
  SPI_PARAM_LOCK();
  const JWPLCSpiFifoReuseChunkProfile snapshot =
    jwplcFifoReuseChunkProfile;
  SPI_PARAM_UNLOCK();
  return snapshot;
}
#endif

/**
 * @param data uint8_t *
 * @param size uint8_t  max for size is 64Byte
 * @param repeat uint32_t
 */
void SPIClass::writePattern(const uint8_t *data, uint8_t size, uint32_t repeat) {
  if (size > 64) {
    return;  //max Hardware FIFO
  }

  uint32_t byte = (size * repeat);
  uint8_t r = (64 / size);
  const uint8_t max_bytes_FIFO = r * size;  // Max number of whole patterns (in bytes) that can fit into the hardware FIFO

  while (byte) {
    if (byte > max_bytes_FIFO) {
      writePattern_(data, size, r);
      byte -= max_bytes_FIFO;
    } else {
      writePattern_(data, size, (byte / size));
      byte = 0;
    }
  }
}

void SPIClass::writePattern_(const uint8_t *data, uint8_t size, uint8_t repeat) {
  uint8_t bytes = (size * repeat);
  uint8_t buffer[64];
  uint8_t *bufferPtr = &buffer[0];
  const uint8_t *dataPtr;
  uint8_t dataSize = bytes;
  for (uint8_t i = 0; i < repeat; i++) {
    dataSize = size;
    dataPtr = data;
    while (dataSize--) {
      *bufferPtr = *dataPtr;
      dataPtr++;
      bufferPtr++;
    }
  }

  writeBytes(&buffer[0], bytes);
}

#if CONFIG_IDF_TARGET_ESP32
SPIClass SPI(VSPI);
#else
SPIClass SPI(FSPI);
#if defined(JWPLC_BASIC_V3)
SPIClass JWPLC_SPI_PANEL(HSPI);
#endif
#endif

#endif /* SOC_GPSPI_SUPPORTED */
