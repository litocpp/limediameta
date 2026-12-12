module limediameta;
import :types;
import :gain_map;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace limediameta
{
namespace
{
auto serialized_size(const GainMapMetadata& metadata) -> usize {
    return 5_usize + 8_usize * (2_usize + 5_usize * metadata.channel_count());
}

auto valid(const GainMapMetadata& metadata) -> bool {
    if (metadata.base_hdr_headroom.denominator == u32() ||
        metadata.alternate_hdr_headroom.denominator == u32())
        return false;
    for (usize i {}; i < metadata.channel_count(); ++i) {
        const auto& channel = metadata.channels[i];
        if (channel.minimum.denominator == u32() || channel.maximum.denominator == u32() ||
            channel.gamma.numerator == u32() || channel.gamma.denominator == u32() ||
            channel.base_offset.denominator == u32() ||
            channel.alternate_offset.denominator == u32())
            return false;
        const auto& lower = channel.minimum;
        const auto& upper = channel.maximum;
        if (lower.numerator.as_cast<i64>() * upper.denominator.as_cast<i64>() >
            upper.numerator.as_cast<i64>() * lower.denominator.as_cast<i64>())
            return false;
    }
    return true;
}

void visit_fractions(auto& metadata, auto visit) {
    visit(metadata.base_hdr_headroom);
    visit(metadata.alternate_hdr_headroom);
    for (usize i {}; i < metadata.channel_count(); ++i) {
        auto& channel = metadata.channels[i];
        visit(channel.minimum);
        visit(channel.maximum);
        visit(channel.gamma);
        visit(channel.base_offset);
        visit(channel.alternate_offset);
    }
}
} // namespace

auto GainMapMetadata::parse(slice<u8> data) -> MetaResult<GainMapMetadata> {
    if (data.len() < 5_usize) return Err(Error::UnexpectedEof);
    if (read_u16(data, 0_usize, ByteOrder::Big) != u16() ||
        read_u16(data, 2_usize, ByteOrder::Big) != u16())
        return Err(Error::Unsupported);
    const auto flags = data[4_usize].to_primitive();
    if (flags & 0x3f) return Err(Error::Unsupported);
    GainMapMetadata result;
    result.multichannel         = (flags & 0x80) != 0;
    result.use_base_color_space = (flags & 0x40) != 0;
    const auto size             = serialized_size(result);
    if (data.len() < size) return Err(Error::UnexpectedEof);
    if (data.len() != size) return Err(Error::InvalidData);
    usize offset(5);
    visit_fractions(result, [&]<typename N>(GainMapFraction<N>& value) {
        value.numerator   = read_u32(data, offset, ByteOrder::Big).as_cast<N>();
        value.denominator = read_u32(data, offset + 4_usize, ByteOrder::Big);
        offset += 8_usize;
    });
    if (! valid(result)) return Err(Error::InvalidData);
    return Ok(result);
}

auto GainMapMetadata::serialize(usize max_output_bytes, SharedAllocator allocator) const
    -> MetaResult<Bytes> {
    if (! valid(*this)) return Err(Error::InvalidData);
    const auto size = serialized_size(*this);
    if (size > max_output_bytes) return Err(Error::LimitExceeded);
    auto storage = Bytes::try_with_capacity_in(size, rstd::move(allocator));
    if (storage.is_err()) return Err(reserve_error(storage.unwrap_err()));
    auto result = storage.unwrap();
    result.extend_from_slice("\0\0\0\0"_bytes);
    result.push(u8((multichannel ? 0x80 : 0) | (use_base_color_space ? 0x40 : 0)));
    visit_fractions(*this, [&](const auto& value) {
        result.extend_from_slice(value.numerator.to_be_bytes().as_slice());
        result.extend_from_slice(value.denominator.to_be_bytes().as_slice());
    });
    return Ok(rstd::move(result));
}
} // namespace limediameta
