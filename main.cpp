#include <cstddef>
#include <iostream>
#include <string>
#include <fstream>
#include <sstream>
#include <memory>
#include <chrono>
#include <regex>
#include <set>

#include "Image.h"
#include "ScreenByte.h"

// Build on g++ with -std=c++11
static constexpr char versionString[] = "1.15";

enum class PixelOrder : uint8_t
{
    Line = 1,
    PreshiftedLine,
    PreshiftedUniformLine,
    Block
};

void displayTitle()
{
    std::cout << "png2bbc (version " << versionString << ")" << std::endl;
}

void displayUsage()
{
    std::cout << "A utility to create BBC micro sprites from PNG images" << std::endl << std::endl;
    std::cout << "Usage: " << std::endl;
    std::cout << "        png2bbc [-l | -i] <scriptfile>" << std::endl << std::endl;
    std::cout << "Options:" << std::endl;
    std::cout << "        -l : List outputs from script file (do not build anything)" << std::endl;
    std::cout << "        -i : List inputs to script file (do not build anything)" << std::endl;
}

// Export a NuLA colour palette
void processNulaPalette(const std::shared_ptr<Image> theImage, const std::string& binFile, bool appendMode, std::shared_ptr<std::map<uint32_t, uint8_t>> customColours, uint32_t x, uint32_t y, uint32_t count, uint32_t step, uint32_t startIndex)
{
    std::fstream outFile;
    bool usingFile = !binFile.empty();

    if (usingFile)
    {
        outFile.exceptions(std::fstream::failbit | std::fstream::badbit);
        try
        {
            outFile.open(binFile, appendMode ? (std::ios::app | std::ios::binary) : (std::ios::out | std::ios::binary));
        }
        catch (const std::exception& e)
        {
            std::string msg = "Problem opening file " + binFile + " (does the directory exist?)";
            throw std::runtime_error(msg);
        }
    }

    for (auto i = 0u; i < count; ++i)
    {
        auto thisX = x + (i * step);
        auto pixel = theImage->getPixelRGB(thisX, y);

        uint8_t red = pixel >> 16;
        uint8_t green = (pixel >> 8) & 0xff;
        uint8_t blue = pixel & 0xff;
        uint8_t firstByte = ((i+startIndex) << 4) | static_cast<uint8_t>((red / 255.0) * 15);
        uint8_t secondByte = static_cast<uint8_t>((green / 255.0) * 15) << 4 | static_cast<uint8_t>((blue / 255.0) * 15);

        if (customColours->count(pixel) != 0)
        {
            throw std::runtime_error("Custom colour already exists");
        }

        (*customColours)[pixel] = i+startIndex;

        if (usingFile)
        {
            outFile.write(reinterpret_cast<const char*>(&firstByte), 1);
            outFile.write(reinterpret_cast<const char*>(&secondByte), 1);
        }
    }

    if (usingFile)
    {
        outFile.close();
    }
}

// Produce a block of data in character row format, useful for tiles
void processBlock(const std::shared_ptr<Image> theImage, uint32_t mode, std::shared_ptr<std::vector<Colour>> theColours, std::shared_ptr<std::map<uint32_t, uint8_t>> customColours, const std::string& binFile, bool appendMode, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t numBlocks)
{
    std::fstream outFile;
    ScreenByte currentByte(mode);

    outFile.exceptions(std::fstream::failbit | std::fstream::badbit);
    try
    {
        outFile.open(binFile, appendMode ? (std::ios::app | std::ios::binary) : (std::ios::out | std::ios::binary));
    }
    catch (const std::exception& e)
    {
        std::string msg = "Problem opening file " + binFile + " (does the directory exist?)";
        throw std::runtime_error(msg);
    }

    auto ppb = currentByte.getPixelsPerByte();

    if ( w % ppb != 0 )
    {
        throw std::runtime_error("Block width not a multiple of pixels per byte");
    }

    if ( h % 8 != 0 )
    {
        throw std::runtime_error("Block height not a multiple of eight");
    }

    if ((x + w) > theImage->getWidth())
    {
        throw std::runtime_error("Sprite bounds are outside the image");
    }

    if ((y + h) > theImage->getHeight())
    {
        throw std::runtime_error("Sprite bounds are outside the image");
    }

    auto blocksX  = w / ppb;
    auto blocksY  = h / 8;

    for (uint32_t k=0; k<numBlocks; ++k)
    {
        for (uint32_t j = 0; j<blocksY; ++j)
        {
            for (uint32_t i = 0; i<blocksX; ++i)
            {
                for (uint32_t n = 0; n<8; ++n)
                {
                    for (uint32_t m = 0; m<ppb; ++m)
                    {
                        auto thisPixelX = x + (i * ppb) + m;
                        auto thisPixelY = y + (j * 8) + n;
                        auto thisPixelRGB = theImage->getPixelRGB(thisPixelX, thisPixelY);

                        bool usingCustomColour = false;
                        ptrdiff_t s;

                        // Custom colours take precedence so look at these first
                        auto customIt = customColours->find(thisPixelRGB);

                        if (customIt != customColours->end())
                        {
                            s = customIt->second;
                            usingCustomColour = true;
                        }

                        if (!usingCustomColour)
                        {
                            try
                            {
                                Colour thisPixel(thisPixelRGB);

                                auto it = std::find(theColours->begin(), theColours->end(), thisPixel);

                                if (it != theColours->end())
                                {
                                    s = std::distance(theColours->begin(), it);
                                }
                                else
                                {
                                    throw std::runtime_error("Unsupported colour");
                                }
                            }
                            catch (const std::exception& e)
                            {
                                std::string errorMsg = e.what();
                                errorMsg += " (";
                                errorMsg += std::to_string(thisPixelX);
                                errorMsg += ",";
                                errorMsg += std::to_string(thisPixelY);
                                errorMsg += ")";

                                throw std::runtime_error(errorMsg);
                            }
                        }

                        if (currentByte.addPixel(s))
                        {
                            auto theByte = currentByte.readByte();

                            outFile.write(reinterpret_cast<const char*>(&theByte), 1);
                        }
                    }
                }
            }
        }
        x += w;
    }
}

// Produce a block of data in line format, useful for sprites.  If 'padRow' is set, every row gets an
// extra byte even when not shifting, so that all preshifted copies are the same size
void processSprite(const std::shared_ptr<Image> theImage, uint32_t mode, std::shared_ptr<std::vector<Colour>> theColours, std::shared_ptr<std::map<uint32_t,uint8_t>> customColours, const std::string& binFile, bool appendMode, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t numShifts, bool padRow)
{
    std::fstream outFile;
    ScreenByte currentByte(mode);

    outFile.exceptions(std::fstream::failbit | std::fstream::badbit);

    try
    {
        outFile.open(binFile, appendMode ? (std::ios::app | std::ios::binary) : (std::ios::out | std::ios::binary));
    }
    catch (const std::exception&)
    {
        std::string msg = "Problem opening file " + binFile + " (does the directory exist?)";
        throw std::runtime_error(msg);
    }

    if ( (w % currentByte.getPixelsPerByte()) != 0 )
    {
        throw std::runtime_error("Sprite width not a multiple of pixels per byte");
    }

    if ((x + w) > theImage->getWidth())
    {
        throw std::runtime_error("Sprite bounds are outside the image");
    }

    if ((y + h) > theImage->getHeight())
    {
        throw std::runtime_error("Sprite bounds are outside the image");
    }

    for (uint32_t j = y; j < y + h; ++j)
    {
        // If we are shifting or padding, write extra black pixels into each row
        ptrdiff_t blackPixelValue;

        if (numShifts>0 || padRow)
        {
            auto it = std::find(theColours->begin(), theColours->end(), Colour::BBCColour::Black);

            if (it == theColours->end())
            {
                throw std::runtime_error("No black colour found (needed for shifting)");
            }
            else
            {
                blackPixelValue = std::distance(theColours->begin(), it);

                for (uint32_t i=0; i<numShifts; ++i)
                {
                    currentByte.addPixel(blackPixelValue);
                }
            }
        }
        else
        {
            // In this case 'blackPixelValue' won't be used but it stops the compiler from warning
            blackPixelValue = 0;
        }

        for (uint32_t i = x; i < x + w; ++i)
        {
            auto thisPixelRGB = theImage->getPixelRGB(i,j);

            bool usingCustomColour = false;
            ptrdiff_t s;

            // Custom colours take precedence so look at these first
            auto customIt = customColours->find(thisPixelRGB);

            if (customIt != customColours->end())
            {
                s = customIt->second;
                usingCustomColour = true;
            }

            if (!usingCustomColour)
            {
                try
                {
                    Colour thisPixel(thisPixelRGB);

                    // The colour must be expected
                    auto it = std::find(theColours->begin(), theColours->end(), thisPixel);

                    if (it != theColours->end())
                    {
                        s = std::distance(theColours->begin(), it);
                    }
                    else
                    {
                        throw std::runtime_error("Unsupported colour");
                    }
                }
                catch (const std::exception& e)
                {
                    std::string errorMsg = e.what();
                    errorMsg += " (";
                    errorMsg += std::to_string(i);
                    errorMsg += ",";
                    errorMsg += std::to_string(j);
                    errorMsg += ")";

                    throw std::runtime_error(errorMsg);
                }
            }

            if (currentByte.addPixel(s))
            {
                auto theByte = currentByte.readByte();

                outFile.write(reinterpret_cast<const char*>(&theByte), 1);
            }
        }

        // Check if there's any residual pixels to write, or a whole black byte if padding an unshifted row
        if (padRow || ((numShifts > 0) && !currentByte.isEmpty()))
        {
            while (!currentByte.addPixel(blackPixelValue))
                ;

            auto theByte = currentByte.readByte();
            outFile.write(reinterpret_cast<const char*>(&theByte),1);
        }
    }

    outFile.close();
}

bool processScript(const std::string& filename, std::set<std::string>& inputs, std::set<std::string>& outputs, bool buildFiles)
{
    bool r(false);
    uint32_t currentLineNumber = 0;
    std::fstream in;
    in.exceptions(std::fstream::badbit);

    try
    {
        in.open(filename, std::ios::in);

        if (!in.good())
        {
            throw std::runtime_error("Cannot open script file");
        }

        std::string currentLine;
        std::shared_ptr<Image> currentImage;
        int8_t currentMode(-1);
        std::shared_ptr<std::vector<Colour>> currentColours = std::make_shared<std::vector<Colour>>();
        std::shared_ptr<std::map<uint32_t,uint8_t>> customColours = std::make_shared<std::map<uint32_t, uint8_t>>();
        PixelOrder currentPixelOrder;
        std::string currentPixelOrderStr;

        // COMMENT or BLANK LINE
        std::regex rxIgnore(R"(([[:space:]]*;.*|[[:space:]]*))");
        // MODE <GRAPHICS MODE>
        std::regex rxModeCommand(R"([[:space:]]*MODE[[:space:]]+([01245]).*)",std::regex_constants::icase);
        // COLOURS <colour> [,...]
        std::regex rxColoursCommand(R"([[:space:]]*COLOURS[[:space:]]+(.*))",std::regex_constants::icase);
        // IMAGE <filename>
        std::regex rxImageCommand(R"([[:space:]]*IMAGE[[:space:]]+([^[:space:]]+).*)",std::regex_constants::icase);
        // CREATE-FILE / APPEND-FILE <filename> FROM-DATA <x> <y> <w> <h> <num-frames> [DATA-ORDER <BLOCK | LINE | PRESHIFTED | PRESHIFTED-UNIFORM>]
        std::regex rxCreateCommand(R"([[:space:]]*(CREATE-FILE|APPEND-FILE)[[:space:]]+([^[:space:]]+)[[:space:]]+FROM-DATA[[:space:]]+([0-9]+)[[:space:]]+([0-9]+)[[:space:]]+([0-9]+)[[:space:]]+([0-9]+)[[:space:]]+([0-9]+)([[:space:]]+DATA-ORDER[[:space:]]+(BLOCK|LINE|PRESHIFTED-UNIFORM|PRESHIFTED))?.*)",std::regex_constants::icase);
        // CUSTOM-COLOUR <hex-colour> <colour-number>
        std::regex rxCustomColourCommand(R"([[:space:]]*CUSTOM-COLOUR[[:space:]]+([[:xdigit:]]{6})[[:space:]]+([0-9]{1,2}).*)",std::regex_constants::icase);
        // CUSTOM-NULA-COLOURS <x> <y> <number> <step> [start-index] [FILE <filename>]
        std::regex rxCustomNulaColourCommand(R"([[:space:]]*CUSTOM-NULA-COLOURS[[:space:]]+([0-9]+)[[:space:]]+([0-9]+)[[:space:]]+([0-9]+)([[:space:]]+([0-9]+))([[:space:]]+([0-9]+))?([[:space:]]+FILE[[:space:]]+(.*))?.*)",std::regex_constants::icase);

        auto delim = (char) 0xa;
        auto carriageReturn = (char) 0xd;

        while (!in.eof() && std::getline(in, currentLine, delim))
        {
            std::string::size_type pos;

            while ((pos = currentLine.find(carriageReturn)) != std::string::npos)
            {
                currentLine.erase(pos,1);
            }

            ++currentLineNumber;
            std::smatch m;

            if (std::regex_match(currentLine,rxIgnore))
            {
                // Just a comment or an empty line; ignore
            }
            else if (std::regex_match(currentLine,m,rxModeCommand))
            {
                currentMode = std::stoi(m[1].str());
            }
            else if (std::regex_match(currentLine,m,rxColoursCommand))
            {
                std::regex words_regex("[^ ,]+");
                auto colourList = m[1].str();
                std::sregex_iterator s(colourList.begin(),colourList.end(), words_regex);
                auto se = std::sregex_iterator();

                currentColours->clear();
                customColours->clear();

                for (auto i = s; i !=se; ++i)
                {
                    auto upperString = i->str();

                    for (auto & c : upperString)
                    {
                        c = toupper(c);
                    }

                    currentColours->push_back(Colour(upperString));
                }
            }
            else if (std::regex_match(currentLine,m,rxCustomColourCommand))
            {
                uint32_t colour;
                auto value = std::stoi(m[2].str());

                std::stringstream ss;
                ss << std::hex << m[1].str();
                ss >> colour;

                (*customColours)[colour] = value;
            }
            else if (std::regex_match(currentLine,m,rxImageCommand))
            {
                currentImage = std::make_shared<Image>(m[1].str());
                inputs.insert(m[1].str());
            }
            else if (std::regex_match(currentLine, m, rxCustomNulaColourCommand))
            {
                std::string paletteFile;

                if (m[8].matched && !m[9].str().empty())
                {
                    paletteFile = m[9].str();
                    outputs.insert(paletteFile);
                }

                if (buildFiles)
                {
                    uint32_t x = std::stoi(m[1].str());
                    uint32_t y = std::stoi(m[2].str());
                    uint32_t count = std::stoi(m[3].str());
                    uint32_t step = std::stoi(m[4].str());
                    uint32_t startIndex = m[6].matched ? std::stoi(m[7].str()) : 0;

                    processNulaPalette(currentImage, paletteFile, false, customColours, x, y, count, step, startIndex);

                    if (!paletteFile.empty())
                    {
                        std::cout << "Wrote NuLA palette to " << paletteFile << std::endl;
                    }
                }
            }
            else if (std::regex_match(currentLine,m,rxCreateCommand))
            {
                if (currentMode == -1)
                {
                    throw std::runtime_error("Bad mode");
                }

                if (currentColours->empty())
                {
                    throw std::runtime_error("No palette set");
                }

                if (!currentImage)
                {
                    throw std::runtime_error("No image");
                }

                if (currentColours->size() > Colour::getNumberOfColoursForMode(currentMode))
                {
                    throw std::runtime_error("Too many colours for this mode");
                }

                std::string createModeStr = m[1].str();

                for (auto& c : createModeStr)
                {
                    c = toupper(c);
                }

                bool appendMode   = (createModeStr == "APPEND-FILE");
                auto outputFile   = m[2].str();
                uint32_t x        = std::stoi(m[3].str());
                uint32_t y        = std::stoi(m[4].str());
                uint32_t w        = std::stoi(m[5].str());
                uint32_t h        = std::stoi(m[6].str());
                uint32_t frames   = std::stoi(m[7].str());

                std::string dataOrderStr = m[9].str();

                for (auto& c : dataOrderStr)
                {
                    c = toupper(c);
                }

                if (dataOrderStr == "BLOCK")
                {
                    currentPixelOrder = PixelOrder::Block;
                    currentPixelOrderStr = "Block";
                }
                else if (dataOrderStr == "PRESHIFTED-UNIFORM")
                {
                    currentPixelOrder = PixelOrder::PreshiftedUniformLine;
                    currentPixelOrderStr = "Preshifted Uniform";
                }
                else if (dataOrderStr == "PRESHIFTED")
                {
                    currentPixelOrder = PixelOrder::PreshiftedLine;
                    currentPixelOrderStr = "Preshifted";
                }
                else
                {
                    currentPixelOrder = PixelOrder::Line;
                    currentPixelOrderStr = "Line";
                }

                if (currentPixelOrder == PixelOrder::Block)
                {
                    outputs.insert(outputFile);

                    if (buildFiles)
                    {
                        processBlock(currentImage, currentMode, currentColours, customColours, outputFile, appendMode, x, y, w, h, frames);
                    }
                }
                else if (currentPixelOrder == PixelOrder::PreshiftedLine || currentPixelOrder == PixelOrder::PreshiftedUniformLine)
                {
                    bool padRow = (currentPixelOrder == PixelOrder::PreshiftedUniformLine);
                    auto ppb = Colour::getPixelsPerByteForMode(currentMode);
                    outputs.insert(outputFile);

                    if (buildFiles)
                    {
                        for (auto f = 0u; f < frames; ++f)
                        {
                            for (uint32_t i = 0; i < ppb; ++i)
                            {
                                bool createNewFile = ((appendMode == false) && (i == 0) && (f == 0));

                                processSprite(currentImage, currentMode, currentColours, customColours, outputFile, !createNewFile, x, y, w, h, i, padRow);
                            }

                            x += w;
                        }
                    }
                }
                else
                {
                    outputs.insert(outputFile);

                    if (buildFiles)
                    {
                        for (auto f = 0u; f < frames; ++f)
                        {
                            bool createNewFile = ((appendMode == false) && (f == 0));

                            processSprite(currentImage, currentMode, currentColours, customColours, outputFile, !createNewFile, x, y, w, h, 0, false);

                            x += w;
                        }
                    }
                }

                if (buildFiles)
                {
                    std::string actionStr = appendMode ? "Added " : "Wrote ";
                    std::cout << actionStr << frames << " sprite(s) (" << currentPixelOrderStr << ") to " << outputFile << std::endl;
                }
            }
            else
            {
                throw std::runtime_error("Unrecognised command");
            }
        }

        in.close();
        r = true;
    }
    catch (const std::exception& e)
    {
        if (currentLineNumber)
        {
            std::cout << filename << ":" << currentLineNumber << ": " << e.what() << std::endl;
        }
        else
        {
            std::cout << "Error: " << e.what() << std::endl;
        }

        r = false;
    }

    return r;
}

int main(int argc, char** argv)
{
    // With one argument, this must be the script file
    if (argc==2)
    {
        displayTitle();

        std::string filename = argv[1];
        auto startTime = std::chrono::steady_clock::now();
        std::set<std::string> outputs;
        std::set<std::string> inputs;

        if (processScript(filename,inputs,outputs,true))
        {
            auto msTaken = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count();
            std::cout << outputs.size() << " file(s) created in " << msTaken << "ms" << std::endl;

            return 0;
        }
    }
    // With two arguments, we should be being asked to list either inputs or outputs
    else if (argc == 3)
    {
        enum class ListingType { Undefined, Inputs, Outputs };
        std::string filename;
        std::string argOne = argv[1];
        std::string argTwo = argv[2];
        ListingType argType = ListingType::Undefined;

        if ((argOne == "-l" || argOne == "-L"))
        {
            filename = argTwo;
            argType = ListingType::Outputs;
        }
        else if ((argTwo == "-l" || argTwo == "-L"))
        {
            filename = argOne;
            argType = ListingType::Outputs;
        }
        else if ((argOne == "-i" || argOne=="-I"))
        {
            filename = argTwo;
            argType = ListingType::Inputs;
        }
        else if ((argTwo == "-i" || argTwo == "-I"))
        {
            filename = argOne;
            argType = ListingType::Inputs;
        }

        if (argType != ListingType::Undefined)
        {
            std::set<std::string> inputs;
            std::set<std::string> outputs;

            if (processScript(filename,inputs,outputs,false))
            {
                const auto& results = (argType == ListingType::Inputs) ? inputs : outputs;

                for (const auto& i : results)
                {
                    std::cout << " " << i;
                }
            }

            std::cout << std::endl;
        }
        else
        {
            displayTitle();
            displayUsage();
        }
    }
    else
    {
        displayTitle();
        displayUsage();
    }

    return 1;
}
