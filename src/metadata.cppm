export module limediameta:metadata;
import :types;
import :exif;
import :gain_map;

using namespace rstd::prelude;

export namespace limediameta
{
enum class PacketKind
{
    Exif,
    Xmp,
    Iptc,
    GainMap
};

// One collection per input. Copies share the first complete packet of each kind.
// A default handle disables collection. The packet allocator is separate from decoder scratch.
class Metadata {
    struct State {
        usize                                 limit;
        SharedAllocator                       allocator;
        array<rstd::sync::OnceLock<Bytes>, 4> packets {};

        State(usize limit, SharedAllocator allocator)
            : limit(limit), allocator(rstd::move(allocator)) {}
    };
    using Storage = rstd::sync::Arc<State>;
    Option<Storage> state_;
    auto            reserve(usize size) const -> MetaResult<Bytes>;
    explicit Metadata(Storage state): state_(Some(rstd::move(state))) {}

public:
    Metadata() = default;
    Metadata(const Metadata& other) {
        if (other.state_.is_some()) state_ = Some(other.state_->clone());
    }
    auto operator=(const Metadata& other) -> Metadata& {
        if (this != &other) *this = Metadata(other);
        return *this;
    }
    Metadata(Metadata&& other) noexcept: state_(other.state_.take()) {}
    auto operator=(Metadata&& other) noexcept -> Metadata& {
        if (this != &other) state_ = other.state_.take();
        return *this;
    }

    static auto collect(usize           max_packet_bytes = usize(16 * 1024 * 1024),
                        SharedAllocator allocator        = {}) -> MetaResult<Metadata>;
    auto        max_packet_bytes() const noexcept -> usize;
    auto        wants(PacketKind kind) const noexcept -> bool;

    // Container readers publish normalized packets only after checking their envelope.
    auto allocate(usize size) const -> MetaResult<Bytes>;
    auto store(PacketKind kind, Bytes data) const -> MetaResult<empty>;
    auto store(PacketKind kind, slice<u8> data) const -> MetaResult<empty>;

    auto bytes(PacketKind kind) const& noexcept [[clang::lifetimebound]] -> Option<slice<u8>>;
    auto bytes(PacketKind) const&& -> Option<slice<u8>> = delete;
    // The TIFF index borrows the collected data. Missing packets return None.
    auto exif(Limits limits = {}) const& [[clang::lifetimebound]] -> MetaResult<Option<Exif>>;
    auto exif(Limits = {}) const&& -> MetaResult<Option<Exif>> = delete;
    auto gain_map() const -> MetaResult<Option<GainMapMetadata>>;
};
} // namespace limediameta
