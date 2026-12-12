#include <rstd/test/gtest.hpp>
import limediameta;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace
{
using limediameta::ByteOrder;
using limediameta::DirectoryKind;
using limediameta::Error;
using limediameta::Exif;
using limediameta::Tag;
using limediameta::Type;

constexpr auto big = "MM\0\x2a\0\0\0\x08\0\x02"
                     "\x01\x12\0\x03\0\0\0\x01\0\x02\xaa\x55"
                     "\x01\x1a\0\x05\0\0\0\x01\0\0\0\x26"
                     "\0\0\0\0\0\0\x01\x2c\0\0\0\x02"_bytes;

// Root, Exif, GPS, interoperability, thumbnail and two SubIFDs with an external pointer array.
constexpr auto tree = "II\x2a\0\x08\0\0\0\x05\0"
                      "\x12\x01\x03\0\x01\0\0\0\x06\0\xaa\x55"
                      "\x4a\x01\x04\0\x02\0\0\0\xc2\0\0\0"
                      "\x69\x87\x04\0\x01\0\0\0\x4a\0\0\0"
                      "\x25\x88\x04\0\x01\0\0\0\x68\0\0\0"
                      "\xff\xff\xde\xc0\xff\xff\xff\xff\x11\x22\x33\x44"
                      "\x8c\0\0\0"
                      "\x02\0\x7c\x92\x07\0\x08\0\0\0\xca\0\0\0"
                      "\x05\xa0\x04\0\x01\0\0\0\x7a\0\0\0\0\0\0\0"
                      "\x01\0\x01\0\x02\0\x02\0\0\0N\0\0\0\0\0\0\0"
                      "\x01\0\x01\0\x02\0\x04\0\0\0R98\0\0\0\0\0"
                      "\x01\0\x12\x01\x03\0\x01\0\0\0\x08\0\0\0\0\0\0\0"
                      "\x01\0\0\x01\x04\0\x01\0\0\0\0\x04\0\0\0\0\0\0"
                      "\x01\0\0\x01\x04\0\x01\0\0\0\0\x08\0\0\0\0\0\0"
                      "\x9e\0\0\0\xb0\0\0\0"
                      "MakerRAW"_bytes;

auto modified(usize index, u8 value) -> limediameta::MetaResult<Exif> {
    limediameta::Bytes bytes;
    bytes.extend_from_slice(tree);
    bytes[index] = value;
    return Exif::from_bytes(rstd::move(bytes));
}
} // namespace

TEST(Exif, ReadsBigEndianAndChecksEveryPrefix) {
    auto exif = Exif::parse(big).unwrap();
    EXPECT_TRUE(exif.byte_order() == ByteOrder::Big);
    EXPECT_EQ(exif.orientation().unwrap(), 2_u16);
    auto field = exif.directories()[0_usize].field(Tag::XResolution).unwrap();
    EXPECT_EQ(field.count(), 1_u32);
    EXPECT_TRUE(field.type() == Type::Rational);
    EXPECT_EQ(field.number().unwrap(), 150_f64);
    EXPECT_TRUE(field.number(1_usize).is_none());
    EXPECT_TRUE(field.unsigned_value().is_none());
    EXPECT_TRUE(exif.bytes().as_raw_ptr() == big.as_raw_ptr());
    for (usize end {}; end < big.len(); ++end)
        EXPECT_TRUE(Exif::parse(big.subslice(0_usize, end)).unwrap_err() == Error::UnexpectedEof);
}

TEST(Exif, FollowsSubIfdsAndPreservesPrivateEntries) {
    auto exif = Exif::parse(tree).unwrap();
    auto dirs = exif.directories();
    ASSERT_EQ(dirs.len(), 7_usize);
    EXPECT_TRUE(exif.byte_order() == ByteOrder::Little);
    EXPECT_EQ(exif.orientation().unwrap(), 6_u16);
    auto camera  = exif.directory_index(DirectoryKind::Exif).unwrap();
    auto gps     = exif.directory_index(DirectoryKind::Gps).unwrap();
    auto interop = exif.directory_index(DirectoryKind::Interoperability).unwrap();
    auto thumb   = exif.directory_index(DirectoryKind::Thumbnail).unwrap();
    auto sub     = exif.directory_index(DirectoryKind::SubIfd, 1_usize).unwrap();
    EXPECT_TRUE(exif.directory_index(DirectoryKind::SubIfd, 2_usize).is_none());
    EXPECT_EQ(dirs[0_usize].next_offset(), 140_u32);
    EXPECT_EQ(dirs[interop].parent().unwrap(), camera);
    EXPECT_EQ(dirs[interop].field(1_u16)->ascii().unwrap(), "R98"_bytes);
    EXPECT_EQ(dirs[gps].field(1_u16)->ascii().unwrap(), "N"_bytes);
    EXPECT_EQ(dirs[camera].field(Tag::MakerNote)->value().unwrap(), "MakerRAW"_bytes);
    EXPECT_EQ(dirs[thumb].field(Tag::Orientation)->unsigned_value().unwrap(), 8_u32);
    EXPECT_EQ(dirs[sub].field(Tag::ImageWidth)->unsigned_value().unwrap(), 2048_u32);
    auto opaque = dirs[0_usize].field(65535_u16).unwrap();
    EXPECT_TRUE(opaque.value().is_none());
    EXPECT_TRUE(opaque.number().is_none());
    EXPECT_EQ(opaque.raw_entry(), tree.subslice(58_usize, 12_usize));
}

TEST(Exif, RejectsCyclesAliasesAndCorruptLengths) {
    EXPECT_TRUE(Exif::parse("MM\0\x2b\0\0\0\x08"_bytes).unwrap_err() == Error::Unsupported);
    EXPECT_TRUE(Exif::parse("XX\0\x2a\0\0\0\x08"_bytes).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(modified(42_usize, 8_u8).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(modified(54_usize, 74_u8).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(modified(70_usize, 8_u8).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(modified(84_usize, 1_u8).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(modified(84_usize, 255_u8).unwrap_err() == Error::UnexpectedEof);
    EXPECT_TRUE(modified(84_usize, 84_u8).unwrap_err() == Error::InvalidData);
    EXPECT_TRUE(modified(38_usize, 2_u8).is_err());
    EXPECT_TRUE(modified(18_usize, 9_u8).unwrap().orientation().is_none());
}

TEST(Exif, EnforcesAggregateBudgetsAndKeepsMovedStorageAlive) {
    EXPECT_TRUE(Exif::parse(tree, { .max_input_bytes = tree.len() - 1_usize }).unwrap_err() ==
                Error::LimitExceeded);
    EXPECT_TRUE(Exif::parse(tree, { .max_directories = 6_usize }).unwrap_err() ==
                Error::LimitExceeded);
    EXPECT_TRUE(Exif::parse(tree, { .max_entries = 11_usize }).unwrap_err() ==
                Error::LimitExceeded);
    EXPECT_TRUE(Exif::parse(tree, { .max_directories = 7_usize, .max_entries = 12_usize }).is_ok());
    auto tiny = rstd::alloc::BudgetAllocator<>::try_make(1_usize).unwrap();
    EXPECT_TRUE(
        Exif::parse(tree, {}, limediameta::SharedAllocator::make(tiny.clone())).unwrap_err() ==
        Error::Allocation);
    EXPECT_EQ(tiny.statistics().live_bytes, 0_usize);
    limediameta::Bytes bytes;
    bytes.extend_from_slice(big);
    const auto address = bytes.as_slice().as_raw_ptr();
    auto       exif    = Exif::from_bytes(rstd::move(bytes)).unwrap();
    auto       moved   = rstd::move(exif);
    EXPECT_TRUE(exif.bytes().is_empty());
    EXPECT_TRUE(moved.bytes().as_raw_ptr() == address);
    EXPECT_EQ(moved.orientation().unwrap(), 2_u16);
}

TEST(Exif, InlineEditsPreservePaddingAndUnknownFields) {
    auto exif   = Exif::parse(tree).unwrap();
    auto result = exif.with_orientation(1_u16, tree.len()).unwrap();
    ASSERT_EQ(result.len(), tree.len());
    for (usize i {}; i < tree.len(); ++i) EXPECT_EQ(result[i], i == 18_usize ? 1_u8 : tree[i]);
    EXPECT_EQ(exif.orientation().unwrap(), 6_u16);
    auto be = Exif::parse(big).unwrap().with_orientation(7_u16).unwrap();
    EXPECT_EQ(be[18_usize], 0_u8);
    EXPECT_EQ(be[19_usize], 7_u8);
    EXPECT_EQ(be[20_usize], 0xaa_u8);
    EXPECT_EQ(Exif::parse(be.as_slice()).unwrap().orientation().unwrap(), 7_u16);
}

TEST(Exif, RelocatesOnlyTheUpdatedDirectoryAndRelinksItsParent) {
    auto exif   = Exif::parse(tree).unwrap();
    auto sub    = exif.directory_index(DirectoryKind::SubIfd, 1_usize).unwrap();
    auto result = exif.with_field(sub, { 0x010f_u16, Type::Ascii, "Model X\0"_bytes }).unwrap();
    for (usize i {}; i < tree.len(); ++i) EXPECT_EQ(result[i], i == 198_usize ? 210_u8 : tree[i]);
    auto updated = Exif::from_bytes(rstd::move(result)).unwrap();
    EXPECT_EQ(updated.directories()[sub].offset(), tree.len());
    EXPECT_EQ(updated.directories()[sub].field(Tag::Make)->ascii().unwrap(), "Model X"_bytes);
    auto camera = updated.directory_index(DirectoryKind::Exif).unwrap();
    auto data =
        updated.with_field(camera, { 0x927c_u16, Type::Undefined, "Other note"_bytes }).unwrap();
    auto final = Exif::parse(data.as_slice()).unwrap();
    EXPECT_EQ(final.directories()[camera].field(Tag::MakerNote)->value().unwrap(),
              "Other note"_bytes);
    EXPECT_EQ(final.bytes().subslice(202_usize, 8_usize), "MakerRAW"_bytes);
    EXPECT_EQ(final.directories()[0_usize].field(65535_u16)->raw_entry(),
              tree.subslice(58_usize, 12_usize));
    EXPECT_EQ(final.directories()[sub].field(Tag::ImageWidth)->unsigned_value().unwrap(), 2048_u32);
}
