#include "Zip.h"
#include <algorithm>
#include <array>
#include <cstring>

namespace wr {

std::uint32_t crc32(const std::uint8_t* p, std::size_t n) {
    static const auto table = [] { std::array<std::uint32_t, 256> t{}; for (std::uint32_t i = 0; i < 256; ++i) { std::uint32_t c = i; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; } return t; }();
    std::uint32_t c = ~0u;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 255] ^ (c >> 8);
    return ~c;
}

// ---- tables of RFC 1951 ------------------------------------------------------------------------------------------------

static const std::uint16_t kLengthBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const std::uint8_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const std::uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const std::uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
static const std::uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

// ---- compression: LZ77 with hash chains, then dynamic Huffman codes for each block ---------------------------------------------

namespace {

struct BitWriter {
    Bytes& out;
    std::uint64_t bits = 0;
    int count = 0;
    void put(std::uint32_t v, int n) { bits |= std::uint64_t(v) << count; count += n; while (count >= 8) { out.push_back(std::uint8_t(bits)); bits >>= 8; count -= 8; } }
    void flush() { if (count) { out.push_back(std::uint8_t(bits)); bits = 0; count = 0; } }
};
// Code lengths of at most `limit` bits. Frequencies are flattened until they fit.
std::vector<std::uint8_t> lengths(std::vector<std::uint32_t> f, int limit) {
    std::vector<std::uint8_t> out(f.size(), 0);
    for (;;) {
        struct N { std::uint64_t w; int left, right; };
        std::vector<N> nodes;
        std::vector<std::pair<std::uint64_t, int>> heap;
        std::vector<int> symbol;
        for (std::size_t i = 0; i < f.size(); ++i) if (f[i]) { heap.push_back({f[i], int(nodes.size())}); nodes.push_back({f[i], -1, -1}); symbol.push_back(int(i)); }
        std::fill(out.begin(), out.end(), std::uint8_t(0));
        if (heap.empty()) return out;
        if (heap.size() == 1) { out[std::size_t(symbol[0])] = 1; return out; }
        auto more = [](const auto& a, const auto& b) { return a > b; };
        std::make_heap(heap.begin(), heap.end(), more);
        while (heap.size() > 1) {
            std::pop_heap(heap.begin(), heap.end(), more); auto a = heap.back(); heap.pop_back();
            std::pop_heap(heap.begin(), heap.end(), more); auto b = heap.back(); heap.pop_back();
            nodes.push_back({a.first + b.first, a.second, b.second});
            heap.push_back({a.first + b.first, int(nodes.size()) - 1});
            std::push_heap(heap.begin(), heap.end(), more);
        }
        std::vector<int> depth(nodes.size(), 0);
        int deepest = 0;
        for (std::size_t i = nodes.size(); i-- > 0;) if (nodes[i].left >= 0) depth[std::size_t(nodes[i].left)] = depth[std::size_t(nodes[i].right)] = depth[i] + 1;
        for (std::size_t i = 0; i < symbol.size(); ++i) { out[std::size_t(symbol[i])] = std::uint8_t(std::min(depth[i], 255)); deepest = std::max(deepest, depth[i]); }
        if (deepest <= limit) return out;
        for (auto& x : f) if (x) x = x / 2 + 1;
    }
}
std::vector<std::uint16_t> codes(const std::vector<std::uint8_t>& l) {          // bits reversed: they are sent from the top
    std::array<int, 16> count{}, next{};
    for (auto x : l) if (x) ++count[x];
    for (int i = 1, c = 0; i < 16; ++i) { c = (c + count[std::size_t(i - 1)]) << 1; next[std::size_t(i)] = c; }
    std::vector<std::uint16_t> out(l.size(), 0);
    for (std::size_t i = 0; i < l.size(); ++i) if (l[i]) { int c = next[l[i]]++, r = 0; for (int k = 0; k < l[i]; ++k) r |= (c >> k & 1) << (l[i] - 1 - k); out[i] = std::uint16_t(r); }
    return out;
}
int lengthCode(int n) { return int(std::upper_bound(std::begin(kLengthBase), std::end(kLengthBase), n) - std::begin(kLengthBase)) - 1; }
int distCode(int d) { return int(std::upper_bound(std::begin(kDistBase), std::end(kDistBase), d) - std::begin(kDistBase)) - 1; }

struct Item { std::uint16_t length, value; };                                     // length 0: a literal

void block(BitWriter& w, const std::vector<Item>& items, bool last) {
    std::vector<std::uint32_t> lit(286, 0), dist(30, 0);
    lit[256] = 1;
    for (const Item& i : items) if (i.length) { ++lit[std::size_t(257 + lengthCode(i.length))]; ++dist[std::size_t(distCode(i.value))]; } else ++lit[i.value];
    auto ll = lengths(lit, 15), dl = lengths(dist, 15);
    auto lc = codes(ll), dc = codes(dl);
    std::size_t nl = 286, nd = 30;
    while (nl > 257 && !ll[nl - 1]) --nl;
    while (nd > 1 && !dl[nd - 1]) --nd;
    std::vector<std::uint8_t> all(ll.begin(), ll.begin() + std::ptrdiff_t(nl));
    all.insert(all.end(), dl.begin(), dl.begin() + std::ptrdiff_t(nd));
    struct Run { std::uint8_t code, extra, bits; };
    std::vector<Run> runs;
    std::vector<std::uint32_t> cf(19, 0);
    for (std::size_t i = 0; i < all.size();) {
        std::size_t n = 1;
        while (i + n < all.size() && all[i + n] == all[i]) ++n;
        std::size_t left = n;
        if (!all[i]) { while (left >= 11) { std::size_t k = std::min<std::size_t>(left, 138); runs.push_back({18, std::uint8_t(k - 11), 7}); left -= k; } if (left >= 3) { runs.push_back({17, std::uint8_t(left - 3), 3}); left = 0; } }
        else { runs.push_back({all[i], 0, 0}); --left; while (left >= 3) { std::size_t k = std::min<std::size_t>(left, 6); runs.push_back({16, std::uint8_t(k - 3), 2}); left -= k; } }
        while (left--) runs.push_back({all[i], 0, 0});
        i += n;
    }
    for (const Run& r : runs) ++cf[r.code];
    auto cl = lengths(cf, 7);
    auto cc = codes(cl);
    int nc = 19;
    while (nc > 4 && !cl[kOrder[nc - 1]]) --nc;
    w.put(last, 1); w.put(2, 2); w.put(std::uint32_t(nl - 257), 5); w.put(std::uint32_t(nd - 1), 5); w.put(std::uint32_t(nc - 4), 4);
    for (int i = 0; i < nc; ++i) w.put(cl[kOrder[i]], 3);
    for (const Run& r : runs) { w.put(cc[r.code], cl[r.code]); if (r.bits) w.put(r.extra, r.bits); }
    for (const Item& i : items) {
        if (!i.length) { w.put(lc[i.value], ll[i.value]); continue; }
        std::size_t a = std::size_t(lengthCode(i.length)), b = std::size_t(distCode(i.value));
        w.put(lc[257 + a], ll[257 + a]); w.put(std::uint32_t(i.length - kLengthBase[a]), kLengthExtra[a]);
        w.put(dc[b], dl[b]); w.put(std::uint32_t(i.value - kDistBase[b]), kDistExtra[b]);
    }
    w.put(lc[256], ll[256]);
}

}  // namespace

Bytes deflate(const std::uint8_t* p, std::size_t n) {
    Bytes out;
    BitWriter w{out};
    std::vector<std::int64_t> head(1 << 15, -1), previous(1 << 15, -1);
    auto hash = [&](std::size_t i) { return std::size_t((std::uint32_t(p[i]) | std::uint32_t(p[i + 1]) << 8 | std::uint32_t(p[i + 2]) << 16) * 2654435761u >> 17); };
    auto enter = [&](std::size_t i) { if (i + 2 < n) { std::size_t h = hash(i); previous[i & 32767] = head[h]; head[h] = std::int64_t(i); } };
    std::vector<Item> items;
    for (std::size_t i = 0; i < n;) {
        std::size_t best = 0, from = 0;
        if (i + 2 < n) {
            std::int64_t k = head[hash(i)];
            for (int tries = 0; tries < 48 && k >= 0 && i - std::size_t(k) <= 32767; ++tries) {
                std::size_t j = std::size_t(k), m = 0, most = std::min<std::size_t>(258, n - i);
                if (!best || p[j + best] == p[i + best]) { while (m < most && p[j + m] == p[i + m]) ++m; if (m > best) { best = m; from = j; if (m == most) break; } }
                std::int64_t q = previous[j & 32767];
                if (q >= k) break;
                k = q;
            }
        }
        if (best >= 3) { items.push_back({std::uint16_t(best), std::uint16_t(i - from)}); for (std::size_t k = 0; k < best; ++k) enter(i + k); i += best; }
        else { items.push_back({0, p[i]}); enter(i); ++i; }
        if (items.size() >= 65536 && i < n) { block(w, items, false); items.clear(); }
    }
    block(w, items, true);
    w.flush();
    return out;
}

// ---- decompression ---------------------------------------------------------------------------------------------------------

namespace {
struct Huffman {
    std::array<std::uint16_t, 16> count{};
    std::array<std::uint16_t, 288> symbol{};
    bool build(const std::uint8_t* l, std::size_t n) {
        count.fill(0);
        for (std::size_t i = 0; i < n; ++i) ++count[l[i]];
        int left = 1;
        for (std::size_t i = 1; i < 16; ++i) { left = left * 2 - count[i]; if (left < 0) return false; }
        std::array<std::uint16_t, 16> at{};
        for (std::size_t i = 1; i < 15; ++i) at[i + 1] = std::uint16_t(at[i] + count[i]);
        for (std::size_t i = 0; i < n; ++i) if (l[i]) symbol[at[l[i]]++] = std::uint16_t(i);
        count[0] = 0;
        return true;
    }
};
struct BitReader {
    const std::uint8_t* p;
    std::size_t n, i = 0;
    std::uint32_t bits = 0;
    int have = 0;
    bool bad = false;
    int get(int k) {
        while (have < k) { if (i >= n) { bad = true; return 0; } bits |= std::uint32_t(p[i++]) << have; have += 8; }
        int v = int(bits & ((1u << k) - 1));
        bits >>= k;
        have -= k;
        return v;
    }
    int symbol(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (std::size_t l = 1; l < 16; ++l) {
            code |= get(1);
            if (bad) return -1;
            int c = h.count[l];
            if (code - c < first) return h.symbol[std::size_t(index + code - first)];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        bad = true;
        return -1;
    }
};
}  // namespace

bool inflate(const std::uint8_t* p, std::size_t n, std::size_t expected, Bytes& out) {
    BitReader r{p, n};
    out.clear();
    out.reserve(std::min<std::size_t>(expected, std::size_t(1) << 26));
    for (bool last = false; !last;) {
        last = r.get(1);
        int type = r.get(2);
        if (r.bad || type == 3) return false;
        if (type == 0) {
            r.bits = 0; r.have = 0;
            if (r.i + 4 > n) return false;
            std::size_t l = std::size_t(p[r.i] | p[r.i + 1] << 8), c = std::size_t(p[r.i + 2] | p[r.i + 3] << 8);
            r.i += 4;
            if ((l ^ c) != 0xFFFF || r.i + l > n || out.size() + l > expected) return false;
            out.insert(out.end(), p + r.i, p + r.i + l);
            r.i += l;
            continue;
        }
        Huffman lit, dist;
        std::array<std::uint8_t, 320> l{};
        if (type == 1) {
            for (std::size_t i = 0; i < 288; ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            lit.build(l.data(), 288);
            std::fill_n(l.begin(), 30, std::uint8_t(5));
            dist.build(l.data(), 30);
        } else {
            std::size_t nl = std::size_t(r.get(5)) + 257, nd = std::size_t(r.get(5)) + 1, nc = std::size_t(r.get(4)) + 4;
            if (nl > 286 || nd > 30) return false;
            for (std::size_t i = 0; i < nc; ++i) l[kOrder[i]] = std::uint8_t(r.get(3));
            Huffman code;
            if (r.bad || !code.build(l.data(), 19)) return false;
            l.fill(0);
            for (std::size_t i = 0; i < nl + nd;) {
                int s = r.symbol(code);
                if (s < 0) return false;
                if (s < 16) { l[i++] = std::uint8_t(s); continue; }
                if (s == 16 && !i) return false;
                std::uint8_t v = s == 16 ? l[i - 1] : std::uint8_t(0);
                std::size_t k = s == 16 ? 3 + std::size_t(r.get(2)) : s == 17 ? 3 + std::size_t(r.get(3)) : 11 + std::size_t(r.get(7));
                if (r.bad || i + k > nl + nd) return false;
                while (k--) l[i++] = v;
            }
            if (!l[256] || !lit.build(l.data(), nl) || !dist.build(l.data() + nl, nd)) return false;
        }
        for (;;) {
            int s = r.symbol(lit);
            if (s < 0) return false;
            if (s == 256) break;
            if (s < 256) { if (out.size() >= expected) return false; out.push_back(std::uint8_t(s)); continue; }
            if (s > 285) return false;
            std::size_t k = std::size_t(kLengthBase[s - 257] + r.get(kLengthExtra[s - 257]));
            int d = r.symbol(dist);
            if (d < 0 || d > 29) return false;
            std::size_t back = std::size_t(kDistBase[d] + r.get(kDistExtra[d]));
            if (r.bad || back > out.size() || out.size() + k > expected) return false;
            for (std::size_t from = out.size() - back; k--; ++from) out.push_back(out[from]);
        }
    }
    return true;
}

// ---- archives ----------------------------------------------------------------------------------------------------------------

static std::uint32_t u16(const Bytes& b, std::size_t i) { return std::uint32_t(b[i] | b[i + 1] << 8); }
static std::uint32_t u32(const Bytes& b, std::size_t i) { return u16(b, i) | u16(b, i + 2) << 16; }

ZipReader::Status ZipReader::open(const Bytes& b, ZipLimits limits) {
    bytes_ = &b;
    entries_.clear();
    if (b.size() < 4 || b[0] != 'P' || b[1] != 'K') return Status::notZip;
    if (b.size() < 22) return Status::damaged;
    std::size_t end = b.size() - 22;
    std::size_t stop = b.size() > 65557 ? b.size() - 65557 : 0;
    while (u32(b, end) != 0x06054b50) { if (end == stop) return Status::damaged; --end; }
    std::size_t count = u16(b, end + 10), at = u32(b, end + 16), total = 0;
    if (count > limits.entries) return Status::damaged;
    bool encrypted = false;
    for (std::size_t i = 0; i < count; ++i) {
        if (at + 46 > b.size() || u32(b, at) != 0x02014b50) return Status::damaged;
        std::size_t name = u16(b, at + 28), extra = u16(b, at + 30), comment = u16(b, at + 32), local = u32(b, at + 42);
        Entry e{0, u32(b, at + 20), u32(b, at + 24), u32(b, at + 16), int(u16(b, at + 10))};
        if (at + 46 + name > b.size() || local + 30 > b.size() || u32(b, local) != 0x04034b50) return Status::damaged;
        if (u16(b, at + 8) & 1) encrypted = true;
        e.at = local + 30 + u16(b, local + 26) + u16(b, local + 28);
        if (e.at > b.size() || e.packed > b.size() - e.at || (total += e.size) > limits.total) return Status::damaged;
        entries_[std::string(b.begin() + std::ptrdiff_t(at + 46), b.begin() + std::ptrdiff_t(at + 46 + name))] = e;
        at += 46 + name + extra + comment;
    }
    return encrypted ? Status::encrypted : Status::ok;
}
bool ZipReader::read(const std::string& name, Bytes& out) const {
    auto i = entries_.find(name);
    if (i == entries_.end()) return false;
    const Entry& e = i->second;
    const std::uint8_t* p = bytes_->data() + e.at;
    if (e.method == 0) { if (e.packed != e.size) return false; out.assign(p, p + e.size); }
    else if (e.method != 8 || !inflate(p, e.packed, e.size, out) || out.size() != e.size) return false;
    return crc32(out.data(), out.size()) == e.crc;
}
std::string ZipReader::text(const std::string& name) const { Bytes b; return read(name, b) ? std::string(b.begin(), b.end()) : std::string(); }
std::vector<std::string> ZipReader::names() const { std::vector<std::string> v; for (const auto& e : entries_) v.push_back(e.first); return v; }

static void put(Bytes& b, std::uint32_t v, int n) { for (int i = 0; i < n; ++i) b.push_back(std::uint8_t(v >> (8 * i))); }
void ZipWriter::add(const std::string& name, const std::uint8_t* p, std::size_t n, bool compress) {
    Entry e{name, std::uint32_t(out_.size()), 0, std::uint32_t(n), crc32(p, n), 0};
    Bytes packed;
    if (compress) packed = deflate(p, n);
    bool smaller = compress && packed.size() < n;
    e.method = smaller ? 8 : 0;
    e.packed = std::uint32_t(smaller ? packed.size() : n);
    put(out_, 0x04034b50, 4); put(out_, 20, 2); put(out_, 0x0800, 2); put(out_, e.method, 2);
    put(out_, 0, 2); put(out_, 0x0021, 2);                                          // 1980-01-01: the same content gives the same file
    put(out_, e.crc, 4); put(out_, e.packed, 4); put(out_, e.size, 4); put(out_, std::uint32_t(name.size()), 2); put(out_, 0, 2);
    out_.insert(out_.end(), name.begin(), name.end());
    if (smaller) out_.insert(out_.end(), packed.begin(), packed.end()); else out_.insert(out_.end(), p, p + n);
    entries_.push_back(std::move(e));
}
Bytes ZipWriter::finish() {
    std::uint32_t at = std::uint32_t(out_.size());
    for (const Entry& e : entries_) {
        put(out_, 0x02014b50, 4); put(out_, 20, 2); put(out_, 20, 2); put(out_, 0x0800, 2); put(out_, e.method, 2); put(out_, 0, 2); put(out_, 0x0021, 2);
        put(out_, e.crc, 4); put(out_, e.packed, 4); put(out_, e.size, 4); put(out_, std::uint32_t(e.name.size()), 2); put(out_, 0, 2); put(out_, 0, 2); put(out_, 0, 2); put(out_, 0, 2); put(out_, 0, 4);
        put(out_, e.at, 4);
        out_.insert(out_.end(), e.name.begin(), e.name.end());
    }
    std::uint32_t size = std::uint32_t(out_.size()) - at;
    put(out_, 0x06054b50, 4); put(out_, 0, 4); put(out_, std::uint32_t(entries_.size()), 2); put(out_, std::uint32_t(entries_.size()), 2); put(out_, size, 4); put(out_, at, 4); put(out_, 0, 2);
    return std::move(out_);
}

}  // namespace wr
