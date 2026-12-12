module;
#include <rstd/macro.hpp>
module limediameta;

import :types;
import :exif;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace limediameta
{
namespace
{
auto validate(FieldValue field, ByteOrder order) -> MetaResult<empty> {
    const auto width = type_width(field.type);
    if (width == usize() || field.type == Type::Ifd || directory_link(field.tag).is_some())
        return Err(Error::Unsupported);
    const auto value = field.value;
    if (value.is_empty() || value.len() % width != usize()) return Err(Error::InvalidData);
    if (field.type == Type::Ascii && value[value.len() - 1_usize] != u8())
        return Err(Error::InvalidData);
    if (field.tag == u16(static_cast<rstd::uint16_t>(Tag::Orientation))) {
        if (field.type != Type::Short || value.len() != 2_usize) return Err(Error::InvalidData);
        const auto v = read_u16(value, 0_usize, order);
        if (v < 1_u16 || v > 8_u16) return Err(Error::InvalidData);
    }
    return Ok(empty {});
}

struct Layout {
    usize size;
    usize limit;

    auto append(usize bytes) -> MetaResult<usize> {
        const auto padding = size % 2_usize;
        if (size > limit || padding > limit - size || bytes > limit - size - padding)
            return Err(Error::LimitExceeded);
        const auto start = size + padding;
        size             = start + bytes;
        return Ok(start);
    }

    auto allocate(SharedAllocator allocator) const -> MetaResult<Bytes> {
        if (size > limit) return Err(Error::LimitExceeded);
        auto storage = Bytes::try_with_capacity_in(size, rstd::move(allocator));
        if (storage.is_err()) return Err(reserve_error(storage.unwrap_err()));
        return Ok(storage.unwrap());
    }
};

struct Writer {
    Bytes     bytes;
    ByteOrder order;

    void store(usize offset, slice<u8> value) {
        rstd::slice_::copy_from_slice(bytes.deref_mut().subslice(offset, value.len()), value);
    }
    void store(usize offset, u16 value) {
        const auto v = order == ByteOrder::Little ? value.to_le_bytes() : value.to_be_bytes();
        store(offset, v.as_slice());
    }
    void store(usize offset, u32 value) {
        const auto v = order == ByteOrder::Little ? value.to_le_bytes() : value.to_be_bytes();
        store(offset, v.as_slice());
    }

    void entry(usize offset, FieldValue field) {
        store(offset, field.tag);
        store(offset + 2_usize, u16(static_cast<rstd::uint16_t>(field.type)));
        store(offset + 4_usize, (field.value.len() / type_width(field.type)).as_cast<u32>());
        if (field.value.len() <= 4_usize) {
            store(offset + 8_usize, field.value);
            return;
        }
        if (bytes.len() % 2_usize != usize()) bytes.push(u8());
        store(offset + 8_usize, bytes.len().as_cast<u32>());
        bytes.extend_from_slice(field.value);
    }
};
} // namespace

auto Exif::create(slice<FieldValue> fields,
                  ByteOrder         order,
                  usize             max_output_bytes,
                  SharedAllocator   allocator) -> MetaResult<Bytes> {
    if (fields.is_empty()) return Err(Error::InvalidData);
    if (fields.len() > 65535_usize) return Err(Error::LimitExceeded);
    const auto table_end = 14_usize + 12_usize * fields.len();
    Layout     layout { table_end, max_output_bytes.min(u32::MAX.as_cast<usize>()) };
    for (usize i {}; i < fields.len(); ++i) {
        const auto& field = fields[i];
        if (i != usize() && fields[i - 1_usize].tag >= field.tag) return Err(Error::InvalidData);
        rstd_try(validate(field, order));
        if (field.value.len() > 4_usize) rstd_try(layout.append(field.value.len()));
    }
    Writer writer { rstd_try(layout.allocate(rstd::move(allocator))), order };
    writer.bytes.resize_with(table_end, [] {
        return u8();
    });
    writer.store(0_usize, order == ByteOrder::Little ? "II"_bytes : "MM"_bytes);
    writer.store(2_usize, 42_u16);
    writer.store(4_usize, 8_u32);
    writer.store(8_usize, fields.len().as_cast<u16>());
    for (usize i {}; i < fields.len(); ++i) writer.entry(10_usize + 12_usize * i, fields[i]);
    return Ok(rstd::move(writer.bytes));
}

auto Exif::rewrite(usize              index,
                   u16                tag,
                   Option<FieldValue> value,
                   usize              max_output_bytes,
                   SharedAllocator    allocator) const -> MetaResult<Bytes> {
    if (index >= directories_.len()) return Err(Error::InvalidData);
    if (directory_link(tag).is_some()) return Err(Error::Unsupported);
    if (value.is_some()) rstd_try(validate(*value, order_));
    const auto&   dir     = directories_[index];
    const auto    entries = dir.fields();
    Option<usize> match;
    auto          insert = entries.len();
    for (usize i {}; i < entries.len(); ++i) {
        if (entries[i].tag() == tag) {
            if (match.is_some()) return Err(Error::InvalidData);
            match = Some(i);
        }
        if (entries[i].tag() > tag && insert == entries.len()) insert = i;
    }

    const bool replace   = value.is_some() && match.is_some();
    const bool relocate  = value.is_some() != match.is_some();
    const bool unchanged = replace && entries[*match].type() == value->type &&
                           *entries[*match].value() == value->value;
    Layout     layout { bytes_.len(), max_output_bytes.min(u32::MAX.as_cast<usize>()) };
    usize      table {}, table_end {}, count {};
    if (relocate) {
        // Preserve absolute offsets inside thumbnail data and vendor-specific entries.
        count = value.is_some() ? entries.len() + 1_usize : entries.len() - 1_usize;
        if (count == usize()) return Err(Error::InvalidData);
        if (count > 65535_usize) return Err(Error::LimitExceeded);
        table     = rstd_try(layout.append(6_usize + 12_usize * count));
        table_end = layout.size;
        for (const auto& other : directories_) {
            for (const auto& field : other.fields()) {
                if (directory_link(field.tag()).is_some()) continue;
                const auto data = field.value();
                if (data.is_some() && data->len() > 4_usize &&
                    dir.link_ + 4_usize > field.value_offset_ &&
                    dir.link_ < field.value_offset_ + data->len())
                    return Err(Error::Unsupported);
            }
        }
    }
    if (! unchanged && value.is_some() && value->value.len() > 4_usize)
        rstd_try(layout.append(value->value.len()));
    Writer writer { rstd_try(layout.allocate(rstd::move(allocator))), order_ };
    writer.bytes.extend_from_slice(bytes_);
    if (relocate) {
        writer.bytes.resize_with(table_end, [] {
            return u8();
        });
        writer.store(dir.link_, table.as_cast<u32>());
        writer.store(table, count.as_cast<u16>());
        writer.store(table_end - 4_usize, dir.next_offset());
        auto pos = table + 2_usize;
        for (usize i {}; i <= entries.len(); ++i) {
            if (value.is_some() && insert == i) {
                writer.entry(pos, *value);
                pos += 12_usize;
            }
            if (i == entries.len() || (match.is_some() && *match == i)) continue;
            writer.store(pos, entries[i].raw_entry());
            pos += 12_usize;
        }
    } else if (replace && ! unchanged) {
        writer.entry(entries[*match].offset(), *value);
    }
    return Ok(rstd::move(writer.bytes));
}

auto Exif::with_orientation(u16             orientation,
                            usize           max_output_bytes,
                            SharedAllocator allocator) const -> MetaResult<Bytes> {
    const auto value =
        order_ == ByteOrder::Little ? orientation.to_le_bytes() : orientation.to_be_bytes();
    return with_field(
        0_usize,
        { u16(static_cast<rstd::uint16_t>(Tag::Orientation)), Type::Short, value.as_slice() },
        max_output_bytes,
        rstd::move(allocator));
}

auto Exif::with_field(usize           directory,
                      FieldValue      field,
                      usize           max_output_bytes,
                      SharedAllocator allocator) const -> MetaResult<Bytes> {
    return rewrite(directory, field.tag, Some(field), max_output_bytes, rstd::move(allocator));
}

auto Exif::without_field(usize           directory,
                         u16             tag,
                         usize           max_output_bytes,
                         SharedAllocator allocator) const -> MetaResult<Bytes> {
    return rewrite(directory, tag, {}, max_output_bytes, rstd::move(allocator));
}
} // namespace limediameta
