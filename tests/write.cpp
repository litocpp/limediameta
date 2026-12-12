#include <rstd/test/gtest.hpp>
import limediameta;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace
{
using limediameta::ByteOrder;
using limediameta::Error;
using limediameta::Exif;
using limediameta::FieldValue;
using limediameta::Tag;
using limediameta::Type;

constexpr array<FieldValue, 3> model {
    FieldValue { 0x010f_u16, Type::Ascii, "Acme\0"_bytes },
    FieldValue { 0x0112_u16, Type::Short, "\0\x06"_bytes },
    FieldValue { 0xc001_u16, Type::Undefined, "private"_bytes }
};
} // namespace

TEST(ExifWriter, CreatesSortedBigEndianTiffWithAlignedOutOfLineData) {
    auto bytes = Exif::create(model.as_slice(), ByteOrder::Big).unwrap();
    EXPECT_EQ(bytes.len(), 63_usize);
    EXPECT_EQ(bytes.as_slice().subslice(0_usize, 10_usize), "MM\0\x2a\0\0\0\x08\0\x03"_bytes);
    EXPECT_EQ(bytes.as_slice().subslice(50_usize, 13_usize), "Acme\0\0private"_bytes);
    auto        exif = Exif::from_bytes(rstd::move(bytes)).unwrap();
    const auto& root = exif.directories()[0_usize];
    EXPECT_EQ(root.field(Tag::Make)->ascii().unwrap(), "Acme"_bytes);
    EXPECT_EQ(root.field(0xc001_u16)->value().unwrap(), "private"_bytes);
    EXPECT_EQ(exif.orientation().unwrap(), 6_u16);
    auto unchanged = exif.with_field(0_usize, model[0_usize], 63_usize).unwrap();
    EXPECT_EQ(unchanged.as_slice(), exif.bytes());
    auto changed    = exif.with_field(0_usize, { 0x010f_u16, Type::Ascii, "F\0"_bytes }).unwrap();
    auto short_name = Exif::parse(changed.as_slice()).unwrap();
    EXPECT_EQ(short_name.directories()[0_usize].field(Tag::Make)->ascii().unwrap(), "F"_bytes);
    EXPECT_EQ(short_name.bytes().subslice(50_usize, 13_usize), "Acme\0\0private"_bytes);
}

TEST(ExifWriter, RemovesAndReinsertsOrientationWithoutMovingPrivateData) {
    auto exif = Exif::from_bytes(Exif::create(model.as_slice(), ByteOrder::Big).unwrap()).unwrap();
    auto removed = exif.without_field(0_usize, 0x0112_u16).unwrap();
    auto updated = Exif::from_bytes(rstd::move(removed)).unwrap();
    EXPECT_TRUE(updated.orientation().is_none());
    EXPECT_EQ(updated.directories()[0_usize].offset(), 64_usize);
    EXPECT_EQ(updated.directories()[0_usize].fields().len(), 2_usize);
    EXPECT_EQ(updated.bytes().subslice(8_usize, 55_usize),
              exif.bytes().subslice(8_usize, 55_usize));
    auto same = updated.without_field(0_usize, 0x0112_u16).unwrap();
    EXPECT_EQ(same.as_slice(), updated.bytes());
    auto back = Exif::from_bytes(updated.with_orientation(3_u16).unwrap()).unwrap();
    EXPECT_EQ(back.orientation().unwrap(), 3_u16);
    EXPECT_EQ(back.directories()[0_usize].fields()[1_usize].tag(), 0x0112_u16);
    EXPECT_EQ(back.directories()[0_usize].field(0xc001_u16)->value().unwrap(), "private"_bytes);
}

TEST(ExifWriter, ConvertsSignedFloatingAndRationalValuesByIndex) {
    constexpr array<FieldValue, 7> values {
        FieldValue { 1_u16, Type::SByte, "\x80\xff"_bytes },
        FieldValue { 2_u16, Type::SShort, "\x00\x80\xff\xff"_bytes },
        FieldValue { 3_u16, Type::SLong, "\xf0\xff\xff\xff"_bytes },
        FieldValue { 4_u16, Type::SRational, "\xfd\xff\xff\xff\x02\0\0\0"_bytes },
        FieldValue { 5_u16, Type::Float, "\0\0\xc0\x3f"_bytes },
        FieldValue { 6_u16, Type::Double, "\0\0\0\0\0\0\xf0\xbf"_bytes },
        FieldValue { 7_u16, Type::Rational, "\x04\0\0\0\0\0\0\0"_bytes }
    };
    auto        exif = Exif::from_bytes(Exif::create(values.as_slice()).unwrap()).unwrap();
    const auto& root = exif.directories()[0_usize];
    EXPECT_EQ(root.field(1_u16)->signed_value().unwrap(), i32(-128));
    EXPECT_EQ(root.field(2_u16)->signed_value(1_usize).unwrap(), i32(-1));
    EXPECT_TRUE(root.field(2_u16)->signed_value(2_usize).is_none());
    EXPECT_EQ(root.field(3_u16)->number().unwrap(), f64(-16));
    EXPECT_EQ(root.field(4_u16)->number().unwrap(), f64(-1.5));
    EXPECT_EQ(root.field(5_u16)->number().unwrap(), f64(1.5));
    EXPECT_EQ(root.field(6_u16)->number().unwrap(), f64(-1));
    EXPECT_TRUE(root.field(7_u16)->number().is_none());
}

TEST(ExifWriter, RejectsInvalidValuesUnboundedGrowthAndUnownedLinks) {
    EXPECT_TRUE(Exif::create(model.as_slice(), ByteOrder::Big, 62_usize).unwrap_err() ==
                Error::LimitExceeded);
    constexpr array<FieldValue, 2> unordered { model[2_usize], model[0_usize] };
    EXPECT_TRUE(Exif::create(unordered.as_slice()).unwrap_err() == Error::InvalidData);
    auto exif = Exif::from_bytes(Exif::create(model.as_slice(), ByteOrder::Big).unwrap()).unwrap();
    EXPECT_TRUE(exif.with_orientation(0_u16).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(exif.with_orientation(9_u16).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(exif.with_orientation(1_u16, 62_usize).unwrap_err() == Error::LimitExceeded);
    EXPECT_TRUE(exif.without_field(0_usize, 0x0112_u16, 93_usize).unwrap_err() ==
                Error::LimitExceeded);
    EXPECT_TRUE(exif.without_field(1_usize, 1_u16).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(exif.with_field(0_usize, { 0x0110_u16, Type::Ascii, "Bad"_bytes }).unwrap_err() ==
                Error::InvalidData);
    EXPECT_TRUE(exif.with_field(0_usize, { 1_u16, Type::Short, "\x42"_bytes }).unwrap_err() ==
                Error::InvalidData);
    EXPECT_TRUE(
        exif.with_field(0_usize, { 0x8769_u16, Type::Long, "\0\0\0\x08"_bytes }).unwrap_err() ==
        Error::Unsupported);
    auto tiny = rstd::alloc::BudgetAllocator<>::try_make(1_usize).unwrap();
    EXPECT_TRUE(
        exif.with_orientation(1_u16, usize::MAX, limediameta::SharedAllocator::make(tiny.clone()))
            .unwrap_err() == Error::Allocation);
    EXPECT_EQ(tiny.statistics().live_bytes, 0_usize);
}
