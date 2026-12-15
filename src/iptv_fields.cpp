// ProsperoTV - Use the bundled H.264 parser; reconstruct each field separately.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
#include "iptv_fields.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <new>
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/mem.h>
#include <libavutil/mastering_display_metadata.h>
}

struct iptv_field_parser
{
    AVCodecParserContext *parser = nullptr;
    AVCodecContext *codec = avcodec_alloc_context3(nullptr);
    AVCodecContext *decoder = nullptr;
    AVPacket *packet = nullptr;
    AVFrame *frame = nullptr;
    bool draining = false;
    bool dovi_p5 = false;
    float dovi_offset[3] = {0.0f, 0.0f, 0.0f};
    float dovi_scale[3] = {1.0f, 1.0f, 1.0f};
    std::uint8_t *padded = nullptr;
    unsigned padded_capacity = 0;
    ~iptv_field_parser()
    {
        av_parser_close(parser);
        avcodec_free_context(&codec);
        avcodec_free_context(&decoder);
        av_packet_free(&packet);
        av_frame_free(&frame);
        av_free(padded);
    }
};

namespace
{
struct BitReader
{
    const std::uint8_t *data;
    std::size_t bits;
    std::size_t at = 0;

    bool read(unsigned count, std::uint32_t &out)
    {
        if (count > 32u || at + count > bits)
            return false;
        std::uint32_t value = 0;
        for (unsigned i = 0; i < count; ++i, ++at)
            value = (value << 1) | ((data[at >> 3] >> (7u - (at & 7u))) & 1u);
        out = value;
        return true;
    }

    bool read_ue(std::uint32_t &out)
    {
        unsigned zeros = 0;
        std::uint32_t bit = 0;
        while (read(1u, bit) && bit == 0u)
            if (++zeros > 30u)
                return false;
        if (bit == 0u)
            return false;
        std::uint32_t suffix = 0;
        if (zeros && !read(zeros, suffix))
            return false;
        out = ((UINT32_C(1) << zeros) - 1u) + suffix;
        return true;
    }

    bool read_se(std::int64_t &out)
    {
        std::uint32_t code = 0;
        if (!read_ue(code))
            return false;
        out = (code & 1u) ? static_cast<std::int64_t>((code + 1u) >> 1)
                          : -static_cast<std::int64_t>(code >> 1);
        return true;
    }

    bool read_se_coef(std::uint32_t coef_type, std::uint32_t denom, double &out)
    {
        if (coef_type == 0u)
        {
            std::int64_t ipart = 0;
            std::uint32_t fpart = 0;
            if (!read_se(ipart) || !read(denom, fpart))
                return false;
            out = static_cast<double>(ipart) +
                  static_cast<double>(fpart) / static_cast<double>(UINT64_C(1) << denom);
            return true;
        }
        if (coef_type == 1u)
        {
            std::uint32_t bits_u32 = 0;
            if (!read(32u, bits_u32))
                return false;
            float f = 0.0f;
            std::memcpy(&f, &bits_u32, sizeof(f));
            out = static_cast<double>(f);
            return true;
        }
        return false;
    }
};

struct DoviRpuResult
{
    bool is_p5 = false;
    bool has_mapping = false;
    float offset[3] = {0.0f, 0.0f, 0.0f};
    float scale[3] = {1.0f, 1.0f, 1.0f};
};

// Matches FFmpeg's ff_dovi_rpu_parse + ff_dovi_guess_profile_hevc for Profile 5 (IPTPQc2),
// and extracts per-frame I/P/T reshaping curves as y = offset + scale * x.
bool parse_dovi_rpu(const std::uint8_t *payload, std::size_t bytes, DoviRpuResult &out)
{
    out = {};
    if (bytes < 6u || payload[0] != 25u)
        return false;
    std::uint8_t rbsp[2048];
    std::size_t rbsp_bytes = 0;
    for (std::size_t i = 1; i < bytes && rbsp_bytes < sizeof(rbsp); ++i)
    {
        if (i + 2 < bytes && payload[i] == 0u && payload[i + 1] == 0u && payload[i + 2] == 3u)
        {
            rbsp[rbsp_bytes++] = 0u;
            if (rbsp_bytes < sizeof(rbsp))
                rbsp[rbsp_bytes++] = 0u;
            i += 2;
        }
        else
            rbsp[rbsp_bytes++] = payload[i];
    }
    BitReader gb{rbsp, rbsp_bytes * 8u, 0};
    std::uint32_t rpu_type = 0, rpu_format = 0, profile = 0, level = 0;
    std::uint32_t seq_present = 0, chroma_filter = 0, coef_type = 0, norm_idc = 0, full_range = 0;
    std::uint32_t denom = 32u;
    if (!gb.read(6u, rpu_type) || rpu_type != 2u)
        return false;
    if (!gb.read(11u, rpu_format) || (rpu_format & 0x700u) != 0u)
        return false;
    if (!gb.read(4u, profile) || !gb.read(4u, level) || !gb.read(1u, seq_present) || !seq_present)
        return false;
    if (!gb.read(1u, chroma_filter) || !gb.read(2u, coef_type) || coef_type > 1u)
        return false;
    if (coef_type == 0u)
    {
        if (!gb.read_ue(denom) || denom < 13u || denom > 32u)
            return false;
    }
    if (!gb.read(2u, norm_idc) || !gb.read(1u, full_range))
        return false;
    out.is_p5 = (profile == 0u && full_range == 1u);
    if (!out.is_p5)
        return true;

    std::uint32_t bl_minus8 = 0, el_minus8 = 0, vdr_minus8 = 0;
    std::uint32_t spatial_filter = 0, dm_compression = 0, el_spatial = 0, disable_residual = 0;
    std::uint32_t dm_present = 0, use_prev_rpu = 0;
    if (!gb.read_ue(bl_minus8) || !gb.read_ue(el_minus8) || !gb.read_ue(vdr_minus8))
        return true;
    if (bl_minus8 > 8u)
        return true;
    const unsigned bl_bits = bl_minus8 + 8u;
    if (!gb.read(1u, spatial_filter) || !gb.read(3u, dm_compression) ||
        !gb.read(1u, el_spatial) || !gb.read(1u, disable_residual))
        return true;
    if (!gb.read(1u, dm_present) || !gb.read(1u, use_prev_rpu))
        return true;
    if (use_prev_rpu || !disable_residual)
        return true;

    std::uint32_t rpu_id = 0, map_cs = 0, map_chroma = 0;
    if (!gb.read_ue(rpu_id) || !gb.read_ue(map_cs) || !gb.read_ue(map_chroma))
        return true;

    struct Curve
    {
        unsigned num_pivots = 0;
        double pivots[9] = {};
        unsigned mapping_idc[8] = {};
        unsigned order[8] = {};
        double poly[8][3] = {};
        double mmr_const[8] = {};
        double mmr[8][3][7] = {};
    } curves[3];

    const double max_code = static_cast<double>((UINT32_C(1) << bl_bits) - 1u);
    for (int c = 0; c < 3; ++c)
    {
        std::uint32_t num_pivots_minus2 = 0;
        if (!gb.read_ue(num_pivots_minus2) || num_pivots_minus2 > 7u)
            return true;
        curves[c].num_pivots = num_pivots_minus2 + 2u;
        std::uint32_t acc = 0;
        for (unsigned i = 0; i < curves[c].num_pivots; ++i)
        {
            std::uint32_t delta = 0;
            if (!gb.read(bl_bits, delta))
                return true;
            acc += delta;
            curves[c].pivots[i] = std::min(1.0, static_cast<double>(acc) / max_code);
        }
    }

    std::uint32_t x_parts = 0, y_parts = 0;
    if (!gb.read_ue(x_parts) || !gb.read_ue(y_parts))
        return true;

    for (int c = 0; c < 3; ++c)
    {
        auto &curve = curves[c];
        for (unsigned i = 0; i + 1u < curve.num_pivots; ++i)
        {
            std::uint32_t idc = 0;
            if (!gb.read_ue(idc) || idc > 1u)
                return true;
            curve.mapping_idc[i] = idc;
            if (idc == 0u)
            {
                std::uint32_t order_minus1 = 0;
                if (!gb.read_ue(order_minus1) || order_minus1 > 1u)
                    return true;
                curve.order[i] = order_minus1 + 1u;
                if (order_minus1 == 0u)
                {
                    std::uint32_t lin_interp = 0;
                    if (!gb.read(1u, lin_interp) || lin_interp != 0u)
                        return true;
                }
                for (unsigned k = 0; k <= curve.order[i]; ++k)
                    if (!gb.read_se_coef(coef_type, denom, curve.poly[i][k]))
                        return true;
            }
            else
            {
                std::uint32_t mmr_minus1 = 0;
                if (!gb.read(2u, mmr_minus1) || mmr_minus1 > 2u)
                    return true;
                curve.order[i] = mmr_minus1 + 1u;
                if (!gb.read_se_coef(coef_type, denom, curve.mmr_const[i]))
                    return true;
                for (unsigned j = 0; j < curve.order[i]; ++j)
                    for (unsigned k = 0; k < 7u; ++k)
                        if (!gb.read_se_coef(coef_type, denom, curve.mmr[i][j][k]))
                            return true;
            }
        }
    }

    auto eval_curve = [&](int c, double x) -> double
    {
        const auto &curve = curves[c];
        unsigned piece = 0;
        for (unsigned i = 0; i + 2u < curve.num_pivots; ++i)
            if (x >= curve.pivots[i + 1u])
                piece = i + 1u;
        if (curve.mapping_idc[piece] == 0u)
        {
            double y = curve.poly[piece][0] + curve.poly[piece][1] * x;
            if (curve.order[piece] >= 2u)
                y += curve.poly[piece][2] * x * x;
            return y;
        }
        // MMR: evaluate along neutral cross-section (other channels = 0.5).
        const double s0 = c == 0 ? x : 0.5;
        const double s1 = c == 1 ? x : 0.5;
        const double s2 = c == 2 ? x : 0.5;
        const double terms[7] = {s0, s1, s2, s0 * s1, s0 * s2, s1 * s2, s0 * s1 * s2};
        double y = curve.mmr_const[piece];
        double p[7] = {1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
        for (unsigned j = 0; j < curve.order[piece]; ++j)
            for (unsigned k = 0; k < 7u; ++k)
            {
                p[k] *= terms[k];
                y += curve.mmr[piece][j][k] * p[k];
            }
        return y;
    };

    for (int c = 0; c < 3; ++c)
    {
        const auto &curve = curves[c];
        double c0 = 0.0, c1 = 1.0;
        if (curve.num_pivots == 2u && curve.mapping_idc[0] == 0u && curve.order[0] == 1u)
        {
            c0 = curve.poly[0][0];
            c1 = curve.poly[0][1];
        }
        else
        {
            // Least-squares linear fit over [0, 1].
            constexpr int N = 17;
            double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
            for (int k = 0; k < N; ++k)
            {
                const double x = static_cast<double>(k) / (N - 1);
                const double y = eval_curve(c, x);
                sx += x;
                sy += y;
                sxx += x * x;
                sxy += x * y;
            }
            const double det = N * sxx - sx * sx;
            if (det > 1e-9)
            {
                c1 = (N * sxy - sx * sy) / det;
                c0 = (sy - c1 * sx) / N;
            }
        }
        if (c1 >= 0.01 && c1 <= 4.0 && c0 >= -2.0 && c0 <= 2.0)
        {
            out.offset[c] = static_cast<float>(c0);
            out.scale[c] = static_cast<float>(c1);
        }
    }
    out.has_mapping = true;
    return true;
}

void scan_hevc_dovi_p5(const std::uint8_t *data, std::size_t bytes, bool &saw_sps, bool &saw_rpu,
                       DoviRpuResult &rpu_out)
{
    saw_sps = false;
    saw_rpu = false;
    rpu_out = {};
    std::size_t i = 0;
    while (i + 3u < bytes)
    {
        if (data[i] != 0u || data[i + 1] != 0u)
        {
            ++i;
            continue;
        }
        std::size_t start = 0;
        if (data[i + 2] == 1u)
            start = i + 3u;
        else if (i + 4u < bytes && data[i + 2] == 0u && data[i + 3] == 1u)
            start = i + 4u;
        else
        {
            ++i;
            continue;
        }
        std::size_t next = start;
        while (next + 2u < bytes &&
               !(data[next] == 0u && data[next + 1] == 0u &&
                 (data[next + 2] == 1u ||
                  (next + 3u < bytes && data[next + 2] == 0u && data[next + 3] == 1u))))
            ++next;
        if (next + 2u >= bytes)
            next = bytes;
        if (next >= start + 2u)
        {
            const unsigned nal_type = (data[start] >> 1) & 0x3fu;
            if (nal_type == 33u)
                saw_sps = true;
            else if (nal_type == 62u)
            {
                DoviRpuResult parsed;
                if (parse_dovi_rpu(data + start + 2u, next - (start + 2u), parsed))
                {
                    saw_rpu = true;
                    rpu_out = parsed;
                }
            }
        }
        i = next;
    }
}
} // namespace

iptv_field_parser_t *iptv_field_parser_create(uint32_t codec)
{
    if (codec != 1 && codec != 2)
        return nullptr;
    auto *state = new (std::nothrow) iptv_field_parser;
    if (state)
        state->parser = av_parser_init(codec == 1 ? AV_CODEC_ID_H264 : AV_CODEC_ID_HEVC);
    if (state && state->parser && state->codec)
    {
        state->parser->flags |= PARSER_FLAG_COMPLETE_FRAMES;
        state->codec->codec_id = codec == 1 ? AV_CODEC_ID_H264 : AV_CODEC_ID_HEVC;
        state->codec->codec_type = AVMEDIA_TYPE_VIDEO;
        return state;
    }
    delete state;
    return nullptr;
}
void iptv_field_parser_destroy(iptv_field_parser_t *parser)
{
    delete parser;
}
iptv_field_info_t iptv_field_parse(iptv_field_parser_t *state, const void *data, size_t bytes)
{
    iptv_field_info_t result{};
    if (!state || !data || !bytes || bytes > 8u * 1024u * 1024u)
        return result;
    av_fast_padded_malloc(&state->padded, &state->padded_capacity, bytes);
    if (!state->padded)
        return result;
    std::memcpy(state->padded, data, bytes);
    std::uint8_t *parsed = nullptr;
    int parsed_bytes = 0;
    state->codec->color_primaries = AVCOL_PRI_UNSPECIFIED;
    state->codec->color_trc = AVCOL_TRC_UNSPECIFIED;
    state->codec->colorspace = AVCOL_SPC_UNSPECIFIED;
    state->codec->color_range = AVCOL_RANGE_UNSPECIFIED;
    if (av_parser_parse2(state->parser, state->codec, &parsed, &parsed_bytes, state->padded,
                         static_cast<int>(bytes), AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0) < 0 ||
        !parsed_bytes)
        return result;
    result.color = {static_cast<uint32_t>(state->codec->color_primaries),
                    static_cast<uint32_t>(state->codec->color_trc),
                    static_cast<uint32_t>(state->codec->colorspace),
                    static_cast<uint32_t>(state->codec->color_range),
                    {}};
    const auto side = [&](AVPacketSideDataType type)
    {
        return av_packet_side_data_get(state->codec->coded_side_data,
                                       state->codec->nb_coded_side_data, type);
    };
    if (const auto *sd = side(AV_PKT_DATA_MASTERING_DISPLAY_METADATA);
        sd && sd->size >= sizeof(AVMasteringDisplayMetadata))
    {
        const auto &m = *reinterpret_cast<const AVMasteringDisplayMetadata *>(sd->data);
        const auto coordinate = [](AVRational v)
        { return static_cast<uint16_t>(std::clamp(av_q2d(v) * 50000, 0.0, 50000.0) + .5); };
        if (m.has_primaries && m.has_luminance && m.min_luminance.den > 0 &&
            m.max_luminance.den > 0 && av_q2d(m.min_luminance) >= 0 &&
            av_q2d(m.max_luminance) > av_q2d(m.min_luminance) && av_q2d(m.max_luminance) <= 10000)
        {
            auto &hdr = result.color.hdr;
            hdr.flags |= 1;
            for (unsigned c = 0; c < 3; ++c)
                for (unsigned xy = 0; xy < 2; ++xy)
                    hdr.primaries[c][xy] = coordinate(m.display_primaries[c][xy]);
            for (unsigned xy = 0; xy < 2; ++xy)
                hdr.white[xy] = coordinate(m.white_point[xy]);
            hdr.min_luminance = static_cast<uint32_t>(av_q2d(m.min_luminance) * 10000 + .5);
            hdr.max_luminance = static_cast<uint32_t>(av_q2d(m.max_luminance) * 10000 + .5);
        }
    }
    if (const auto *sd = side(AV_PKT_DATA_CONTENT_LIGHT_LEVEL);
        sd && sd->size >= sizeof(AVContentLightMetadata))
    {
        const auto &m = *reinterpret_cast<const AVContentLightMetadata *>(sd->data);
        if (m.MaxCLL <= 65535 && m.MaxFALL <= 65535)
        {
            result.color.hdr.flags |= 2;
            result.color.hdr.max_cll = static_cast<uint16_t>(m.MaxCLL);
            result.color.hdr.max_fall = static_cast<uint16_t>(m.MaxFALL);
        }
    }
    if (state->codec->codec_id == AV_CODEC_ID_HEVC)
    {
        bool saw_sps = false, saw_rpu = false;
        DoviRpuResult rpu;
        scan_hevc_dovi_p5(state->padded, bytes, saw_sps, saw_rpu, rpu);
        if (saw_sps)
        {
            state->dovi_p5 = false;
            for (int c = 0; c < 3; ++c)
            {
                state->dovi_offset[c] = 0.0f;
                state->dovi_scale[c] = 1.0f;
            }
        }
        if (saw_rpu)
        {
            state->dovi_p5 = rpu.is_p5;
            if (rpu.is_p5 && rpu.has_mapping)
            {
                for (int c = 0; c < 3; ++c)
                {
                    state->dovi_offset[c] = rpu.offset[c];
                    state->dovi_scale[c] = rpu.scale[c];
                }
            }
        }
        if (state->dovi_p5 && !iptv_color_is_hdr10(result.color) &&
            !iptv_color_is_hlg(result.color))
        {
            result.color.hdr.flags |= 4u;
            for (int c = 0; c < 3; ++c)
            {
                result.color.hdr.dovi_offset[c] = state->dovi_offset[c];
                result.color.hdr.dovi_scale[c] = state->dovi_scale[c];
            }
        }
        return result;
    }
    if (state->codec->codec_id != AV_CODEC_ID_H264)
        return result;
    const auto structure = state->parser->picture_structure;
    const auto order = state->parser->field_order;
    if (structure == AV_PICTURE_STRUCTURE_TOP_FIELD ||
        structure == AV_PICTURE_STRUCTURE_BOTTOM_FIELD)
    {
        result.first = structure == AV_PICTURE_STRUCTURE_TOP_FIELD ? 1u : 2u;
        result.field_picture = 1;
        result.count = 2; // The native decoder combines the pair into one surface.
    }
    else if (order == AV_FIELD_TT || order == AV_FIELD_TB || order == AV_FIELD_BB ||
             order == AV_FIELD_BT)
    {
        result.first = order == AV_FIELD_TT || order == AV_FIELD_BT ? 1u : 2u;
        result.count = static_cast<unsigned>(std::clamp(state->parser->repeat_pict + 1, 2, 6));
    }
    const auto rate = state->codec->framerate;
    if (result.first && rate.num > 0 && rate.den > 0)
    {
        const auto duration = UINT64_C(1000000) * rate.den / (UINT64_C(2) * rate.num);
        if (duration >= 1000 && duration <= 1000000)
            result.duration_us = static_cast<std::uint32_t>(duration);
    }
    return result;
}

int iptv_field_decode(iptv_field_parser_t *state, const void *data, size_t bytes, void *output,
                      size_t output_bytes, uint32_t pitch, uint32_t surface_height, uint32_t width,
                      uint32_t height)
{
    if (!state || state->codec->codec_id != AV_CODEC_ID_H264 || !output || (bytes && !data) ||
        bytes > 8u * 1024u * 1024u || !width || !height || width > 1920 || height > 1088 ||
        (width & 1u) || (height & 1u) || pitch < width || pitch > 2048 || (pitch & 1u) ||
        surface_height < height || surface_height > 1088 || (surface_height & 1u) ||
        output_bytes < static_cast<size_t>(pitch) * surface_height * 3 / 2)
        return AVERROR(EINVAL);
    if (!state->decoder)
    {
        const auto *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
        if (!codec)
            return AVERROR_DECODER_NOT_FOUND;
        state->decoder = avcodec_alloc_context3(codec);
        state->packet = av_packet_alloc();
        state->frame = av_frame_alloc();
        if (!state->decoder || !state->packet || !state->frame)
            return AVERROR(ENOMEM);
        state->decoder->thread_count = 4;
        state->decoder->thread_type = FF_THREAD_FRAME;
        state->decoder->max_pixels = 1920 * 1088;
        state->decoder->err_recognition = AV_EF_EXPLODE;
        const int result = avcodec_open2(state->decoder, codec, nullptr);
        if (result < 0)
            return result;
    }
    if (bytes)
    {
        if (state->draining)
            return AVERROR_EOF;
        av_packet_unref(state->packet);
        int result = av_new_packet(state->packet, static_cast<int>(bytes));
        if (result < 0)
            return result;
        std::memcpy(state->packet->data, data, bytes);
        result = avcodec_send_packet(state->decoder, state->packet);
        if (result < 0)
            return result;
    }
    else if (!state->draining)
    {
        const int result = avcodec_send_packet(state->decoder, nullptr);
        if (result < 0)
            return result;
        state->draining = true;
    }
    av_frame_unref(state->frame);
    const int result = avcodec_receive_frame(state->decoder, state->frame);
    if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
        return 0;
    if (result < 0)
        return result;
    const auto &frame = *state->frame;
    if (frame.format != AV_PIX_FMT_YUV420P || frame.width != static_cast<int>(width) ||
        frame.height != static_cast<int>(height) || frame.linesize[0] < frame.width ||
        frame.linesize[1] < frame.width / 2 || frame.linesize[2] < frame.width / 2)
        return AVERROR_INVALIDDATA;
    auto *y = static_cast<std::uint8_t *>(output);
    auto *uv = y + static_cast<size_t>(pitch) * surface_height;
    std::memset(y, 16, static_cast<size_t>(pitch) * surface_height);
    std::memset(uv, 128, static_cast<size_t>(pitch) * surface_height / 2);
    for (unsigned row = 0; row < height; ++row)
        std::memcpy(y + static_cast<size_t>(row) * pitch,
                    frame.data[0] + static_cast<size_t>(row) * frame.linesize[0], width);
    for (unsigned row = 0; row < height / 2; ++row)
        for (unsigned x = 0; x < width / 2; ++x)
        {
            uv[static_cast<size_t>(row) * pitch + x * 2] =
                frame.data[1][static_cast<size_t>(row) * frame.linesize[1] + x];
            uv[static_cast<size_t>(row) * pitch + x * 2 + 1] =
                frame.data[2][static_cast<size_t>(row) * frame.linesize[2] + x];
        }
    return (frame.flags & AV_FRAME_FLAG_INTERLACED) ? 2 : 1;
}

void iptv_field_decoder_reset(iptv_field_parser_t *state)
{
    if (state && state->decoder)
    {
        avcodec_flush_buffers(state->decoder);
        state->draining = false;
    }
}

int iptv_field_bob(void *output, size_t output_bytes, const void *input, size_t input_bytes,
                   uint32_t pitch, uint32_t height, uint32_t width, uint32_t field)
{
    if (!output || !input || field > 1 || !width || width > pitch || (width & 1u) || (pitch & 1u) ||
        height < 4 || (height & 3u) || pitch > 8192 || height > 8192)
        return -1;
    const size_t required = static_cast<size_t>(pitch) * (height + height / 2);
    const auto dst_address = reinterpret_cast<uintptr_t>(output);
    const auto src_address = reinterpret_cast<uintptr_t>(input);
    if (required > output_bytes || required > input_bytes || required > UINTPTR_MAX - dst_address ||
        required > UINTPTR_MAX - src_address ||
        (dst_address < src_address + required && src_address < dst_address + required))
        return -1;
    auto *dst = static_cast<std::uint8_t *>(output);
    const auto *src = static_cast<const std::uint8_t *>(input);
    // ponytail: spatial bob preserves field-rate motion at half vertical detail;
    // a motion-adaptive filter can recover detail if its measured cost allows it.
    for (const auto rows : {height, height / 2})
    {
        for (std::uint32_t y = 0; y < rows; ++y)
        {
            auto *row = dst + static_cast<size_t>(y) * pitch;
            if ((y & 1u) == field)
                std::memcpy(row, src + static_cast<size_t>(y) * pitch, width);
            else
            {
                const auto above = y ? y - 1 : 1;
                const auto below = y + 1 < rows ? y + 1 : y - 1;
                const auto *a = src + static_cast<size_t>(above) * pitch;
                const auto *b = src + static_cast<size_t>(below) * pitch;
                for (std::uint32_t x = 0; x < width; ++x)
                    row[x] = static_cast<std::uint8_t>((a[x] + b[x] + 1u) / 2);
            }
        }
        dst += static_cast<size_t>(rows) * pitch;
        src += static_cast<size_t>(rows) * pitch;
    }
    return 0;
}
