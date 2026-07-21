#include "av_crc16.h"

uint16_t av_crc16_ccitt_false(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xFFFFu;

    /* 空数据允许使用 NULL；非空数据若没有缓冲区则属于调用方错误。 */
    if(data == NULL && length != 0u) {
        return 0u;
    }

    for(size_t i = 0; i < length; ++i) {
        /* CCITT-FALSE 不反射输入，因此每个字节从 CRC 高位进入。 */
        crc ^= (uint16_t)data[i] << 8;

        for(unsigned int bit = 0; bit < 8u; ++bit) {
            if((crc & 0x8000u) != 0u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }

    return crc;
}
