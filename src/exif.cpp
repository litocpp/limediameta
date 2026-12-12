module;
#include <rstd/macro.hpp>
module limediameta;

import :types;
import :exif;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace limediameta
{
auto type_width(Type type) noexcept -> usize {
    switch (type) {
    case Type::Byte:
    case Type::SByte:
    case Type::Ascii:
    case Type::Undefined: return 1_usize;
    case Type::Short:
    case Type::SShort: return 2_usize;
    case Type::Long:
    case Type::SLong:
    case Type::Float:
    case Type::Ifd: return 4_usize;
    case Type::Rational:
    case Type::SRational:
    case Type::Double: return 8_usize;
    }
    return {};
}

auto directory_link(u16 tag) noexcept -> Option<DirectoryKind> {
    switch (static_cast<Tag>(tag.to_primitive())) {
    case Tag::ExifIfd: return Some(DirectoryKind::Exif);
    case Tag::GpsIfd: return Some(DirectoryKind::Gps);
    case Tag::InteroperabilityIfd: return Some(DirectoryKind::Interoperability);
    case Tag::SubIfds: return Some(DirectoryKind::SubIfd);
    default: return {};
    }
}

Field::Field(slice<u8> source, usize offset, ByteOrder order)
    : source_(source),
      offset_(offset),
      value_offset_(offset + 8_usize),
      count_(read_u32(source, offset + 4_usize, order)),
      tag_(read_u16(source, offset, order)),
      type_(static_cast<Type>(read_u16(source, offset + 2_usize, order).to_primitive())),
      order_(order) {
}

auto Field::value() const noexcept -> Option<slice<u8>> {
    const auto width = type_width(type_);
    if (width == usize()) return {};
    return Some(source_.subslice(value_offset_, width * count_.as_cast<usize>()));
}

auto Field::unsigned_value(usize index) const noexcept -> Option<u32> {
    if (index >= count_.as_cast<usize>()) return {};
    switch (type_) {
    case Type::Byte: return Some(source_[value_offset_ + index].as_cast<u32>());
    case Type::Short:
        return Some(read_u16(source_, value_offset_ + 2_usize * index, order_).as_cast<u32>());
    case Type::Ifd:
    case Type::Long: return Some(read_u32(source_, value_offset_ + 4_usize * index, order_));
    default: return {};
    }
}

auto Field::signed_value(usize index) const noexcept -> Option<i32> {
    if (index >= count_.as_cast<usize>()) return {};
    switch (type_) {
    case Type::SByte: return Some(source_[value_offset_ + index].as_cast<i8>().as_cast<i32>());
    case Type::SShort:
        return Some(read_u16(source_, value_offset_ + 2_usize * index, order_)
                        .as_cast<i16>()
                        .as_cast<i32>());
    case Type::SLong:
        return Some(read_u32(source_, value_offset_ + 4_usize * index, order_).as_cast<i32>());
    default: return {};
    }
}

auto Field::number(usize index) const noexcept -> Option<f64> {
    if (index >= count_.as_cast<usize>()) return {};
    if (const auto v = unsigned_value(index); v.is_some()) return Some(v->as_cast<f64>());
    if (const auto v = signed_value(index); v.is_some()) return Some(v->as_cast<f64>());
    const auto pos = value_offset_ + type_width(type_) * index;
    if (type_ == Type::Float)
        return Some(f32::from_bits(read_u32(source_, pos, order_)).as_cast<f64>());
    if (type_ != Type::Rational && type_ != Type::SRational && type_ != Type::Double) return {};
    const auto a = read_u32(source_, pos, order_);
    const auto b = read_u32(source_, pos + 4_usize, order_);
    if (type_ == Type::Double) {
        const auto high = order_ == ByteOrder::Little ? b : a;
        const auto low  = order_ == ByteOrder::Little ? a : b;
        return Some(f64::from_bits((high.as_cast<u64>() << 32_u64) | low.as_cast<u64>()));
    }
    if (b == 0_u32) return {};
    if (type_ == Type::SRational)
        return Some(a.as_cast<i32>().as_cast<f64>() / b.as_cast<i32>().as_cast<f64>());
    return Some(a.as_cast<f64>() / b.as_cast<f64>());
}

auto Field::ascii() const noexcept -> Option<slice<u8>> {
    if (type_ != Type::Ascii || count_ == u32()) return {};
    auto bytes = *value();
    if (bytes[bytes.len() - 1_usize] != u8()) return {};
    return Some(bytes.subslice(0_usize, bytes.len() - 1_usize));
}

auto Directory::field(u16 tag) const noexcept -> Option<Field> {
    for (const auto& field : fields_)
        if (tag == field.tag()) return Some(Field(field));
    return {};
}

auto Exif::orientation() const noexcept -> Option<u16> {
    if (directories_.is_empty()) return {};
    const auto field = directories_[0_usize].field(Tag::Orientation);
    if (field.is_none() || field->type() != Type::Short || field->count() != 1_u32) return {};
    const auto v = field->unsigned_value().unwrap();
    if (v < 1_u32 || v > 8_u32) return {};
    return Some(v.as_cast<u16>());
}

auto Exif::directory_index(DirectoryKind kind, usize occurrence) const noexcept -> Option<usize> {
    for (usize i {}; i < directories_.len(); ++i) {
        if (directories_[i].kind() != kind) continue;
        if (occurrence == usize()) return Some(i);
        --occurrence;
    }
    return {};
}

auto Exif::read_index(Limits limits) -> MetaResult<empty> {
    if (bytes_.len() > limits.max_input_bytes || bytes_.len() > u32::MAX.as_cast<usize>())
        return Err(Error::LimitExceeded);
    if (bytes_.len() < 8_usize) return Err(Error::UnexpectedEof);
    const auto signature = bytes_.subslice(0_usize, 2_usize);
    if (signature == "II"_bytes)
        order_ = ByteOrder::Little;
    else if (signature == "MM"_bytes)
        order_ = ByteOrder::Big;
    else
        return Err(Error::InvalidData);
    const auto magic = read_u16(bytes_, 2_usize, order_);
    if (magic != 42_u16) return Err(magic == 43_u16 ? Error::Unsupported : Error::InvalidData);

    auto enqueue = [&](DirectoryKind kind,
                       Option<usize> parent,
                       usize         link,
                       u32           pointer) -> MetaResult<empty> {
        const auto start = pointer.as_cast<usize>();
        if (start < 8_usize) return Err(Error::InvalidData);
        if (start > bytes_.len() - 6_usize) return Err(Error::UnexpectedEof);
        const auto count = read_u16(bytes_, start, order_).as_cast<usize>();
        if (count > (bytes_.len() - start - 6_usize) / 12_usize) return Err(Error::UnexpectedEof);
        const auto end = start + 6_usize + count * 12_usize;
        for (const auto& other : directories_) {
            const auto other_end = other.offset_ + 6_usize + other.fields_.len() * 12_usize;
            if (start < other_end && other.offset_ < end) return Err(Error::InvalidData);
        }
        if (directories_.len() >= limits.max_directories || count > limits.max_entries)
            return Err(Error::LimitExceeded);
        limits.max_entries -= count;
        auto reserved = directories_.try_reserve(1_usize);
        if (reserved.is_err()) return Err(reserve_error(reserved.unwrap_err()));
        Directory dir(directories_.allocator().clone(),
                      kind,
                      start,
                      link,
                      parent,
                      read_u32(bytes_, end - 4_usize, order_));
        auto      fields = dir.fields_.try_reserve_exact(count);
        if (fields.is_err()) return Err(reserve_error(fields.unwrap_err()));
        for (auto pos = start + 2_usize; pos < end - 4_usize; pos += 12_usize) {
            Field      field(bytes_, pos, order_);
            const auto width = type_width(field.type_);
            const auto n     = field.count_.as_cast<usize>();
            if (width != usize() && n > 4_usize / width) {
                const auto address = read_u32(bytes_, field.value_offset_, order_).as_cast<usize>();
                if (address < 8_usize) return Err(Error::InvalidData);
                if (address > bytes_.len() || n > (bytes_.len() - address) / width)
                    return Err(Error::UnexpectedEof);
                field.value_offset_ = address;
            }
            dir.fields_.push(rstd::move(field));
        }
        directories_.push(rstd::move(dir));
        return Ok(empty {});
    };
    rstd_try(enqueue(DirectoryKind::Main, {}, 4_usize, read_u32(bytes_, 4_usize, order_)));
    for (usize i {}; i < directories_.len(); ++i) {
        // The directory vector can grow while the individual field buffers stay in place.
        const auto entries = directories_[i].fields_.as_slice();
        for (const auto& field : entries) {
            const auto kind = directory_link(field.tag_);
            if (kind.is_none()) continue;
            if ((field.type_ != Type::Long && field.type_ != Type::Ifd) ||
                (field.count_ != 1_u32 && *kind != DirectoryKind::SubIfd) || field.count_ == u32())
                return Err(Error::InvalidData);
            for (usize n {}; n < field.count_.as_cast<usize>(); ++n) {
                rstd_try(enqueue(*kind,
                                 Some(i),
                                 field.value_offset_ + 4_usize * n,
                                 field.unsigned_value(n).unwrap()));
            }
        }
        const auto next = directories_[i].next_;
        if (next != u32()) {
            const auto link = directories_[i].offset_ + 2_usize + entries.len() * 12_usize;
            rstd_try(enqueue(i == usize() ? DirectoryKind::Thumbnail : DirectoryKind::Page,
                             Some(i),
                             link,
                             next));
        }
    }
    for (const auto& dir : directories_) {
        for (const auto& field : dir.fields_) {
            if (type_width(field.type_) * field.count_.as_cast<usize>() <= 4_usize) continue;
            const auto end =
                field.value_offset_ + type_width(field.type_) * field.count_.as_cast<usize>();
            for (const auto& table : directories_) {
                if (field.value_offset_ <
                        table.offset_ + 6_usize + table.fields_.len() * 12_usize &&
                    table.offset_ < end)
                    return Err(Error::InvalidData);
            }
        }
    }
    return Ok(empty {});
}

auto Exif::parse(slice<u8> tiff, Limits limits, SharedAllocator allocator) -> MetaResult<Exif> {
    Exif result(rstd::move(allocator));
    result.bytes_ = tiff;
    rstd_try(result.read_index(limits));
    return Ok(rstd::move(result));
}

auto Exif::from_bytes(Bytes tiff, Limits limits) -> MetaResult<Exif> {
    Exif result(tiff.allocator().clone());
    result.storage_ = rstd::move(tiff);
    result.bytes_   = result.storage_.as_slice();
    rstd_try(result.read_index(limits));
    return Ok(rstd::move(result));
}
} // namespace limediameta
