export module limediameta:exif;
import :types;

using namespace rstd::prelude;

export namespace limediameta
{
enum class Type : rstd::uint16_t
{
    Byte = 1,
    Ascii,
    Short,
    Long,
    Rational,
    SByte,
    Undefined,
    SShort,
    SLong,
    SRational,
    Float,
    Double,
    Ifd
};

enum class Tag : rstd::uint16_t
{
    ImageWidth          = 0x0100,
    ImageLength         = 0x0101,
    ImageDescription    = 0x010e,
    Make                = 0x010f,
    Model               = 0x0110,
    Orientation         = 0x0112,
    XResolution         = 0x011a,
    YResolution         = 0x011b,
    Software            = 0x0131,
    DateTime            = 0x0132,
    Artist              = 0x013b,
    SubIfds             = 0x014a,
    Copyright           = 0x8298,
    ExposureTime        = 0x829a,
    ExifIfd             = 0x8769,
    GpsIfd              = 0x8825,
    DateTimeOriginal    = 0x9003,
    MakerNote           = 0x927c,
    UserComment         = 0x9286,
    PixelXDimension     = 0xa002,
    PixelYDimension     = 0xa003,
    InteroperabilityIfd = 0xa005
};

enum class DirectoryKind
{
    Main,
    Thumbnail,
    Page,
    Exif,
    Gps,
    Interoperability,
    SubIfd
};

struct Limits {
    usize max_input_bytes { 16 * 1024 * 1024 };
    usize max_directories { 128 };
    usize max_entries { 65536 };
};

class Exif;

// Field views borrow the TIFF data and must not outlive its owner.
class Field {
    friend class Exif;
    slice<u8> source_;
    usize     offset_, value_offset_;
    u32       count_;
    u16       tag_;
    Type      type_;
    ByteOrder order_;
    Field(slice<u8> source, usize offset, ByteOrder order);

public:
    auto tag() const noexcept -> u16 { return tag_; }
    auto type() const noexcept -> Type { return type_; }
    auto count() const noexcept -> u32 { return count_; }
    auto offset() const noexcept -> usize { return offset_; }
    auto raw_entry() const noexcept -> slice<u8> { return source_.subslice(offset_, usize(12)); }
    // An unknown type has no inferred width. Its directory entry remains available.
    auto value() const noexcept -> Option<slice<u8>>;
    auto unsigned_value(usize index = {}) const noexcept -> Option<u32>;
    auto signed_value(usize index = {}) const noexcept -> Option<i32>;
    auto number(usize index = {}) const noexcept -> Option<f64>;
    auto ascii() const noexcept -> Option<slice<u8>>;
};

class Directory {
    friend class Exif;
    ::alloc::vec::Vec<Field, SharedAllocator> fields_;
    DirectoryKind                             kind_;
    usize                                     offset_, link_;
    Option<usize>                             parent_;
    u32                                       next_;

    Directory(SharedAllocator allocator,
              DirectoryKind   kind,
              usize           offset,
              usize           link,
              Option<usize>   parent,
              u32             next)
        : fields_(rstd::move(allocator)),
          kind_(kind),
          offset_(offset),
          link_(link),
          parent_(parent),
          next_(next) {}

public:
    auto kind() const noexcept -> DirectoryKind { return kind_; }
    auto offset() const noexcept -> usize { return offset_; }
    auto next_offset() const noexcept -> u32 { return next_; }
    auto parent() const noexcept -> Option<usize> { return parent_; }
    auto fields() const& noexcept [[clang::lifetimebound]] -> slice<Field> {
        return fields_.as_slice();
    }
    auto fields() const&& -> slice<Field> = delete;
    auto field(u16 tag) const noexcept [[clang::lifetimebound]] -> Option<Field>;
    auto field(Tag tag) const noexcept [[clang::lifetimebound]] -> Option<Field> {
        return field(u16(static_cast<rstd::uint16_t>(tag)));
    }
};

// Values are encoded in the TIFF byte order, including the NUL of an ASCII field.
struct FieldValue {
    u16       tag;
    Type      type;
    slice<u8> value;
};

class Exif {
    Bytes                                         storage_;
    slice<u8>                                     bytes_;
    ByteOrder                                     order_ {};
    ::alloc::vec::Vec<Directory, SharedAllocator> directories_;

    explicit Exif(SharedAllocator allocator)
        : storage_(allocator.clone()), directories_(rstd::move(allocator)) {}
    auto read_index(Limits limits) -> MetaResult<empty>;
    auto rewrite(usize              directory,
                 u16                tag,
                 Option<FieldValue> value,
                 usize              max_output_bytes,
                 SharedAllocator    allocator) const -> MetaResult<Bytes>;

public:
    // Borrowed TIFF bytes begin at II or MM and must stay alive and unchanged.
    static auto parse(slice<u8>       tiff [[clang::lifetimebound]],
                      Limits          limits    = {},
                      SharedAllocator allocator = {}) -> MetaResult<Exif>;
    static auto from_bytes(Bytes tiff, Limits limits = {}) -> MetaResult<Exif>;

    auto bytes() const& noexcept [[clang::lifetimebound]] -> slice<u8> {
        return directories_.is_empty() ? slice<u8>() : bytes_;
    }
    auto bytes() const&& -> slice<u8> = delete;
    auto byte_order() const noexcept -> ByteOrder { return order_; }
    auto directories() const& noexcept [[clang::lifetimebound]] -> slice<Directory> {
        return directories_.as_slice();
    }
    auto directories() const&& -> slice<Directory> = delete;
    auto directory_index(DirectoryKind kind, usize occurrence = {}) const noexcept -> Option<usize>;
    auto orientation() const noexcept -> Option<u16>;

    // Create a single metadata directory from fields sorted by ascending tag.
    static auto create(slice<FieldValue> fields,
                       ByteOrder         order            = ByteOrder::Little,
                       usize             max_output_bytes = usize::MAX,
                       SharedAllocator   allocator        = {}) -> MetaResult<Bytes>;
    auto        with_orientation(u16             orientation,
                                 usize           max_output_bytes = usize::MAX,
                                 SharedAllocator allocator        = {}) const -> MetaResult<Bytes>;
    // Replacing an external value appends its data and retains the original storage.
    auto with_field(usize           directory,
                    FieldValue      field,
                    usize           max_output_bytes = usize::MAX,
                    SharedAllocator allocator        = {}) const -> MetaResult<Bytes>;
    // Removing a field unlinks its entry. Unreferenced bytes are not erased.
    auto without_field(usize           directory,
                       u16             tag,
                       usize           max_output_bytes = usize::MAX,
                       SharedAllocator allocator        = {}) const -> MetaResult<Bytes>;
};
} // namespace limediameta

namespace limediameta
{
auto type_width(Type type) noexcept -> usize;
auto directory_link(u16 tag) noexcept -> Option<DirectoryKind>;
} // namespace limediameta
