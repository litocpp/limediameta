export module limediameta:gain_map;

import :types;

using namespace rstd::prelude;

export namespace limediameta
{
template<typename N>
    requires(rstd::mtp::same_as<N, u32> || rstd::mtp::same_as<N, i32>)
struct GainMapFraction {
    N   numerator {};
    u32 denominator { 1 };
};

struct GainMapChannel {
    GainMapFraction<i32> minimum {}, maximum {};
    GainMapFraction<u32> gamma { u32(1), u32(1) };
    GainMapFraction<i32> base_offset {}, alternate_offset {};
};

// ISO 21496-1 version 0. Headroom and gain bounds use log2 units.
// With a single channel, channels[0] applies to all three components.
struct GainMapMetadata {
    bool                     multichannel {};
    bool                     use_base_color_space { true };
    GainMapFraction<u32>     base_hdr_headroom {}, alternate_hdr_headroom {};
    array<GainMapChannel, 3> channels {};

    auto channel_count() const noexcept -> usize { return multichannel ? usize(3) : usize(1); }
    static auto parse(slice<u8> data) -> MetaResult<GainMapMetadata>;
    auto        serialize(usize max_output_bytes = usize::MAX, SharedAllocator allocator = {}) const
        -> MetaResult<Bytes>;
};
} // namespace limediameta
