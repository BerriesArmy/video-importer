#include "Media.hpp"

#include <wels/codec_api.h>

#define MINIMP4_IMPLEMENTATION
#include "vendor/minimp4.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <system_error>

namespace {

constexpr unsigned char startCode[4] = {0, 0, 0, 1};

struct FileSource {
    std::ifstream stream;
};

int readAt(int64_t offset, void* buffer, size_t size, void* token) {
    auto& stream = static_cast<FileSource*>(token)->stream;
    stream.clear();
    stream.seekg(offset);
    stream.read(static_cast<char*>(buffer), static_cast<std::streamsize>(size));
    return stream.gcount() == static_cast<std::streamsize>(size) ? 0 : 1;
}

struct Demuxer {
    MP4D_demux_t mp4{};
    bool open = false;

    ~Demuxer() {
        if (open) MP4D_close(&mp4);
    }
};

struct Decoder {
    ISVCDecoder* handle = nullptr;

    ~Decoder() {
        if (!handle) return;
        handle->Uninitialize();
        WelsDestroyDecoder(handle);
    }
};

uint8_t clampByte(double value) {
    return static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 255L));
}

std::vector<Rgb> yuvToGrid(unsigned char* const planes[3], int const stride[2], int width, int height, int gridW, int gridH, int levels) {
    bool wide = height >= 720;
    double redV = wide ? 1.793 : 1.596;
    double greenU = wide ? 0.213 : 0.392;
    double greenV = wide ? 0.533 : 0.813;
    double blueU = wide ? 2.112 : 2.017;

    std::vector<Rgb> cells(static_cast<size_t>(gridW) * gridH);
    int chromaW = (width + 1) / 2;
    int chromaH = (height + 1) / 2;

    for (int gy = 0; gy < gridH; ++gy) {
        int y0 = gy * height / gridH;
        int y1 = std::min(height, std::max(y0 + 1, (gy + 1) * height / gridH));
        int cy0 = std::min(chromaH - 1, y0 / 2);
        int cy1 = std::min(chromaH, std::max(cy0 + 1, (y1 + 1) / 2));
        for (int gx = 0; gx < gridW; ++gx) {
            int x0 = gx * width / gridW;
            int x1 = std::min(width, std::max(x0 + 1, (gx + 1) * width / gridW));
            int cx0 = std::min(chromaW - 1, x0 / 2);
            int cx1 = std::min(chromaW, std::max(cx0 + 1, (x1 + 1) / 2));

            long lumaSum = 0;
            long lumaCount = 0;
            for (int y = y0; y < y1; ++y) {
                unsigned char const* row = planes[0] + static_cast<size_t>(y) * stride[0];
                for (int x = x0; x < x1; ++x) lumaSum += row[x];
                lumaCount += x1 - x0;
            }

            long uSum = 0;
            long vSum = 0;
            long chromaCount = 0;
            for (int y = cy0; y < cy1; ++y) {
                unsigned char const* uRow = planes[1] + static_cast<size_t>(y) * stride[1];
                unsigned char const* vRow = planes[2] + static_cast<size_t>(y) * stride[1];
                for (int x = cx0; x < cx1; ++x) {
                    uSum += uRow[x];
                    vSum += vRow[x];
                }
                chromaCount += cx1 - cx0;
            }

            double luma = 1.164 * (static_cast<double>(lumaSum) / lumaCount - 16.0);
            double u = static_cast<double>(uSum) / chromaCount - 128.0;
            double v = static_cast<double>(vSum) / chromaCount - 128.0;

            long red = clampByte(luma + redV * v);
            long green = clampByte(luma - greenU * u - greenV * v);
            long blue = clampByte(luma + blueU * u);
            cells[static_cast<size_t>(gy) * gridW + gx] = Rgb{
                snapChannel(red, 1, levels),
                snapChannel(green, 1, levels),
                snapChannel(blue, 1, levels)
            };
        }
    }
    return cells;
}

void appendNal(std::vector<unsigned char>& out, void const* data, size_t size) {
    out.insert(out.end(), startCode, startCode + 4);
    auto bytes = static_cast<unsigned char const*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

bool toAnnexB(std::vector<unsigned char> const& sample, std::vector<unsigned char>& out) {
    out.clear();
    size_t pos = 0;
    while (pos + 4 <= sample.size()) {
        size_t size = (static_cast<size_t>(sample[pos]) << 24) | (static_cast<size_t>(sample[pos + 1]) << 16)
            | (static_cast<size_t>(sample[pos + 2]) << 8) | static_cast<size_t>(sample[pos + 3]);
        pos += 4;
        if (size == 0 || pos + size > sample.size()) return !out.empty();
        appendNal(out, sample.data() + pos, size);
        pos += size;
    }
    return !out.empty();
}

}

Clip loadVideo(std::filesystem::path const& source, LoadSettings const& settings) {
    Clip clip;
    clip.fps = settings.fps;

    auto note = [&](std::string const& text) {
        if (settings.log) settings.log(text);
    };

    FileSource file;
    file.stream.open(source, std::ios::binary);
    if (!file.stream) {
        clip.error = "Could not open that file";
        return clip;
    }
    std::error_code sizeError;
    auto fileSize = std::filesystem::file_size(source, sizeError);
    if (sizeError) {
        clip.error = "Could not read the file size";
        return clip;
    }

    note("opening video, " + std::to_string(fileSize) + " bytes");

    Demuxer demuxer;
    if (!MP4D_open(&demuxer.mp4, readAt, &file, static_cast<int64_t>(fileSize))) {
        clip.error = "This is not a readable MP4 file";
        return clip;
    }
    demuxer.open = true;
    auto& mp4 = demuxer.mp4;

    int track = -1;
    bool sawVideo = false;
    for (unsigned i = 0; i < mp4.track_count; ++i) {
        if (mp4.track[i].handler_type != MP4D_HANDLER_TYPE_VIDE) continue;
        sawVideo = true;
        if (mp4.track[i].object_type_indication == MP4_OBJECT_TYPE_AVC) {
            track = static_cast<int>(i);
            break;
        }
    }
    if (track < 0) {
        clip.error = sawVideo ? "Only H.264 video is supported, this file uses another codec" : "No video track found";
        return clip;
    }

    unsigned timescale = std::max(1u, mp4.track[track].timescale);
    unsigned sampleCount = mp4.track[track].sample_count;
    note("h264 track " + std::to_string(track) + ", " + std::to_string(sampleCount) + " samples, timescale " + std::to_string(timescale));

    Decoder decoder;
    if (WelsCreateDecoder(&decoder.handle) != 0 || !decoder.handle) {
        clip.error = "Could not start the video decoder";
        return clip;
    }
    SDecodingParam param;
    std::memset(&param, 0, sizeof(param));
    param.sVideoProperty.size = sizeof(param.sVideoProperty);
    param.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
    param.eEcActiveIdc = ERROR_CON_SLICE_COPY;
    if (decoder.handle->Initialize(&param) != 0) {
        clip.error = "Could not start the video decoder";
        return clip;
    }

    note("decoder ready");

    unsigned char* planes[3] = {nullptr, nullptr, nullptr};
    SBufferInfo info;

    std::vector<unsigned char> parameterSets;
    int bytes = 0;
    for (int n = 0; auto const* sps = MP4D_read_sps(&mp4, track, n, &bytes); ++n) appendNal(parameterSets, sps, static_cast<size_t>(bytes));
    for (int n = 0; auto const* pps = MP4D_read_pps(&mp4, track, n, &bytes); ++n) appendNal(parameterSets, pps, static_cast<size_t>(bytes));
    if (parameterSets.empty()) {
        clip.error = "The video has no H.264 settings";
        return clip;
    }
    std::memset(&info, 0, sizeof(info));
    decoder.handle->DecodeFrameNoDelay(parameterSets.data(), static_cast<int>(parameterSets.size()), planes, &info);

    size_t wanted = static_cast<size_t>(std::max(1, settings.maxFrames));
    double firstTime = -1.0;
    std::vector<Rgb> cells;
    int cellsFrom = -1;
    int frameIndex = 0;

    auto takeFrame = [&](SBufferInfo const& done) {
        auto const& buffer = done.UsrData.sSystemBuffer;
        double time = static_cast<double>(done.uiOutYuvTimeStamp) / timescale;
        if (firstTime < 0.0) {
            firstTime = time;
            note("first frame " + std::to_string(buffer.iWidth) + "x" + std::to_string(buffer.iHeight));
            fitGrid(buffer.iWidth, buffer.iHeight, settings, clip.width, clip.height);
        }
        time -= firstTime;
        cellsFrom = -1;
        while (clip.frames.size() < wanted) {
            double target = static_cast<double>(clip.frames.size()) / std::max(1, settings.fps);
            if (target > time + 1e-6) break;
            if (cellsFrom != frameIndex) {
                int const strides[2] = {buffer.iStride[0], buffer.iStride[1]};
                cells = yuvToGrid(done.pDst, strides, buffer.iWidth, buffer.iHeight, clip.width, clip.height, settings.colorLevels);
                cellsFrom = frameIndex;
            }
            clip.frames.push_back(cells);
        }
        ++frameIndex;
    };

    std::vector<unsigned char> sample;
    std::vector<unsigned char> annexB;
    for (unsigned i = 0; i < sampleCount && clip.frames.size() < wanted; ++i) {
        unsigned frameBytes = 0;
        unsigned dts = 0;
        unsigned pts = 0;
        unsigned duration = 0;
        int sync = 0;
        auto offset = MP4D_frame_offset(&mp4, static_cast<unsigned>(track), i, &frameBytes, &dts, &pts, &duration, &sync);
        if (frameBytes == 0) continue;

        sample.resize(frameBytes);
        if (readAt(static_cast<int64_t>(offset), sample.data(), frameBytes, &file) != 0) break;
        if (!toAnnexB(sample, annexB)) continue;

        std::memset(&info, 0, sizeof(info));
        info.uiInBsTimeStamp = pts;
        planes[0] = planes[1] = planes[2] = nullptr;
        decoder.handle->DecodeFrameNoDelay(annexB.data(), static_cast<int>(annexB.size()), planes, &info);
        if (info.iBufferStatus == 1) takeFrame(info);

        if (settings.progress) settings.progress->store(static_cast<int>(static_cast<unsigned long long>(i) * 100 / sampleCount));
    }

    while (clip.frames.size() < wanted) {
        std::memset(&info, 0, sizeof(info));
        planes[0] = planes[1] = planes[2] = nullptr;
        decoder.handle->FlushFrame(planes, &info);
        if (info.iBufferStatus != 1) break;
        takeFrame(info);
    }

    if (settings.progress) settings.progress->store(100);
    note("finished reading, " + std::to_string(clip.frames.size()) + " frames");
    if (clip.frames.empty()) {
        clip.error = "Could not decode any frames, this H.264 profile may not be supported";
        return clip;
    }
    clip.seconds = static_cast<double>(clip.frames.size()) / std::max(1, settings.fps);
    return clip;
}
