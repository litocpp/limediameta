#include <rstd/test/gtest.hpp>
import limediameta;

using namespace rstd::prelude;
using namespace rstd::literals;
using limediameta::PacketKind;
using limediameta::Metadata;
using limediameta::Error;

TEST(Metadata, SharesPacketsAndBoundsCopies) {
    Metadata metadata;
    EXPECT_FALSE(metadata.wants(PacketKind::Xmp));
    EXPECT_TRUE(metadata.exif().unwrap().is_none());
    {
        auto writer = Metadata::collect(4_usize).unwrap();
        metadata    = writer;
        EXPECT_TRUE(writer.store(PacketKind::Xmp, "large"_bytes).unwrap_err() ==
                    Error::LimitExceeded);
        EXPECT_TRUE(metadata.wants(PacketKind::Xmp));
        auto bytes = writer.allocate(4_usize).unwrap();
        rstd::slice_::copy_from_slice(bytes.deref_mut(), "abcd"_bytes);
        auto address = bytes.as_slice().as_raw_ptr();
        EXPECT_TRUE(writer.store(PacketKind::Xmp, rstd::move(bytes)).is_ok());
        EXPECT_EQ(metadata.bytes(PacketKind::Xmp).unwrap().as_raw_ptr(), address);
        EXPECT_FALSE(metadata.wants(PacketKind::Xmp));
        EXPECT_TRUE(writer.store(PacketKind::Xmp, "ignored"_bytes).is_ok());
        EXPECT_TRUE(writer.store(PacketKind::Exif, "II"_bytes).is_ok());
    }
    EXPECT_EQ(*metadata.bytes(PacketKind::Xmp), "abcd"_bytes);
    EXPECT_TRUE(metadata.exif().unwrap_err() == Error::UnexpectedEof);
    EXPECT_TRUE(metadata.gain_map().unwrap().is_none());
    auto tiny = rstd::alloc::BudgetAllocator<>::try_make(1_usize).unwrap();
    EXPECT_TRUE(
        Metadata::collect(8_usize, limediameta::SharedAllocator::make(tiny.clone())).unwrap_err() ==
        Error::Allocation);
}

TEST(Metadata, ParsesGainMapWithoutBorrowingItsPacket) {
    auto                         metadata = Metadata::collect().unwrap();
    limediameta::GainMapMetadata gain;
    gain.multichannel                      = true;
    gain.channels[2_usize].gamma.numerator = 3_u32;
    {
        auto bytes = gain.serialize().unwrap();
        metadata.store(PacketKind::GainMap, bytes.as_slice()).unwrap();
    }
    auto parsed = metadata.gain_map().unwrap().unwrap();
    metadata    = Metadata {};
    EXPECT_EQ(parsed.channel_count(), 3_usize);
    EXPECT_EQ(parsed.channels[2_usize].gamma.numerator, 3_u32);
}
