#pragma once

#include <array>

#include "Colour.h"

class ScreenByte
{
public:
    ScreenByte(uint32_t mode) : m_byte(0),m_offset(0),m_mode(mode) {}
    ScreenByte() = delete;
    ~ScreenByte() {}

    static constexpr std::array<uint8_t, 2> twoColourModeValues      = { 0, 1 };
    static constexpr std::array<uint8_t, 4> fourColourModeValues     = { 0x00, 0x01, 0x10, 0x11 };
    static constexpr std::array<uint8_t, 16> sixteenColourModeValues = { 0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15,
                                                                         0x40, 0x41, 0x44, 0x45, 0x50, 0x51, 0x54, 0x55 };

    bool addPixel(uint8_t pixelValue)
    {
        if (pixelValue >= Colour::getNumberOfColoursForMode(m_mode))
        {
            throw std::runtime_error("Pixel value too high for this mode");
        }

        switch (m_mode)
        {
        case 0:
        case 4:
            m_byte |= twoColourModeValues[pixelValue];
            break;

        case 1:
        case 5:
            m_byte |= fourColourModeValues[pixelValue];
            break;

        case 2:
            m_byte |= sixteenColourModeValues[pixelValue];
            break;

        default:
            throw std::runtime_error("Bad mode");
        }

        if (++m_offset == getPixelsPerByte())
        {
            m_offset = 0;

            return true;
        }
        else
        {
            m_byte <<= 1;

            return false;
        }
    }

    bool isEmpty() const
    {
        return (m_offset==0);
    }

    uint8_t readByte()
    {
        uint8_t r = m_byte;
        m_byte    = 0;
        m_offset  = 0;

        return r;
    }

    uint32_t getPixelsPerByte() const
    {
        return Colour::getPixelsPerByteForMode(m_mode);
    }

private:
    uint8_t m_byte;
    uint32_t m_offset;
    uint32_t m_mode;
};
