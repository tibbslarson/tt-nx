#pragma once

// tt-nx (step 7b): Table Tennis's shader containers, as its Direct3D (XDK 2.0.2417) makes them, rewritten into the
// layout this translator reads (flags 0x102A11xx, shader.h).
//
// Table Tennis builds its shaders with the 2.0.2417 shader compiler, whose containers are an older version of the
// same format (flags 0x102A0E00 pixel, 0x102A0E01 vertex), worked out from the game's own 285 shaders (tt-nx
// docs/tt-renut.md):
//
//   header      +0 flags, +4 virtualSize, +8 physicalSize, +0xC definition table (0: none), +0x10 constant table
//               ({size, D3DXSHADER_CONSTANTTABLE}, as now), +0x14 shader block
//   definitions {1, 0, 0, size} then lists ended by 0, as now; the second holds the literal float registers, each
//               {u16 register (0x300 + 16 * register, pixel shaders' registers from 256), u16 floats, the floats
//               inline}; the first list was empty in every one of the game's shaders
//   pixel block w0, w1 = today's fieldC (the pixel position register and flags), w2, w3, w4 = interpolatorInfo,
//               w5, w6 = today's field18, w7 = outputs, then the interpolators
//   vertex      w0..w3, w4 = interpolatorInfo, w5, w6, w7 = vertex element count, w8 = trailing words, w9, w10, then
//   block       the vertex elements, the interpolators and the trailing words (not needed here)
//   microcode   the whole physical part
//
// The rewritten container keeps the original's hash as the key: the renderer hashes the container the game hands
// CreateVertexShader/CreatePixelShader, which is the original (render/shader_library.cpp, HashShaderContainer).

#include <cstdint>
#include <cstring>
#include <vector>

namespace tt_v14 {

inline uint32_t ReadBe(const uint8_t *p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

inline void WriteBe(std::vector<uint8_t> &out, uint32_t v) {
    out.push_back(uint8_t(v >> 24));
    out.push_back(uint8_t(v >> 16));
    out.push_back(uint8_t(v >> 8));
    out.push_back(uint8_t(v));
}

inline void PatchBe(std::vector<uint8_t> &out, size_t at, uint32_t v) {
    out[at] = uint8_t(v >> 24);
    out[at + 1] = uint8_t(v >> 16);
    out[at + 2] = uint8_t(v >> 8);
    out[at + 3] = uint8_t(v);
}

inline bool IsContainerFlags(uint32_t flags) { return (flags & 0xFFFFFFFEu) == 0x102A0E00u; }

// The size of the v14 container at data (virtual + physical part), or 0 when it is not one. Strict: the translator
// scans every word of its input files for containers.
inline size_t ContainerSize(const uint8_t *data, size_t available) {
    if (available < 0x40)
        return 0;
    const uint32_t flags = ReadBe(data);
    const uint32_t virtualSize = ReadBe(data + 4), physicalSize = ReadBe(data + 8);
    const uint32_t definitionTable = ReadBe(data + 0xC), constantTable = ReadBe(data + 0x10),
                   shaderBlock = ReadBe(data + 0x14);
    if (!IsContainerFlags(flags) || virtualSize < 0x40 || virtualSize > 0x10000 || physicalSize == 0 ||
        physicalSize > 0x100000 || size_t(virtualSize) + physicalSize > available)
        return 0;
    if ((definitionTable & 3) || (constantTable & 3) || (shaderBlock & 3) || constantTable < 0x18 ||
        constantTable + 8 > virtualSize || shaderBlock < 0x18 || shaderBlock + 0x20 > virtualSize ||
        (definitionTable && (definitionTable < 0x18 || definitionTable + 0x14 > virtualSize)))
        return 0;
    // The constant table: {size, D3DXSHADER_CONSTANTTABLE whose own size field is 0x1C}.
    const uint32_t tableSize = ReadBe(data + constantTable);
    if (constantTable + 4 + size_t(tableSize) > virtualSize || ReadBe(data + constantTable + 4) != 0x1C)
        return 0;
    return size_t(virtualSize) + physicalSize;
}

// Rewrites the v14 container at data (ContainerSize checked) into out. False when a part is not as above.
inline bool Convert(const uint8_t *data, std::vector<uint8_t> &out) {
    const uint32_t flags = ReadBe(data);
    const bool vertex = (flags & 1) != 0;
    const uint32_t virtualSize = ReadBe(data + 4), physicalSize = ReadBe(data + 8);
    const uint32_t definitionTable = ReadBe(data + 0xC), constantTable = ReadBe(data + 0x10),
                   shaderBlock = ReadBe(data + 0x14);
    auto word = [&](uint32_t offset) { return ReadBe(data + offset); };

    // The literal floats: (register as the translator numbers it, float count, offset of the floats in data).
    struct Literal { uint32_t reg, count, at; };
    std::vector<Literal> literals;
    if (definitionTable) {
        const uint32_t size = word(definitionTable + 0x10);
        uint32_t p = definitionTable + 0x14;
        const uint32_t end = p + size;
        if (end > virtualSize)
            return false;
        uint32_t list = 0;
        while (p + 4 <= end) {
            const uint32_t header = word(p);
            p += 4;
            if (header == 0) {
                ++list;
                continue;
            }
            const uint32_t reg = header >> 16, count = header & 0xFFFF;
            if (list != 1 || reg < 0x300 || ((reg - 0x300) & 0xF) || p + count * 4 > end)
                return false;  // an integer or boolean literal, or a layout not seen in the game
            literals.push_back({(reg - 0x300) >> 4, count, p});
            p += count * 4;
        }
    }

    std::vector<uint32_t> block;  // the shader block as shader.h has it
    block.push_back(0);             // physicalOffset: the microcode is the whole physical part
    block.push_back(physicalSize);  // size
    if (vertex) {
        if (shaderBlock + 44 > virtualSize)
            return false;
        const uint32_t info = word(shaderBlock + 16);
        const uint32_t elements = word(shaderBlock + 28), interpolators = (info >> 5) & 0x1F;
        if (elements > 64 || shaderBlock + 44 + (elements + interpolators) * 4 > virtualSize)
            return false;
        block.push_back(word(shaderBlock));       // field8
        block.push_back(word(shaderBlock + 4));   // fieldC
        block.push_back(word(shaderBlock + 8));   // field10
        block.push_back(info);                    // interpolatorInfo
        block.push_back(0);                       // field18: no words before the vertex elements
        block.push_back(elements);                // vertexElementCount
        block.push_back(word(shaderBlock + 32));  // field20
        for (uint32_t i = 0; i < elements + interpolators; ++i)
            block.push_back(word(shaderBlock + 44 + i * 4));
    } else {
        const uint32_t info = word(shaderBlock + 16);
        const uint32_t interpolators = (info >> 5) & 0x1F;
        if (shaderBlock + 32 + interpolators * 4 > virtualSize)
            return false;
        block.push_back(word(shaderBlock));       // field8
        block.push_back(word(shaderBlock + 4));   // fieldC: the pixel position register and flags
        block.push_back(word(shaderBlock + 8));   // field10
        block.push_back(info);                    // interpolatorInfo
        block.push_back(word(shaderBlock + 24));  // field18
        block.push_back(word(shaderBlock + 28));  // outputs
        for (uint32_t i = 0; i < interpolators; ++i)
            block.push_back(word(shaderBlock + 32 + i * 4));
    }

    // Header, constant table, definitions, shader block; then the microcode and the literal floats.
    out.clear();
    out.resize(0x24);
    const uint32_t constantTableOut = uint32_t(out.size());
    const uint32_t constantTableBytes = 4 + word(constantTable);
    out.insert(out.end(), data + constantTable, data + constantTable + constantTableBytes);
    while (out.size() & 3)
        out.push_back(0);

    uint32_t definitionTableOut = 0;
    std::vector<uint8_t> literalValues;
    if (!literals.empty()) {
        definitionTableOut = uint32_t(out.size());
        std::vector<uint32_t> definitions;
        for (const Literal &literal : literals) {
            // Float4Definition: {u16 register, u16 count}, the floats' offset in the physical part.
            definitions.push_back((literal.reg << 16) | literal.count);
            definitions.push_back(physicalSize + uint32_t(literalValues.size()));
            literalValues.insert(literalValues.end(), data + literal.at, data + literal.at + literal.count * 4);
        }
        definitions.push_back(0);  // end of the float literals
        definitions.push_back(0);  // no integer literals
        definitions.push_back(0);  // no boolean literals
        for (uint32_t v : {0u, 0u, 0u, 0u, uint32_t(definitions.size() * 4)})
            WriteBe(out, v);
        for (uint32_t v : definitions)
            WriteBe(out, v);
    }

    const uint32_t shaderBlockOut = uint32_t(out.size());
    for (uint32_t v : block)
        WriteBe(out, v);
    const uint32_t virtualOut = uint32_t(out.size());
    out.insert(out.end(), data + virtualSize, data + virtualSize + physicalSize);
    out.insert(out.end(), literalValues.begin(), literalValues.end());

    const uint32_t header[9] = {0x102A1100u | (vertex ? 1u : 0u), virtualOut,
                                uint32_t(physicalSize + literalValues.size()), 0, constantTableOut,
                                definitionTableOut, shaderBlockOut, 0, 0};
    for (uint32_t i = 0; i < 9; ++i)
        PatchBe(out, i * 4, header[i]);
    return true;
}

} // namespace tt_v14
