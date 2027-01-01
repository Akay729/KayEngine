// SPDX-License-Identifier: MIT
// The BC6H encoder of the lightmaps (bake::Bc6hEncoder): 4 x 4 texels of linear color, without a sign, in 16
// bytes. For the tools only: a game never loads it.
//
// A block holds one line of colors for all of its texels, or two with a shape that says which texel is on which,
// and for each texel a place on its line. Its 14 modes give more bits to the ends of the lines or more range
// between them: the encoder tries them all and keeps the one that is closest. The colors are those of the
// half-float numbers taken as integers, as the format does: almost a logarithm, so that what counts is the error
// as a part of the light, the same in the sun and in the dark.

// 48 bytes: mirrored by GpuEncoderConstants in tools/bake/src/Bc6hEncoder.cpp.
struct PushConstants
{
    float3* texels;  // 0: width x height, row by row
    uint4* blocks;   // 8: one for each 4 x 4 texels, row by row
    float3* decoded; // 16: as texels, what the GPU reads from the blocks; or null
    uint width;      // 24: a multiple of 4
    uint firstBlock; // 28
    uint blockCount; // 32: from firstBlock
    uint modes;      // 36: bit m: the mode m + 1 of the format can be used
    uint2 unused;    // 40
};

[[vk::push_constant]]
PushConstants gPush;

static const uint kOneLineModes = 4;
static const uint kTwoLineModes = 10;
static const uint kShapes = 32;
// The shapes that are tried for good, the best of a faster estimate.
static const uint kTriedShapes = 6;
static const float kWorst = 3.0e38;
// The error of a block, in the units of Block::colors, under which two lines are not worth trying: about a
// thousandth of the light for each texel.
static const float kGoodError = 400.0;

// Bits of the first end of the first line, and of the differences of the others from it; those of mode 10 and 11
// are not differences. By number of the mode of the format, from 1.
static const uint4 kModeBits[14] = {
    uint4(10, 5, 5, 5), uint4(7, 6, 6, 6), uint4(11, 5, 4, 4), uint4(11, 4, 5, 4), uint4(11, 4, 4, 5),
    uint4(9, 5, 5, 5),  uint4(8, 6, 5, 5), uint4(8, 5, 6, 5),  uint4(8, 5, 5, 6),  uint4(6, 6, 6, 6),
    uint4(10, 10, 10, 10), uint4(11, 9, 9, 9), uint4(12, 8, 8, 8), uint4(16, 4, 4, 4),
};

// Bit i: texel i is on the second line. And the texel of the second line whose place has one bit less, like that
// of texel 0.
static const uint kShapeMasks[kShapes] = {
    0xcccc, 0x8888, 0xeeee, 0xecc8, 0xc880, 0xfeec, 0xfec8, 0xec80, 0xc800, 0xffec, 0xfe80,
    0xe800, 0xffe8, 0xff00, 0xfff0, 0xf000, 0xf710, 0x008e, 0x7100, 0x08ce, 0x008c, 0x7310,
    0x3100, 0x8cce, 0x088c, 0x3110, 0x6666, 0x366c, 0x17e8, 0x0ff0, 0x718e, 0x399c,
};
static const uint kAnchors[kShapes] = {
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
    15, 2,  8,  2,  2,  8,  8,  15, 2,  8,  2,  2,  8,  8,  2,  2,
};

static const int kWeights3[8] = {0, 9, 18, 27, 37, 46, 55, 64};
static const int kWeights4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

// --- The block, bit by bit ------------------------------------------------------------------------------------

struct Writer
{
    uint4 words;
    uint at;

    // `count` bits of `value` from bit `first` on, the lowest first. At most 16.
    [mutating]
    void put(int value, uint first, uint count)
    {
        let bits = (uint(value) >> first) & ((1u << count) - 1u);
        let word = at >> 5u;
        let shift = at & 31u;
        words[word] |= bits << shift;
        if (shift + count > 32u)
        {
            words[word + 1u] |= bits >> (32u - shift);
        }
        at += count;
    }

    // The bits from `first` down to `last`, the highest first.
    [mutating]
    void putReversed(int value, uint first, uint last)
    {
        for (uint i = first + 1u; i > last; --i)
        {
            put(value, i - 1u, 1u);
        }
    }
};

// The ends of the lines as the block stores them: w and x those of the first line, y and z of the second. The
// names are those of the tables of the format, where the order of the bits has no rule.
Writer writeTwoLines(uint mode, int3 w, int3 x, int3 y, int3 z, uint shape)
{
    Writer o = Writer();
    switch (mode)
    {
    case 1:
        o.put(0, 0, 2);
        o.put(y.g, 4, 1); o.put(y.b, 4, 1); o.put(z.b, 4, 1);
        o.put(w.r, 0, 10); o.put(w.g, 0, 10); o.put(w.b, 0, 10);
        o.put(x.r, 0, 5); o.put(z.g, 4, 1); o.put(y.g, 0, 4);
        o.put(x.g, 0, 5); o.put(z.b, 0, 1); o.put(z.g, 0, 4);
        o.put(x.b, 0, 5); o.put(z.b, 1, 1); o.put(y.b, 0, 4);
        o.put(y.r, 0, 5); o.put(z.b, 2, 1); o.put(z.r, 0, 5); o.put(z.b, 3, 1);
        break;
    case 2:
        o.put(1, 0, 2);
        o.put(y.g, 5, 1); o.put(z.g, 4, 1); o.put(z.g, 5, 1);
        o.put(w.r, 0, 7); o.put(z.b, 0, 1); o.put(z.b, 1, 1); o.put(y.b, 4, 1);
        o.put(w.g, 0, 7); o.put(y.b, 5, 1); o.put(z.b, 2, 1); o.put(y.g, 4, 1);
        o.put(w.b, 0, 7); o.put(z.b, 3, 1); o.put(z.b, 5, 1); o.put(z.b, 4, 1);
        o.put(x.r, 0, 6); o.put(y.g, 0, 4); o.put(x.g, 0, 6); o.put(z.g, 0, 4);
        o.put(x.b, 0, 6); o.put(y.b, 0, 4); o.put(y.r, 0, 6); o.put(z.r, 0, 6);
        break;
    case 3:
        o.put(0x02, 0, 5);
        o.put(w.r, 0, 10); o.put(w.g, 0, 10); o.put(w.b, 0, 10);
        o.put(x.r, 0, 5); o.put(w.r, 10, 1); o.put(y.g, 0, 4);
        o.put(x.g, 0, 4); o.put(w.g, 10, 1); o.put(z.b, 0, 1); o.put(z.g, 0, 4);
        o.put(x.b, 0, 4); o.put(w.b, 10, 1); o.put(z.b, 1, 1); o.put(y.b, 0, 4);
        o.put(y.r, 0, 5); o.put(z.b, 2, 1); o.put(z.r, 0, 5); o.put(z.b, 3, 1);
        break;
    case 4:
        o.put(0x06, 0, 5);
        o.put(w.r, 0, 10); o.put(w.g, 0, 10); o.put(w.b, 0, 10);
        o.put(x.r, 0, 4); o.put(w.r, 10, 1); o.put(z.g, 4, 1); o.put(y.g, 0, 4);
        o.put(x.g, 0, 5); o.put(w.g, 10, 1); o.put(z.g, 0, 4);
        o.put(x.b, 0, 4); o.put(w.b, 10, 1); o.put(z.b, 1, 1); o.put(y.b, 0, 4);
        o.put(y.r, 0, 4); o.put(z.b, 0, 1); o.put(z.b, 2, 1); o.put(z.r, 0, 4); o.put(y.g, 4, 1); o.put(z.b, 3, 1);
        break;
    case 5:
        o.put(0x0a, 0, 5);
        o.put(w.r, 0, 10); o.put(w.g, 0, 10); o.put(w.b, 0, 10);
        o.put(x.r, 0, 4); o.put(w.r, 10, 1); o.put(y.b, 4, 1); o.put(y.g, 0, 4);
        o.put(x.g, 0, 4); o.put(w.g, 10, 1); o.put(z.b, 0, 1); o.put(z.g, 0, 4);
        o.put(x.b, 0, 5); o.put(w.b, 10, 1); o.put(y.b, 0, 4);
        o.put(y.r, 0, 4); o.put(z.b, 1, 1); o.put(z.b, 2, 1); o.put(z.r, 0, 4); o.put(z.b, 4, 1); o.put(z.b, 3, 1);
        break;
    case 6:
        o.put(0x0e, 0, 5);
        o.put(w.r, 0, 9); o.put(y.b, 4, 1); o.put(w.g, 0, 9); o.put(y.g, 4, 1); o.put(w.b, 0, 9); o.put(z.b, 4, 1);
        o.put(x.r, 0, 5); o.put(z.g, 4, 1); o.put(y.g, 0, 4);
        o.put(x.g, 0, 5); o.put(z.b, 0, 1); o.put(z.g, 0, 4);
        o.put(x.b, 0, 5); o.put(z.b, 1, 1); o.put(y.b, 0, 4);
        o.put(y.r, 0, 5); o.put(z.b, 2, 1); o.put(z.r, 0, 5); o.put(z.b, 3, 1);
        break;
    case 7:
        o.put(0x12, 0, 5);
        o.put(w.r, 0, 8); o.put(z.g, 4, 1); o.put(y.b, 4, 1);
        o.put(w.g, 0, 8); o.put(z.b, 2, 1); o.put(y.g, 4, 1);
        o.put(w.b, 0, 8); o.put(z.b, 3, 1); o.put(z.b, 4, 1);
        o.put(x.r, 0, 6); o.put(y.g, 0, 4);
        o.put(x.g, 0, 5); o.put(z.b, 0, 1); o.put(z.g, 0, 4);
        o.put(x.b, 0, 5); o.put(z.b, 1, 1); o.put(y.b, 0, 4);
        o.put(y.r, 0, 6); o.put(z.r, 0, 6);
        break;
    case 8:
        o.put(0x16, 0, 5);
        o.put(w.r, 0, 8); o.put(z.b, 0, 1); o.put(y.b, 4, 1);
        o.put(w.g, 0, 8); o.put(y.g, 5, 1); o.put(y.g, 4, 1);
        o.put(w.b, 0, 8); o.put(z.g, 5, 1); o.put(z.b, 4, 1);
        o.put(x.r, 0, 5); o.put(z.g, 4, 1); o.put(y.g, 0, 4);
        o.put(x.g, 0, 6); o.put(z.g, 0, 4);
        o.put(x.b, 0, 5); o.put(z.b, 1, 1); o.put(y.b, 0, 4);
        o.put(y.r, 0, 5); o.put(z.b, 2, 1); o.put(z.r, 0, 5); o.put(z.b, 3, 1);
        break;
    case 9:
        o.put(0x1a, 0, 5);
        o.put(w.r, 0, 8); o.put(z.b, 1, 1); o.put(y.b, 4, 1);
        o.put(w.g, 0, 8); o.put(y.b, 5, 1); o.put(y.g, 4, 1);
        o.put(w.b, 0, 8); o.put(z.b, 5, 1); o.put(z.b, 4, 1);
        o.put(x.r, 0, 5); o.put(z.g, 4, 1); o.put(y.g, 0, 4);
        o.put(x.g, 0, 5); o.put(z.b, 0, 1); o.put(z.g, 0, 4);
        o.put(x.b, 0, 6); o.put(y.b, 0, 4);
        o.put(y.r, 0, 5); o.put(z.b, 2, 1); o.put(z.r, 0, 5); o.put(z.b, 3, 1);
        break;
    default: // 10
        o.put(0x1e, 0, 5);
        o.put(w.r, 0, 6); o.put(z.g, 4, 1); o.put(z.b, 0, 1); o.put(z.b, 1, 1); o.put(y.b, 4, 1);
        o.put(w.g, 0, 6); o.put(y.g, 5, 1); o.put(y.b, 5, 1); o.put(z.b, 2, 1); o.put(y.g, 4, 1);
        o.put(w.b, 0, 6); o.put(z.g, 5, 1); o.put(z.b, 3, 1); o.put(z.b, 5, 1); o.put(z.b, 4, 1);
        o.put(x.r, 0, 6); o.put(y.g, 0, 4); o.put(x.g, 0, 6); o.put(z.g, 0, 4);
        o.put(x.b, 0, 6); o.put(y.b, 0, 4); o.put(y.r, 0, 6); o.put(z.r, 0, 6);
        break;
    }
    o.put(int(shape), 0, 5);
    return o;
}

Writer writeOneLine(uint mode, int3 w, int3 x)
{
    let bits = kModeBits[mode - 1u];
    Writer o = Writer();
    o.put(int(0x03 + 4 * (mode - 11u)), 0, 5);
    o.put(w.r, 0, 10);
    o.put(w.g, 0, 10);
    o.put(w.b, 0, 10);
    for (uint channel = 0; channel < 3; ++channel)
    {
        o.put(x[channel], 0, bits.y);
        o.putReversed(w[channel], bits.x - 1u, 10u);
    }
    return o;
}

// --- Half-floats ----------------------------------------------------------------------------------------------

// The integer that the bits of a half-float make, for a number from 0 to 65504, and where the number is between two
// of them.
float3 halfIntegers(float3 value)
{
    let normal = float3(asuint(value) - (112u << 23u)) / 8192.0; // the exponent is 112 more in a float
    return select(value < asfloat(113u << 23u), value * 16777216.0, normal);
}

float3 fromHalfIntegers(uint3 bits)
{
    return select(bits < 1024u, float3(bits) / 16777216.0, asfloat((bits << 13u) + (112u << 23u)));
}

// --- Lines through the colors ---------------------------------------------------------------------------------

// The texels of the block. The colors go from 0 to 65535: the integers of the half-floats, as large as the
// format has them before its last step, which is to take 31 parts out of 64 of them and drop the fraction.
struct Block
{
    float3 colors[16];
    // How much an error counts in each channel: one in a channel that has little of the light is hard to see, as
    // large as it is for that channel.
    float3 scales[16];
    float3 scale; // the average
};

struct Line
{
    float3 from;
    float3 to;
};

// The line closest to the texels of `mask`, as long as they need, and the sum of the squares of their distances
// from it once their places on it are rounded to `steps` steps.
Line fitLine(Block block, uint mask, float steps, out float error)
{
    float3 mean = float3(0.0);
    for (uint i = 0; i < 16; ++i)
    {
        if ((mask >> i & 1u) != 0u)
        {
            mean += block.colors[i];
        }
    }
    mean /= float(countbits(mask));
    float3x3 spread = float3x3(0.0);
    for (uint i = 0; i < 16; ++i)
    {
        if ((mask >> i & 1u) != 0u)
        {
            let away = (block.colors[i] - mean) * block.scale;
            spread[0] += away * away.x;
            spread[1] += away * away.y;
            spread[2] += away * away.z;
        }
    }
    let all = spread[0].x + spread[1].y + spread[2].z;
    // The direction along which they spread the most, by repeated products from the channel that changes the most.
    var axis = spread[0].x >= max(spread[1].y, spread[2].z) ? spread[0]
                                                            : (spread[1].y >= spread[2].z ? spread[1] : spread[2]);
    for (uint i = 0; i < 6; ++i)
    {
        let size = max(abs(axis.x), max(abs(axis.y), abs(axis.z)));
        if (size <= 0.0)
        {
            break;
        }
        axis /= size;
        axis = float3(dot(spread[0], axis), dot(spread[1], axis), dot(spread[2], axis));
    }
    let size = length(axis);
    Line line;
    line.from = mean;
    line.to = mean;
    error = 0.0;
    if (size > 0.0)
    {
        axis /= size;
        var low = 0.0;
        var high = 0.0;
        for (uint i = 0; i < 16; ++i)
        {
            if ((mask >> i & 1u) != 0u)
            {
                let place = dot((block.colors[i] - mean) * block.scale, axis);
                low = min(low, place);
                high = max(high, place);
            }
        }
        line.from = clamp(mean + axis * low / block.scale, 0.0, 65535.0);
        line.to = clamp(mean + axis * high / block.scale, 0.0, 65535.0);
        let along = dot(axis, float3(dot(spread[0], axis), dot(spread[1], axis), dot(spread[2], axis)));
        error = max(all - along, 0.0) + along / (steps * steps);
    }
    return line;
}

// --- The modes ------------------------------------------------------------------------------------------------

struct Candidate
{
    float error;
    uint mode;
    uint shape;
    int3 stored[4];  // the ends of the lines, as they go in the block
    int3 ends[4];    // and as the GPU finds them, from 0 to 65535
    uint places[16]; // of the texels on their lines
};

// What the GPU makes of an end stored in `bits` bits.
int3 expand(int3 stored, uint bits)
{
    if (bits >= 15)
    {
        return stored;
    }
    let highest = (1 << bits) - 1;
    let inside = ((stored << 16) + 0x8000) >> bits;
    return select(stored == 0, int3(0), select(stored == highest, int3(0xffff), inside));
}

int3 reduce(float3 color, uint bits)
{
    let highest = (1 << bits) - 1;
    return clamp(int3(floor(color * float(1u << bits) / 65536.0)), 0, highest);
}

int3 colorAt(int3 from, int3 to, int weight)
{
    return (from * (64 - weight) + to * weight + 32) >> 6;
}

bool isAnchor(uint texel, bool hasTwoLines, uint shape)
{
    return texel == 0u || (hasTwoLines && texel == kAnchors[shape]);
}

// Stores the lines in a mode and finds the place of each texel. The place of an anchor must be in the first half
// of its line, because the block has no room for its highest bit: a line where it is not is turned around.
Candidate tryMode(Block block, uint mode, uint shape, Line lines[2])
{
    let bits = kModeBits[mode - 1u];
    let hasTwoLines = mode <= 10u;
    let hasDifferences = mode != 10u && mode != 11u;
    let mask = hasTwoLines ? kShapeMasks[shape] : 0u;
    let places = hasTwoLines ? 8u : 16u;
    Candidate result;
    result.mode = mode;
    result.shape = shape;
    for (uint attempt = 0; attempt < 2; ++attempt)
    {
        for (uint i = 0; i < 4; ++i)
        {
            let line = lines[i / 2u];
            result.stored[i] = reduce((i & 1u) == 0u ? line.from : line.to, bits.x);
            if (i > 0u && hasDifferences)
            {
                // What does not fit is cut: the error says whether the mode is still worth it.
                let limit = int3(1) << int3(bits.yzw - 1u);
                let difference = clamp(result.stored[i] - result.stored[0], -limit, limit - 1);
                result.stored[i] = result.stored[0] + difference;
            }
            result.ends[i] = expand(result.stored[i], bits.x);
        }
        result.error = 0.0;
        uint turned = 0u;
        for (uint i = 0; i < 16; ++i)
        {
            let line = mask >> i & 1u;
            let from = result.ends[line * 2u];
            let to = result.ends[line * 2u + 1u];
            let isHalved = isAnchor(i, hasTwoLines, shape);
            let count = isHalved && attempt == 1u ? places / 2u : places;
            var best = kWorst;
            uint bestPlace = 0u;
            for (uint place = 0; place < count; ++place)
            {
                let weight = hasTwoLines ? kWeights3[place] : kWeights4[place];
                let away = (float3(colorAt(from, to, weight)) - block.colors[i]) * block.scales[i];
                let error = dot(away, away);
                if (error < best)
                {
                    best = error;
                    bestPlace = place;
                }
            }
            result.places[i] = bestPlace;
            result.error += best;
            if (isHalved && bestPlace >= places / 2u)
            {
                turned |= 1u << line;
            }
        }
        if (turned == 0u)
        {
            break;
        }
        for (uint line = 0; line < 2; ++line)
        {
            if ((turned >> line & 1u) != 0u)
            {
                let from = lines[line].from;
                lines[line].from = lines[line].to;
                lines[line].to = from;
            }
        }
    }
    return result;
}

// The lines closest to the texels with the places that a candidate gives them: each channel of each line minimizes
// the sum of the squares of its distances.
void refitLines(Block block, Candidate candidate, inout Line lines[2])
{
    let hasTwoLines = candidate.mode <= 10u;
    let mask = hasTwoLines ? kShapeMasks[candidate.shape] : 0u;
    for (uint line = 0; line < (hasTwoLines ? 2u : 1u); ++line)
    {
        var aa = float3(0.0);
        var ab = float3(0.0);
        var bb = float3(0.0);
        var a = float3(0.0);
        var b = float3(0.0);
        for (uint i = 0; i < 16; ++i)
        {
            if ((mask >> i & 1u) != line)
            {
                continue;
            }
            let place = candidate.places[i];
            let weight = float(hasTwoLines ? kWeights3[place] : kWeights4[place]) / 64.0;
            let importance = block.scales[i] * block.scales[i];
            aa += importance * (1.0 - weight) * (1.0 - weight);
            ab += importance * (1.0 - weight) * weight;
            bb += importance * weight * weight;
            a += importance * block.colors[i] * (1.0 - weight);
            b += importance * block.colors[i] * weight;
        }
        let determinant = aa * bb - ab * ab;
        if (all(determinant > 1.0e-4 * aa * bb) && all(aa * bb > 0.0))
        {
            lines[line].from = clamp((a * bb - b * ab) / determinant, 0.0, 65535.0);
            lines[line].to = clamp((b * aa - a * ab) / determinant, 0.0, 65535.0);
        }
    }
}

// Tries the modes from `first` to `last`, twice: the second time with the lines that suit the places found.
void tryModes(Block block, uint first, uint last, uint shape, Line lines[2], inout Candidate best)
{
    for (uint attempt = 0; attempt < 2; ++attempt)
    {
        Candidate here;
        here.error = kWorst;
        for (uint mode = first; mode <= last; ++mode)
        {
            if ((gPush.modes >> (mode - 1u) & 1u) != 0u)
            {
                let candidate = tryMode(block, mode, shape, lines);
                if (candidate.error < here.error)
                {
                    here = candidate;
                }
            }
        }
        if (here.error < best.error)
        {
            best = here;
        }
        if (here.error == kWorst || attempt == 1u)
        {
            break;
        }
        refitLines(block, here, lines);
    }
}

uint4 write(Candidate best)
{
    var w = best.stored[0];
    var x = best.stored[1];
    var y = best.stored[2];
    var z = best.stored[3];
    if (best.mode != 10u && best.mode != 11u)
    {
        x -= w;
        y -= w;
        z -= w;
    }
    let hasTwoLines = best.mode <= 10u;
    var o = hasTwoLines ? writeTwoLines(best.mode, w, x, y, z, best.shape) : writeOneLine(best.mode, w, x);
    let bits = hasTwoLines ? 3u : 4u;
    for (uint i = 0; i < 16; ++i)
    {
        o.put(int(best.places[i]), 0, isAnchor(i, hasTwoLines, best.shape) ? bits - 1u : bits);
    }
    return o.words;
}

[shader("compute")]
[numthreads(16, 1, 1)]
void csEncode(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gPush.blockCount)
    {
        return;
    }
    let index = gPush.firstBlock + id.x;
    let blocksPerRow = gPush.width / 4u;
    let corner = (index / blocksPerRow) * 4u * gPush.width + (index % blocksPerRow) * 4u;
    Block block;
    block.scale = float3(0.0);
    for (uint i = 0; i < 16; ++i)
    {
        let color = clamp(gPush.texels[corner + (i >> 2u) * gPush.width + (i & 3u)], 0.0, 65504.0);
        // Half a unit more, which is what the last step of the format drops on average.
        block.colors[i] = (halfIntegers(color) + 0.5) * (64.0 / 31.0);
        let brightest = max(color.r, max(color.g, color.b));
        block.scales[i] = brightest > 0.0 ? max(color / brightest, 1.0 / 16.0) : float3(1.0);
        block.scale += block.scales[i] / 16.0;
    }

    Candidate best;
    best.error = kWorst;
    float error;
    Line lines[2];
    lines[0] = fitLine(block, 0xffffu, 15.0, error);
    lines[1] = lines[0];
    tryModes(block, kTwoLineModes + 1u, kTwoLineModes + kOneLineModes, 0u, lines, best);
    if (best.error > kGoodError && (gPush.modes & ((1u << kTwoLineModes) - 1u)) != 0u)
    {
        float errors[kShapes];
        for (uint shape = 0; shape < kShapes; ++shape)
        {
            float first;
            float second;
            fitLine(block, ~kShapeMasks[shape] & 0xffffu, 7.0, first);
            fitLine(block, kShapeMasks[shape], 7.0, second);
            errors[shape] = first + second;
        }
        for (uint i = 0; i < kTriedShapes; ++i)
        {
            uint shape = 0u;
            for (uint j = 1; j < kShapes; ++j)
            {
                shape = errors[j] < errors[shape] ? j : shape;
            }
            errors[shape] = kWorst;
            lines[0] = fitLine(block, ~kShapeMasks[shape] & 0xffffu, 7.0, error);
            lines[1] = fitLine(block, kShapeMasks[shape], 7.0, error);
            tryModes(block, 1u, kTwoLineModes, shape, lines, best);
        }
    }

    gPush.blocks[index] = write(best);
    if (gPush.decoded != nullptr)
    {
        let hasTwoLines = best.mode <= 10u;
        let mask = hasTwoLines ? kShapeMasks[best.shape] : 0u;
        for (uint i = 0; i < 16; ++i)
        {
            let line = mask >> i & 1u;
            let place = best.places[i];
            let weight = hasTwoLines ? kWeights3[place] : kWeights4[place];
            let color = colorAt(best.ends[line * 2u], best.ends[line * 2u + 1u], weight);
            gPush.decoded[corner + (i >> 2u) * gPush.width + (i & 3u)] = fromHalfIntegers(uint3(color * 31 >> 6));
        }
    }
}
