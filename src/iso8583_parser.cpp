#include "iso8583_parser.hpp"

#include <utility>
#include <algorithm>

namespace payment_gateway {

Iso8583Parser::Iso8583Parser(FieldTable fields)
    : fields_(std::move(fields)) {}

Iso8583Parser::FieldTable Iso8583Parser::nibss_fields() {
    FieldTable table{};

    // TODO 4: Describe the supported NIBSS Data Elements.
    // Example syntax (check the specification before entering a DE):
    // table[3] = {FieldFormat::fixed, 6};
    // For FIXED, 'maximum' is the exact field width.
    // For LLVAR/LLLVAR, 'maximum' is the largest allowed data length.

    table[2]   = {FieldFormat::llvar, 19};
    table[3]   = {FieldFormat::fixed, 6};
    table[4]   = {FieldFormat::fixed, 12};
    table[7]   = {FieldFormat::fixed, 10};
    table[11]  = {FieldFormat::fixed, 6};
    table[12]  = {FieldFormat::fixed, 6};
    table[13]  = {FieldFormat::fixed, 4};
    table[14]  = {FieldFormat::fixed, 4};
    table[18]  = {FieldFormat::fixed, 4};
    table[22]  = {FieldFormat::fixed, 3};
    table[25]  = {FieldFormat::fixed, 2};
    table[32]  = {FieldFormat::llvar, 11};
    table[35]  = {FieldFormat::llvar, 37};
    table[37]  = {FieldFormat::fixed, 12};
    table[39]  = {FieldFormat::fixed, 2};
    table[41]  = {FieldFormat::fixed, 8};
    table[42]  = {FieldFormat::fixed, 15};
    table[49]  = {FieldFormat::fixed, 3};
    table[55]  = {FieldFormat::lllvar, 510};
    table[123] = {FieldFormat::lllvar, 15};

    return table;
}

std::string Iso8583Parser::parse_fixed(const std::string& wire,
                                       std::size_t& offset,
                                       std::size_t length) {
    // TODO 1: Check the remaining bytes, extract and advance the offset.
    // Secure coding hint: check 'offset > wire.size()' FIRST. Then compare
    // 'length > wire.size() - offset' to avoid addition overflow.
    if (offset > wire.size() || length > wire.size() - offset) {
        throw ParseError("Truncated fixed field");
    }

    auto value = wire.substr(offset, length);
    offset += length;

    return value;
}

std::string Iso8583Parser::parse_llvar(const std::string& wire,
                                       std::size_t& offset,
                                       std::size_t maximum) {
    // TODO 2: Read and validate a TWO-digit decimal length prefix.
    // Reject non-digits, oversized lengths and truncated values.

    auto prefix = parse_fixed(wire, offset, 2);

    if (!std::all_of(prefix.begin(), prefix.end(),
                 [](char c) { return c >= '0' && c <= '9'; })) {
        throw ParseError("Invalid LLVAR prefix");
    }
    std::size_t length = std::stoul(prefix);
    if (length > maximum) {
        throw ParseError("LLVAR length exceeds maximum");
    }

    return parse_fixed(wire, offset, length);
   

}

std::string Iso8583Parser::parse_lllvar(const std::string& wire,
                                        std::size_t& offset,
                                        std::size_t maximum) {
    // TODO 2: Same operation, with a THREE-digit decimal length prefix.
    // Consider sharing a private helper with parse_llvar.
    auto prefix = parse_fixed(wire, offset, 3);

    if (!std::all_of(prefix.begin(), prefix.end(),
                 [](char c) { return c >= '0' && c <= '9'; })) {
        throw ParseError("Invalid LLLVAR prefix");
    }
    std::size_t length = std::stoul(prefix);
    if (length > maximum) {
        throw ParseError("LLLVAR length exceeds maximum");
    }

    return parse_fixed(wire, offset, length);
}

Iso8583Parser::PresenceMap Iso8583Parser::parse_bitmaps(
    const std::string& wire, std::size_t& offset) {
    // TODO 3: Decode primary and optional secondary ASCII-hex bitmaps.
    // Validate hex characters and guard every read against truncation.
   PresenceMap presence{};

    auto decode_bitmap = [&](const std::string& bitmap,
                             std::size_t first_de) {

        for (std::size_t i = 0; i < bitmap.size(); ++i) {

            char c = bitmap[i];
            int value = 0;

            // Convert ASCII hex to numeric value.
            if (c >= '0' && c <= '9') {
                value = c - '0';
            } else if (c >= 'A' && c <= 'F') {
                value = c - 'A' + 10;
            } else if (c >= 'a' && c <= 'f') {
                value = c - 'a' + 10;
            } else {
                throw ParseError("Invalid bitmap character");
            }

            // Decode four bits, most significant bit first.
            for (std::size_t j = 0; j < 4; ++j) {

                std::size_t de = first_de + i * 4 + j;

                presence[de] = (value & (0x08 >> j)) != 0;
            }
        }
    };

    // Primary bitmap: DE1 to DE64.
    auto primary = parse_fixed(wire, offset, 16);
    decode_bitmap(primary, 1);

    // Bit 1 indicates a secondary bitmap.
    if (presence[1]) {
        auto secondary = parse_fixed(wire, offset, 16);
        decode_bitmap(secondary, 65);
    }

    // Bit 1 is an indicator, not a data element.
    presence[1] = false;

    return presence;
}

ParsedMessage Iso8583Parser::parse(const std::string& payload) const {
    // TODO 5:
    // 1. Extract exactly four bytes of MTI.
    // 2. Decode bitmap(s).
    // 3. For each present DE, look up fields_[de].
    // 4. Dispatch to FIXED, LLVAR or LLLVAR.
    // 5. Reject unsupported DEs and extra bytes after the last field.
    // 6. Return only a complete ParsedMessage.
    ParsedMessage message{};
    std::size_t offset = 0;

    // 1. Extract MTI.
    message.mti = parse_fixed(payload, offset, 4);

    // 2. Decode bitmaps.
    auto presence = parse_bitmaps(payload, offset);

    // 3. Iterate over present data elements.
    for (std::size_t de = 2; de < fields_.size(); ++de) {

        if (!presence[de]) {
            continue;
        }

        const auto& spec = fields_[de];

        // 4. Extract the field according to its specification.
        switch (spec.format) {

            case FieldFormat::fixed:
                message.fields[de] =
                    parse_fixed(payload, offset, spec.maximum);
                break;

            case FieldFormat::llvar:
                message.fields[de] =
                    parse_llvar(payload, offset, spec.maximum);
                break;

            case FieldFormat::lllvar:
                message.fields[de] =
                    parse_lllvar(payload, offset, spec.maximum);
                break;

            case FieldFormat::unused:
            default:
                throw ParseError("Unsupported DE: " +
                                 std::to_string(de));
        }
    }

    // 5. Reject trailing bytes.
    if (offset != payload.size()) {
        throw ParseError("Unexpected trailing bytes");
    }
    message.present=presence;
    // 6. Return the complete message.
    return message;
}

} // namespace payment_gateway
