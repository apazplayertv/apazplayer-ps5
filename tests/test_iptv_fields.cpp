// ProsperoTV - Real H.264 field metadata and reference-safe NV12 reconstruction.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
#include "iptv_fields.h"
#include <gtest/gtest.h>
#include <array>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

TEST(Fields, HevcColorFollowsEachAccessUnitWithoutMistakingMain10ForHdr)
{
    std::unique_ptr<iptv_field_parser_t, decltype(&iptv_field_parser_destroy)> parser(
        iptv_field_parser_create(2), iptv_field_parser_destroy);
    ASSERT_TRUE(parser);
    const struct
    {
        const char *name;
        iptv_color_info_t color;
        bool hdr;
    } cases[] = {{"pq", {9, 16, 9, 1, {}}, true},      {"sdr", {1, 1, 1, 1, {}}, false},
                 {"full", {9, 16, 9, 2, {}}, false},   {"hlg", {9, 18, 9, 1, {}}, false},
                 {"unknown", {2, 2, 2, 1, {}}, false}, {"pq", {9, 16, 9, 1, {}}, true}};
    for (const auto &item : cases)
    {
        SCOPED_TRACE(item.name);
        std::ifstream file(std::string("build/media-tests/fixtures/color-") + item.name + ".hevc",
                           std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        ASSERT_FALSE(bytes.empty());
        const auto info = iptv_field_parse(parser.get(), bytes.data(), bytes.size());
        EXPECT_EQ(info.color.primaries, item.color.primaries);
        EXPECT_EQ(info.color.transfer, item.color.transfer);
        EXPECT_EQ(info.color.matrix, item.color.matrix);
        EXPECT_EQ(info.color.range, item.color.range);
        EXPECT_EQ(bool(iptv_color_is_hdr10(info.color)), item.hdr);
        if (std::string_view(item.name) == "pq")
        {
            EXPECT_EQ(info.color.hdr.flags, 3u);
            EXPECT_EQ(info.color.hdr.max_luminance, 10000000u);
            EXPECT_EQ(info.color.hdr.min_luminance, 50u);
            EXPECT_EQ(info.color.hdr.primaries[0][0], 34000u);
            EXPECT_EQ(info.color.hdr.primaries[1][1], 34500u);
            EXPECT_EQ(info.color.hdr.white[0], 15635u);
            EXPECT_EQ(info.color.hdr.max_cll, 1000u);
            EXPECT_EQ(info.color.hdr.max_fall, 400u);
        }
        else
            EXPECT_EQ(info.color.hdr.flags, 0u); // New sequence cannot retain old mastering data.
        EXPECT_EQ(info.first, 0u);
    }
    EXPECT_FALSE(iptv_color_is_hdr10(iptv_field_parse(parser.get(), nullptr, 0).color));
    EXPECT_EQ(iptv_field_parser_create(0), nullptr);
}

TEST(Fields, ReadsActualTopBottomAndProgressivePictures)
{
    for (const auto expected : {0u, 1u, 2u})
    {
        const auto name =
            std::string("build/media-tests/fixtures/fields-") + std::to_string(expected) + ".h264";
        std::ifstream file(name, std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        ASSERT_FALSE(bytes.empty()) << name;
        std::vector<std::size_t> starts;
        for (std::size_t i = 0; i + 4 < bytes.size(); ++i)
            if (bytes[i] == 0 && bytes[i + 1] == 0 && bytes[i + 2] == 0 && bytes[i + 3] == 1 &&
                (bytes[i + 4] & 31) == 9)
                starts.push_back(i);
        ASSERT_EQ(starts.size(), 25u);
        starts.push_back(bytes.size());
        std::unique_ptr<iptv_field_parser_t, decltype(&iptv_field_parser_destroy)> parser(
            iptv_field_parser_create(1), iptv_field_parser_destroy);
        ASSERT_TRUE(parser);
        constexpr unsigned pitch = 176, height = 96;
        std::vector<std::uint8_t> surface(pitch * height * 3 / 2 + 16, 0xee);
        std::vector<std::vector<std::uint8_t>> pictures;
        unsigned decoded = 0;
        const auto decode = [&](const void *data, size_t bytes)
        {
            const int result = iptv_field_decode(parser.get(), data, bytes, surface.data(),
                                                 surface.size() - 16, pitch, height, 160, height);
            EXPECT_GE(result, 0);
            if (result > 0)
            {
                ++decoded;
                pictures.push_back(surface);
                EXPECT_EQ(result, expected ? 2 : 1);
                for (unsigned y = 0; y < height * 3 / 2; ++y)
                    for (unsigned x = 160; x < pitch; ++x)
                        EXPECT_EQ(surface[y * pitch + x], y < height ? 16 : 128);
                EXPECT_EQ(surface.back(), 0xee);
            }
            return result;
        };
        for (std::size_t i = 0; i + 1 < starts.size(); ++i)
        {
            const auto info =
                iptv_field_parse(parser.get(), bytes.data() + starts[i], starts[i + 1] - starts[i]);
            EXPECT_EQ(info.first, expected) << name << " picture " << i;
            EXPECT_EQ(info.field_picture, 0u); // MBAFF uses a complete coded picture.
            EXPECT_EQ(info.count, expected ? 2u : 0u);
            EXPECT_EQ(info.duration_us, expected ? 20000u : 0u);
            ASSERT_GE(decode(bytes.data() + starts[i], starts[i + 1] - starts[i]), 0);
        }
        for (unsigned i = 0; i < 25 && decode(nullptr, 0) > 0; ++i)
        {
        }
        EXPECT_EQ(decoded, 25u);
        const auto reference = pictures;
        iptv_field_decoder_reset(parser.get());
        for (std::size_t i = 0; i < 5; ++i)
            ASSERT_GE(decode(bytes.data() + starts[i], starts[i + 1] - starts[i]), 0);
        // Seek while frame threads still retain old pictures. Replaying the
        // keyframe must reproduce the exact sequence, without stale output.
        iptv_field_decoder_reset(parser.get());
        decoded = 0;
        pictures.clear();
        for (std::size_t i = 0; i + 1 < starts.size(); ++i)
            ASSERT_GE(decode(bytes.data() + starts[i], starts[i + 1] - starts[i]), 0);
        for (unsigned i = 0; i < 25 && decode(nullptr, 0) > 0; ++i)
        {
        }
        EXPECT_EQ(decoded, 25u);
        EXPECT_EQ(pictures, reference);
        EXPECT_LT(iptv_field_decode(parser.get(), nullptr, 0, surface.data(), 1, pitch, height, 160,
                                    height),
                  0);
        EXPECT_LT(iptv_field_decode(parser.get(), bytes.data(), SIZE_MAX, surface.data(),
                                    surface.size(), pitch, height, 160, height),
                  0);
        EXPECT_EQ(iptv_field_parse(parser.get(), nullptr, 4).first, 0u);
        EXPECT_EQ(iptv_field_parse(parser.get(), bytes.data(), SIZE_MAX).first, 0u);
    }
}

TEST(Fields, EachFieldKeepsItsOwnMomentAndLeavesSourceAndPaddingIntact)
{
    constexpr unsigned pitch = 12, height = 8, width = 8;
    std::array<std::uint8_t, pitch * height * 3 / 2> source{}, output;
    for (unsigned y = 0; y < height * 3 / 2; ++y)
        for (unsigned x = 0; x < pitch; ++x)
            source[y * pitch + x] = (y & 1) ? 180 + y * 2 : 40 + y * 4;
    const auto original = source;
    for (const unsigned field : {0u, 1u})
    {
        output.fill(0xee);
        ASSERT_EQ(iptv_field_bob(output.data(), output.size(), source.data(), source.size(), pitch,
                                 height, width, field),
                  0);
        unsigned base = 0;
        for (const unsigned rows : {height, height / 2})
        {
            for (unsigned y = 0; y < rows; ++y)
            {
                const unsigned a = (y & 1) == field ? y : y ? y - 1 : 1;
                const unsigned b = (y & 1) == field ? y : y + 1 < rows ? y + 1 : y - 1;
                const unsigned expected =
                    (source[(base + a) * pitch] + source[(base + b) * pitch] + 1) / 2;
                for (unsigned x = 0; x < pitch; ++x)
                    EXPECT_EQ(output[(base + y) * pitch + x], x < width ? expected : 0xee);
            }
            base += rows;
        }
        EXPECT_EQ(source, original);
    }
    EXPECT_NE(iptv_field_bob(source.data(), source.size(), source.data(), source.size(), pitch,
                             height, width, 0),
              0);
    EXPECT_NE(iptv_field_bob(output.data(), output.size() - 1, source.data(), source.size(), pitch,
                             height, width, 0),
              0);
    EXPECT_NE(iptv_field_bob(output.data(), output.size(), source.data(), source.size(), pitch,
                             height, width, 2),
              0);
}

TEST(Fields, DetectsDolbyVisionProfile5WithoutMisclassifyingHdr10OrSdr)
{
    auto make_rpu_nal = [](unsigned profile, unsigned full_range)
    {
        std::vector<std::uint8_t> nal = {0x00, 0x00, 0x00, 0x01, 0x7c, 0x01, 0x19};
        std::uint64_t bits = 0;
        unsigned count = 0;
        auto push = [&](std::uint32_t value, unsigned width)
        {
            bits = (bits << width) | (value & ((UINT64_C(1) << width) - 1u));
            count += width;
        };
        push(2u, 6u);          // rpu_type = 2
        push(0x012u, 11u);     // rpu_format = 18
        push(profile, 4u);     // vdr_rpu_profile
        push(0u, 4u);          // vdr_rpu_level
        push(1u, 1u);          // vdr_seq_info_present_flag
        push(0u, 1u);          // chroma_resampling_explicit_filter_flag
        push(0u, 2u);          // coef_data_type = fixed
        push(0b000011000u, 9u); // ue(23) coef_log2_denom
        push(1u, 2u);          // vdr_rpu_normalized_idc
        push(full_range, 1u);  // bl_video_full_range_flag
        push(0u, 7u);          // pad to byte boundary
        const unsigned total_bytes = (count + 7u) / 8u;
        bits <<= (total_bytes * 8u - count);
        for (unsigned i = total_bytes; i-- > 0;)
            nal.push_back(static_cast<std::uint8_t>((bits >> (i * 8u)) & 0xffu));
        return nal;
    };

    auto load = [](const char *name)
    {
        std::ifstream file(std::string("build/media-tests/fixtures/color-") + name + ".hevc",
                           std::ios::binary);
        return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(file), {}};
    };

    std::unique_ptr<iptv_field_parser_t, decltype(&iptv_field_parser_destroy)> parser(
        iptv_field_parser_create(2), iptv_field_parser_destroy);
    ASSERT_TRUE(parser);

    auto dv5 = load("unknown");
    ASSERT_FALSE(dv5.empty());
    const auto rpu_p5 = make_rpu_nal(0u, 1u);
    dv5.insert(dv5.end(), rpu_p5.begin(), rpu_p5.end());
    const auto dv5_info = iptv_field_parse(parser.get(), dv5.data(), dv5.size());
    EXPECT_TRUE(iptv_color_is_dovi_p5(dv5_info.color));
    EXPECT_FALSE(iptv_color_is_hdr10(dv5_info.color));
    EXPECT_FALSE(iptv_color_is_hlg(dv5_info.color));

    // Profile 8.1 RPU on HDR10 must stay HDR10, not Profile 5.
    auto dv8 = load("pq");
    ASSERT_FALSE(dv8.empty());
    const auto rpu_p8 = make_rpu_nal(1u, 0u);
    dv8.insert(dv8.end(), rpu_p8.begin(), rpu_p8.end());
    const auto dv8_info = iptv_field_parse(parser.get(), dv8.data(), dv8.size());
    EXPECT_TRUE(iptv_color_is_hdr10(dv8_info.color));
    EXPECT_FALSE(iptv_color_is_dovi_p5(dv8_info.color));

    // New SDR sequence clears any previous DV5 state.
    const auto sdr = load("sdr");
    ASSERT_FALSE(sdr.empty());
    const auto sdr_info = iptv_field_parse(parser.get(), sdr.data(), sdr.size());
    EXPECT_FALSE(iptv_color_is_dovi_p5(sdr_info.color));
    EXPECT_FALSE(iptv_color_is_hdr10(sdr_info.color));
}
