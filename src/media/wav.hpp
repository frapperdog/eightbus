// WAV files: 16-bit, 24-bit and 32-bit float writing, and reading of those plus 8-bit and 32-bit whole numbers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace eightbus {

enum class SampleFormat { Int16, Int24, Float32 };
int bytesPerSample(SampleFormat format);
// Appends one sample, low byte first. Too loud whole numbers stop at full scale.
void putSample(std::vector<uint8_t>& out, float sample, SampleFormat format);

struct CloseFile {
    void operator()(std::FILE* file) const { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, CloseFile>;

class WavWriter {
public:
    // Fails if the file exists already. The reason is in errno.
    bool open(const std::string& path, int channels, int rate, SampleFormat format);
    bool write(const float* interleaved, std::size_t frames);
    // Makes the file complete as it is now, so that a crash loses only what comes later.
    bool update();
    bool close();
    uint64_t frames() const { return bytes_ / static_cast<uint64_t>(frameBytes_); }

private:
    bool header();
    File file_;
    std::vector<uint8_t> block_;
    int channels_ = 1, rate_ = 0, frameBytes_ = 1;
    SampleFormat format_ = SampleFormat::Int24;
    uint64_t bytes_ = 0;
};

class WavReader {
public:
    // Returns an empty string, or what is wrong with the file.
    std::string open(const std::string& path);
    std::size_t read(float* interleaved, std::size_t frames);
    bool rewind();
    int channels() const { return channels_; }
    int rate() const { return rate_; }
    uint64_t frames() const { return size_ / static_cast<uint64_t>(channels_ * bytes_); }

private:
    File file_;
    std::vector<uint8_t> block_;
    int channels_ = 1, rate_ = 0, bytes_ = 2;
    bool isFloat_ = false;
    uint64_t start_ = 0, size_ = 0, left_ = 0;
};

}  // namespace eightbus
