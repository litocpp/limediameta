#include <rstd/test/gtest.hpp>
import limediameta;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace
{
using limediameta::GainMapMetadata;
using limediameta::Error;

constexpr auto single_channel = "\x00\x00\x00\x00\x40\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00"
                                "\x03\x00\x00\x00\x01\xff\xff\xff\xff\x00\x00\x00\x02\x00\x00\x00"
                                "\x03\x00\x00\x00\x01\x00\x00\x00\x01\x00\x00\x00\x01\x00\x00\x00"
                                "\x01\x00\x00\x00\x40\x00\x00\x00\x01\x00\x00\x00\x40"_bytes;
} // namespace

TEST(GainMapMetadata, PreservesFractionsAndRejectsTruncation) {
    for (usize i {}; i < single_channel.len(); ++i)
        EXPECT_TRUE(GainMapMetadata::parse(single_channel.subslice(0_usize, i)).unwrap_err() ==
                    Error::UnexpectedEof);
    auto map = GainMapMetadata::parse(single_channel).unwrap();
    ASSERT_EQ(map.channel_count(), 1_usize);
    EXPECT_TRUE(map.use_base_color_space);
    EXPECT_EQ(map.alternate_hdr_headroom.numerator, 3_u32);
    EXPECT_EQ(map.channels[0_usize].minimum.numerator, i32(-1));
    EXPECT_EQ(map.channels[0_usize].minimum.denominator, 2_u32);
    EXPECT_EQ(map.channels[0_usize].gamma.numerator, 1_u32);
    EXPECT_EQ(map.channels[0_usize].base_offset.denominator, 64_u32);
    auto bytes = map.serialize(61_usize).unwrap();
    EXPECT_EQ(bytes.as_slice(), single_channel);
    EXPECT_TRUE(map.serialize(60_usize).unwrap_err() == Error::LimitExceeded);
}

TEST(GainMapMetadata, RetainsSeparateChannelOffsetsAndExactSignedLimits) {
    GainMapMetadata map;
    map.multichannel                  = true;
    map.use_base_color_space          = false;
    map.base_hdr_headroom             = { 3_u32, 2_u32 };
    map.channels[1_usize].base_offset = { i32(-5), 100_u32 };
    map.channels[2_usize].minimum     = { i32::MIN, u32::MAX };
    map.channels[2_usize].maximum     = { i32::MAX, u32::MAX };
    auto encoded                      = map.serialize().unwrap();
    ASSERT_EQ(encoded.len(), 141_usize);
    EXPECT_EQ(encoded[4_usize], 0x80_u8);
    auto decoded = GainMapMetadata::parse(encoded.as_slice()).unwrap();
    EXPECT_FALSE(decoded.use_base_color_space);
    EXPECT_EQ(decoded.channel_count(), 3_usize);
    EXPECT_EQ(decoded.channels[1_usize].base_offset.numerator, i32(-5));
    EXPECT_EQ(decoded.channels[2_usize].minimum.numerator, i32::MIN);
    EXPECT_EQ(decoded.channels[2_usize].maximum.numerator, i32::MAX);
    decoded.channels[2_usize].minimum = { i32(2), 3_u32 };
    EXPECT_TRUE(decoded.serialize().unwrap_err() == Error::InvalidData);
}

TEST(GainMapMetadata, RejectsBadFractionsReservedFlagsAndUnsupportedVersions) {
    auto bytes      = GainMapMetadata::parse(single_channel).unwrap().serialize().unwrap();
    bytes[12_usize] = 0_u8;
    EXPECT_TRUE(GainMapMetadata::parse(bytes.as_slice()).unwrap_err() == Error::InvalidData);
    bytes[12_usize] = 1_u8;
    bytes[40_usize] = 0_u8;
    EXPECT_TRUE(GainMapMetadata::parse(bytes.as_slice()).unwrap_err() == Error::InvalidData);
    bytes[40_usize] = 1_u8;
    bytes[4_usize]  = 0x48_u8;
    EXPECT_TRUE(GainMapMetadata::parse(bytes.as_slice()).unwrap_err() == Error::Unsupported);
    bytes[4_usize] = 0x40_u8;
    bytes[1_usize] = 1_u8;
    EXPECT_TRUE(GainMapMetadata::parse(bytes.as_slice()).unwrap_err() == Error::Unsupported);
    bytes[1_usize] = 0_u8;
    bytes.push(0_u8);
    EXPECT_TRUE(GainMapMetadata::parse(bytes.as_slice()).unwrap_err() == Error::InvalidData);
}
