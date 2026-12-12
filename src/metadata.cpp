module;
#include <rstd/macro.hpp>
module limediameta;

using namespace rstd::prelude;

namespace limediameta
{
namespace
{
auto index(PacketKind kind) noexcept -> usize {
    return usize(static_cast<unsigned>(kind));
}
} // namespace

auto Metadata::collect(usize limit, SharedAllocator allocator) -> MetaResult<Metadata> {
    auto control = allocator.clone();
    auto state   = Storage::try_make_in(rstd::move(control), limit, rstd::move(allocator));
    if (state.is_err()) return Err(Error::Allocation);
    return Ok(Metadata(state.unwrap()));
}

auto Metadata::max_packet_bytes() const noexcept -> usize {
    return state_.is_some() ? (*state_)->limit : usize();
}

auto Metadata::wants(PacketKind kind) const noexcept -> bool {
    return state_.is_some() && index(kind) < (*state_)->packets.len() &&
           (*state_)->packets[index(kind)].get().is_none();
}

auto Metadata::reserve(usize size) const -> MetaResult<Bytes> {
    if (state_.is_none() || size > max_packet_bytes()) return Err(Error::LimitExceeded);
    Bytes data((*state_)->allocator.clone());
    auto  reserved = data.try_reserve_exact(size);
    if (reserved.is_err()) return Err(reserve_error(reserved.unwrap_err()));
    return Ok(rstd::move(data));
}

auto Metadata::allocate(usize size) const -> MetaResult<Bytes> {
    auto data = rstd_try(reserve(size));
    data.resize(size, u8());
    return Ok(rstd::move(data));
}

auto Metadata::store(PacketKind kind, Bytes data) const -> MetaResult<empty> {
    if (! wants(kind)) return Ok(empty {});
    if (data.len() > max_packet_bytes()) return Err(Error::LimitExceeded);
    (void)(*state_)->packets[index(kind)].set(rstd::move(data));
    return Ok(empty {});
}

auto Metadata::store(PacketKind kind, slice<u8> data) const -> MetaResult<empty> {
    if (! wants(kind)) return Ok(empty {});
    auto output = rstd_try(reserve(data.len()));
    output.extend_from_slice(data);
    return store(kind, rstd::move(output));
}

auto Metadata::bytes(PacketKind kind) const& noexcept -> Option<slice<u8>> {
    if (state_.is_none() || index(kind) >= (*state_)->packets.len()) return {};
    auto found = (*state_)->packets[index(kind)].get();
    if (found.is_none()) return {};
    return Some(found.unwrap()->as_slice());
}

auto Metadata::exif(Limits limits) const& -> MetaResult<Option<Exif>> {
    auto data = bytes(PacketKind::Exif);
    if (data.is_none()) return Ok(Option<Exif> {});
    return Ok(Some(rstd_try(Exif::parse(*data, limits, (*state_)->allocator.clone()))));
}

auto Metadata::gain_map() const -> MetaResult<Option<GainMapMetadata>> {
    auto data = bytes(PacketKind::GainMap);
    if (data.is_none()) return Ok(Option<GainMapMetadata> {});
    return Ok(Some(rstd_try(GainMapMetadata::parse(*data))));
}
} // namespace limediameta
