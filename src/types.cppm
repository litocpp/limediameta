export module limediameta:types;
export import rstd;

using namespace rstd::prelude;

export namespace limediameta
{
using rstd::alloc::SharedAllocator;
using Bytes = ::alloc::vec::Vec<u8, SharedAllocator>;

enum class ByteOrder
{
    Little,
    Big
};

enum class Error
{
    InvalidData,
    UnexpectedEof,
    Unsupported,
    LimitExceeded,
    Allocation
};

template<typename T>
using MetaResult = Result<T, Error>;
} // namespace limediameta

namespace limediameta
{
using namespace rstd::literals;
auto reserve_error(::alloc::collections::TryReserveError cause) noexcept -> Error {
    return cause == ::alloc::collections::TryReserveError::CapacityOverflow ? Error::LimitExceeded
                                                                            : Error::Allocation;
}

auto read_u16(slice<u8> bytes, usize offset, ByteOrder order) noexcept -> u16 {
    const array<u8, 2> value { bytes[offset], bytes[offset + 1_usize] };
    return order == ByteOrder::Little ? u16::from_le_bytes(value) : u16::from_be_bytes(value);
}

auto read_u32(slice<u8> bytes, usize offset, ByteOrder order) noexcept -> u32 {
    const array<u8, 4> value {
        bytes[offset], bytes[offset + 1_usize], bytes[offset + 2_usize], bytes[offset + 3_usize]
    };
    return order == ByteOrder::Little ? u32::from_le_bytes(value) : u32::from_be_bytes(value);
}

} // namespace limediameta
