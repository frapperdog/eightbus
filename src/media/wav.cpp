#include "media/wav.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <cmath>
#include <cstring>

namespace eightbus {
namespace {

constexpr uint32_t kUnknownSize = 0xffffffff;
// Which speaker each channel is for, in our own channel order, which is also the order WAV uses.
constexpr uint32_t kSpeakers[]{0, 0x4, 0x3, 0x7, 0x33, 0x37, 0x3f, 0x13f, 0x63f};
constexpr uint8_t kSubFormatTail[]{0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};

void put(std::vector<uint8_t>& out, uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out.push_back(static_cast<uint8_t>(value >> (8 * i)));
}
void tag(std::vector<uint8_t>& out, const char* text) { out.insert(out.end(), text, text + 4); }
uint64_t get(const uint8_t* in, int bytes) {
    uint64_t value = 0;
    for (int i = 0; i < bytes; ++i) value |= static_cast<uint64_t>(in[i]) << (8 * i);
    return value;
}

}  // namespace

int bytesPerSample(SampleFormat format) { return format == SampleFormat::Int16 ? 2 : format == SampleFormat::Int24 ? 3 : 4; }

void putSample(std::vector<uint8_t>& out, float sample, SampleFormat format) {
    if (format == SampleFormat::Float32) {
        uint32_t bits;
        std::memcpy(&bits, &sample, 4);
        return put(out, bits, 4);
    }
    const double full = format == SampleFormat::Int16 ? 32768.0 : 8388608.0;
    const double value = std::isfinite(sample) ? std::clamp(std::nearbyint(sample * full), -full, full - 1) : 0;
    put(out, static_cast<uint64_t>(static_cast<int64_t>(value)), bytesPerSample(format));
}

// --- Writing ---

bool WavWriter::open(const std::string& path, int channels, int rate, SampleFormat format) {
    channels_ = channels;
    rate_ = rate;
    format_ = format;
    frameBytes_ = channels * bytesPerSample(format);
    bytes_ = 0;
    const int fd = ::open(path.c_str(), O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    file_.reset(fdopen(fd, "w+b"));
    return file_ && header();
}

bool WavWriter::header() {
    // Room for the 64-bit sizes is kept free from the start. Past 4 GiB the file becomes an RF64 file.
    std::vector<uint8_t> h;
    const uint64_t rest = 4 + 36 + 48 + 8 + bytes_ + (bytes_ & 1);
    const bool large = rest > kUnknownSize;
    tag(h, large ? "RF64" : "RIFF");
    put(h, large ? kUnknownSize : rest, 4);
    tag(h, "WAVE");
    tag(h, large ? "ds64" : "JUNK");
    put(h, 28, 4);
    put(h, large ? rest : 0, 8);
    put(h, large ? bytes_ : 0, 8);
    put(h, large ? frames() : 0, 8);
    put(h, 0, 4);
    tag(h, "fmt ");
    put(h, 40, 4);
    put(h, 0xfffe, 2);  // extensible, which names the speakers
    put(h, static_cast<uint64_t>(channels_), 2);
    put(h, static_cast<uint64_t>(rate_), 4);
    put(h, static_cast<uint64_t>(rate_) * static_cast<uint64_t>(frameBytes_), 4);
    put(h, static_cast<uint64_t>(frameBytes_), 2);
    put(h, static_cast<uint64_t>(bytesPerSample(format_) * 8), 2);
    put(h, 22, 2);
    put(h, static_cast<uint64_t>(bytesPerSample(format_) * 8), 2);
    put(h, kSpeakers[channels_], 4);
    put(h, format_ == SampleFormat::Float32 ? 3 : 1, 2);
    h.insert(h.end(), std::begin(kSubFormatTail), std::end(kSubFormatTail));
    tag(h, "data");
    put(h, large ? kUnknownSize : bytes_, 4);
    return std::fseek(file_.get(), 0, SEEK_SET) == 0 && std::fwrite(h.data(), 1, h.size(), file_.get()) == h.size() && std::fseek(file_.get(), 0, SEEK_END) == 0;
}

bool WavWriter::write(const float* interleaved, std::size_t frames) {
    block_.clear();
    for (std::size_t i = 0; i < frames * static_cast<std::size_t>(channels_); ++i) putSample(block_, interleaved[i], format_);
    if (std::fwrite(block_.data(), 1, block_.size(), file_.get()) != block_.size()) return false;
    bytes_ += block_.size();
    return true;
}

bool WavWriter::update() { return header() && std::fflush(file_.get()) == 0; }

bool WavWriter::close() {
    if (!file_) return true;
    bool ok = !(bytes_ & 1) || std::fputc(0, file_.get()) != EOF;
    ok = header() && ok;
    return std::fclose(file_.release()) == 0 && ok;
}

// --- Reading ---

std::string WavReader::open(const std::string& path) {
    file_.reset(std::fopen(path.c_str(), "rbe"));
    if (!file_) return std::strerror(errno);
    std::FILE* f = file_.get();
    uint8_t h[40];
    if (std::fread(h, 1, 12, f) != 12 || (std::memcmp(h, "RIFF", 4) != 0 && std::memcmp(h, "RF64", 4) != 0) || std::memcmp(h + 8, "WAVE", 4) != 0) return "not a WAV file";
    uint64_t longSize = 0;
    int bits = 0, code = 0;
    while (std::fread(h, 1, 8, f) == 8) {
        uint64_t size = get(h + 4, 4);
        const bool data = std::memcmp(h, "data", 4) == 0;
        if (data) {
            if (size == kUnknownSize) size = longSize ? longSize : UINT64_MAX;
            start_ = static_cast<uint64_t>(ftello(f));
            fseeko(f, 0, SEEK_END);
            // A recording that was cut short may promise more than there is.
            size_ = std::min(size, static_cast<uint64_t>(ftello(f)) - start_);
            break;
        }
        uint8_t c[40]{};
        const std::size_t part = std::min<std::size_t>(size, sizeof c);
        const bool format = std::memcmp(h, "fmt ", 4) == 0, sizes = std::memcmp(h, "ds64", 4) == 0;
        if (std::fread(c, 1, part, f) != part) return "the file ends too early";
        if (sizes && part >= 16) longSize = get(c + 8, 8);
        if (format) {
            if (part < 16) return "the file has a broken header";
            code = static_cast<int>(get(c, 2));
            channels_ = static_cast<int>(get(c + 2, 2));
            rate_ = static_cast<int>(std::min<uint64_t>(get(c + 4, 4), INT32_MAX));
            bits = static_cast<int>(get(c + 14, 2));
            if (code == 0xfffe && part >= 26) code = static_cast<int>(get(c + 24, 2));
        }
        if (fseeko(f, static_cast<off_t>(size - part + (size & 1)), SEEK_CUR) != 0) return "the file has a broken header";
    }
    if (!start_ || !bits) return "the file has no sound in it";
    isFloat_ = code == 3;
    if (!(code == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) && !(isFloat_ && bits == 32)) return "this kind of WAV is not supported";
    if (channels_ < 1 || channels_ > 64 || rate_ < 6000 || rate_ > 384000) return "this kind of WAV is not supported";
    bytes_ = bits / 8;
    size_ -= size_ % static_cast<uint64_t>(channels_ * bytes_);
    if (!size_) return "the file has no sound in it";
    return rewind() ? "" : "the file cannot be read";
}

bool WavReader::rewind() {
    left_ = size_;
    return fseeko(file_.get(), static_cast<off_t>(start_), SEEK_SET) == 0;
}

std::size_t WavReader::read(float* interleaved, std::size_t frames) {
    const auto frameBytes = static_cast<std::size_t>(channels_ * bytes_);
    const std::size_t wanted = static_cast<std::size_t>(std::min<uint64_t>(frames * frameBytes, left_));
    block_.resize(wanted);
    const std::size_t got = std::fread(block_.data(), 1, wanted, file_.get()) / frameBytes;
    left_ = got * frameBytes == wanted ? left_ - wanted : 0;
    for (std::size_t i = 0; i < got * static_cast<std::size_t>(channels_); ++i) {
        const uint8_t* p = &block_[i * static_cast<std::size_t>(bytes_)];
        const auto raw = static_cast<uint32_t>(get(p, bytes_));
        float x;
        if (isFloat_) std::memcpy(&x, &raw, 4);
        else if (bytes_ == 1) x = (static_cast<float>(raw) - 128) / 128;
        else x = static_cast<float>(static_cast<int32_t>(raw << (32 - 8 * bytes_))) / 2147483648.0f;
        interleaved[i] = std::isfinite(x) ? x : 0;
    }
    return got;
}

}  // namespace eightbus
