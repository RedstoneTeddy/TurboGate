#include "png_file.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>

#include "file_handler.hpp"

// "Library-private" functions
namespace {
    const int MIN_MATCH = 3;   // Shorter repeats are cheaper as single bytes
    const int MAX_MATCH = 258; // The longest that DEFLATE allows
    const std::size_t MAX_DISTANCE = 32768;

    // The tables of DEFLATE (RFC 1951, 3.2.5): the first length or distance of each code, and its number of extra bits
    const std::array<int, 29> LENGTH_BASES = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    const std::array<int, 29> LENGTH_EXTRA = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    const std::array<int, 30> DISTANCE_BASES = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                                1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    const std::array<int, 30> DISTANCE_EXTRA = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

    // DEFLATE writes the lowest bit first
    class BitWriter {
    public:
        void Write(std::uint32_t bits, int count) {
            for (int i = 0; i < count; i++) {
                this->current |= static_cast<unsigned char>(((bits >> i) & 1) << this->used);
                if (++this->used == 8) {
                    this->bytes.push_back(static_cast<char>(this->current));
                    this->current = 0;
                    this->used = 0;
                }
            }
        }
        void Write_code(std::uint32_t code, int length) { // Huffman codes are written with their highest bit first
            std::uint32_t reversed = 0;
            for (int i = 0; i < length; i++) {
                reversed |= ((code >> i) & 1) << (length - 1 - i);
            }
            this->Write(reversed, length);
        }
        std::string Finish() {
            if (this->used > 0) {
                this->bytes.push_back(static_cast<char>(this->current));
            }
            return std::move(this->bytes);
        }

    private:
        std::string bytes;
        unsigned char current = 0;
        int used = 0;
    };

    // The fixed Huffman codes of DEFLATE: 0-255 are bytes, 256 is the end, 257-285 are lengths
    void Write_symbol(BitWriter& writer, int symbol) {
        if (symbol < 144) {
            writer.Write_code(static_cast<std::uint32_t>(0x30 + symbol), 8);
        } else if (symbol < 256) {
            writer.Write_code(static_cast<std::uint32_t>(0x190 + symbol - 144), 9);
        } else if (symbol < 280) {
            writer.Write_code(static_cast<std::uint32_t>(symbol - 256), 7);
        } else {
            writer.Write_code(static_cast<std::uint32_t>(0xC0 + symbol - 280), 8);
        }
    }

    void Write_match(BitWriter& writer, int length, int distance) {
        int length_code = static_cast<int>(LENGTH_BASES.size()) - 1;
        while (LENGTH_BASES[static_cast<std::size_t>(length_code)] > length) {
            length_code--;
        }
        Write_symbol(writer, 257 + length_code);
        writer.Write(static_cast<std::uint32_t>(length - LENGTH_BASES[static_cast<std::size_t>(length_code)]), LENGTH_EXTRA[static_cast<std::size_t>(length_code)]);

        int distance_code = static_cast<int>(DISTANCE_BASES.size()) - 1;
        while (DISTANCE_BASES[static_cast<std::size_t>(distance_code)] > distance) {
            distance_code--;
        }
        writer.Write_code(static_cast<std::uint32_t>(distance_code), 5);
        writer.Write(static_cast<std::uint32_t>(distance - DISTANCE_BASES[static_cast<std::size_t>(distance_code)]), DISTANCE_EXTRA[static_cast<std::size_t>(distance_code)]);
    }

    // One block with the fixed codes. It only looks for repeats one pixel to the left and one row above,
    // which finds nearly everything in a picture of a circuit and needs no search.
    std::string Deflate(const std::string& data, std::size_t pixel_size, std::size_t row_size) {
        BitWriter writer;
        writer.Write(1, 1); // The last block
        writer.Write(1, 2); // With the fixed codes
        std::size_t i = 0;
        while (i < data.size()) {
            int best_length = 0;
            std::size_t best_distance = 0;
            for (const std::size_t distance : {pixel_size, row_size}) {
                if (distance > i || distance > MAX_DISTANCE) {
                    continue;
                }
                const std::size_t max_length = std::min<std::size_t>(MAX_MATCH, data.size() - i);
                std::size_t length = 0;
                while (length < max_length && data[i + length] == data[i + length - distance]) {
                    length++;
                }
                if (static_cast<int>(length) > best_length) {
                    best_length = static_cast<int>(length);
                    best_distance = distance;
                }
            }
            if (best_length >= MIN_MATCH) {
                Write_match(writer, best_length, static_cast<int>(best_distance));
                i += static_cast<std::size_t>(best_length);
            } else {
                Write_symbol(writer, static_cast<unsigned char>(data[i]));
                i++;
            }
        }
        Write_symbol(writer, 256); // The end of the block
        return writer.Finish();
    }

    void Append_u32(std::string& text, std::uint32_t value) { // PNG numbers have the highest byte first
        for (int shift = 24; shift >= 0; shift -= 8) {
            text.push_back(static_cast<char>((value >> shift) & 0xFF));
        }
    }

    std::uint32_t Crc32(const std::string& bytes) {
        static const std::array<std::uint32_t, 256> table = [] {
            std::array<std::uint32_t, 256> result{};
            for (std::uint32_t n = 0; n < 256; n++) {
                std::uint32_t c = n;
                for (int k = 0; k < 8; k++) {
                    c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                }
                result[n] = c;
            }
            return result;
        }();
        std::uint32_t crc = 0xFFFFFFFFu;
        for (const char byte : bytes) {
            crc = table[(crc ^ static_cast<unsigned char>(byte)) & 0xFF] ^ (crc >> 8);
        }
        return crc ^ 0xFFFFFFFFu;
    }

    std::uint32_t Adler32(const std::string& bytes) {
        std::uint32_t a = 1;
        std::uint32_t b = 0;
        for (const char byte : bytes) {
            a = (a + static_cast<unsigned char>(byte)) % 65521;
            b = (b + a) % 65521;
        }
        return (b << 16) | a;
    }

    void Append_chunk(std::string& png, const char* type, const std::string& content) {
        Append_u32(png, static_cast<std::uint32_t>(content.size()));
        const std::string typed_content = type + content; // The checksum covers the type too
        png += typed_content;
        Append_u32(png, Crc32(typed_content));
    }
}


namespace util {

    std::string Encode_png(int width, int height, const std::vector<unsigned char>& rgba) {
        if (width <= 0 || height <= 0 || rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4) {
            throw std::runtime_error("The picture has a wrong size");
        }
        // Every row starts with its filter, 0 = none. The compression already finds the repeats.
        const std::size_t row_size = 1 + static_cast<std::size_t>(width) * 3;
        std::string rows;
        rows.reserve(row_size * static_cast<std::size_t>(height));
        for (std::size_t i = 0; i < rgba.size(); i += 4) {
            if (i % (static_cast<std::size_t>(width) * 4) == 0) {
                rows.push_back(0);
            }
            rows.append(reinterpret_cast<const char*>(&rgba[i]), 3);
        }

        std::string zlib = {0x78, 0x01}; // DEFLATE with a 32 KB window, no dictionary
        zlib += Deflate(rows, 3, row_size);
        Append_u32(zlib, Adler32(rows));

        std::string header;
        Append_u32(header, static_cast<std::uint32_t>(width));
        Append_u32(header, static_cast<std::uint32_t>(height));
        header += {8, 2, 0, 0, 0}; // 8 bits per channel, RGB, the normal compression, filters and no interlacing

        std::string png = "\x89PNG\r\n\x1A\n";
        Append_chunk(png, "IHDR", header);
        Append_chunk(png, "IDAT", zlib);
        Append_chunk(png, "IEND", "");
        return png;
    }

    void Save_png(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& rgba) {
        Write_file(path, Encode_png(width, height, rgba));
    }
}
